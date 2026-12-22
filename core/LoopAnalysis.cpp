#include "StageCore.h"
#include <cmath>
#include <vector>
#include <algorithm>
// Finer loop analysis for "Auf 4/4 anpassen":
//  - onsets per frequency band (kick / body / hats), half-wave rectified log flux
//  - whole-file beat tracking by dynamic programming (after D. Ellis, 2007)
//  - beat times refined by parabolic interpolation of the onset peak
//  - loop seam (click, level jump, rhythm error) and a grid check after rendering
// Own implementation of the published methods; no code taken.
namespace {
const double kPi=3.14159265358979323846;
struct OnePole{
    double a=0,z=0;
    void set(double cutoff,double rate){a=std::exp(-2*kPi*cutoff/rate);}
    double run(double x){z=(1-a)*x+a*z;return z;}
};
double clamp(double v,double lo,double hi){return v<lo?lo:(v>hi?hi:v);}
// Parabolic vertex of y[i-1],y[i],y[i+1]; offset in -0.5…0.5.
double vertex(double a,double b,double c){double d=a-2*b+c;if(std::fabs(d)<1e-12)return 0;return clamp(0.5*(a-c)/d,-0.5,0.5);}
}

// Streaming band analysis: the file is pushed in pieces, only three energies
// per 5 ms frame are kept (about 8 MB for 30 minutes).
struct STBandOnsets{
    double rate=0;size_t hop=1,fill=0;
    OnePole l1,l2,h1,h2;
    double s[3]={0,0,0};
    std::vector<double> e[3];
};
extern "C" STBandOnsets*st_band_open(double rate,double hop_seconds,double*actual_hop){
    if(!(rate>=4000)||!(rate<=384000)||!(hop_seconds>=0.001)||!(hop_seconds<=0.1))return nullptr;
    STBandOnsets*b=new STBandOnsets();
    b->rate=rate;b->hop=std::max<size_t>(1,size_t(std::lround(rate*hop_seconds)));
    b->l1.set(150,rate);b->l2.set(150,rate);b->h1.set(4000,rate);b->h2.set(4000,rate);
    if(actual_hop)*actual_hop=double(b->hop)/rate; // frame times use the whole-sample hop
    return b;
}
extern "C" int st_band_push(STBandOnsets*b,const float*mono,size_t frames){
    if(!b||(!mono&&frames))return 0;
    if(b->e[0].size()+frames/b->hop+1>size_t(40)*1000*1000)return 0; // > ~55 h at 5 ms: refuse
    for(size_t i=0;i<frames;++i){
        double x=double(mono[i]);if(!std::isfinite(x))x=0;
        double lo=b->l2.run(b->l1.run(x));
        double belowHigh=b->h2.run(b->h1.run(x));
        double hi=x-belowHigh,md=belowHigh-lo;
        b->s[0]+=lo*lo;b->s[1]+=md*md;b->s[2]+=hi*hi;
        if(++b->fill==b->hop){
            for(int k=0;k<3;++k){b->e[k].push_back(std::log1p(1000.0*b->s[k]/double(b->hop)));b->s[k]=0;}
            b->fill=0;
        }
    }
    return 1;
}
extern "C" size_t st_band_count(const STBandOnsets*b){return b?b->e[0].size():0;}
extern "C" size_t st_band_finish(const STBandOnsets*b,float*low,float*mid,float*high,float*combined,size_t capacity){
    if(!b||!combined)return 0;
    size_t count=std::min(b->e[0].size(),capacity);
    if(count<2)return 0;
    float*out[3]={low,mid,high};
    std::vector<double> flux[3];
    for(int k=0;k<3;++k){
        const std::vector<double>&e=b->e[k];
        // Frame 0 counts as a rise from silence: a loop usually starts on a beat.
        flux[k].assign(count,0);flux[k][0]=e[0];double peak=flux[k][0];
        for(size_t i=1;i<count;++i){flux[k][i]=std::max(0.0,e[i]-e[i-1]);peak=std::max(peak,flux[k][i]);}
        if(peak>0)for(auto&v:flux[k])v/=peak;
        if(out[k])for(size_t i=0;i<count;++i)out[k][i]=float(flux[k][i]);
    }
    // Kick and hats carry the beat; the body band helps when there are no drums.
    for(size_t i=0;i<count;++i)combined[i]=float(0.45*flux[0][i]+0.2*flux[1][i]+0.35*flux[2][i]);
    return count;
}
extern "C" void st_band_close(STBandOnsets*b){delete b;}

extern "C" size_t st_band_onsets(const float*mono,size_t frames,double rate,double hop_seconds,
                                 float*low,float*mid,float*high,float*combined,size_t capacity,double*actual_hop){
    if(!mono||!combined||frames<2)return 0;
    STBandOnsets*b=st_band_open(rate,hop_seconds,actual_hop);if(!b)return 0;
    size_t n=st_band_push(b,mono,frames)?st_band_finish(b,low,mid,high,combined,capacity):0;
    st_band_close(b);
    return n;
}

extern "C" size_t st_beat_track(const float*onset,size_t count,double hop_seconds,double bpm_hint,
                                double*beats,size_t capacity,STBeatTrack*info){
    if(info)*info=STBeatTrack{0,0,0,0,0,0};
    if(!onset||!beats||count<64||!(hop_seconds>0.0005)||!(hop_seconds<0.1))return 0;
    std::vector<double> o(count);double mean=0;
    for(size_t i=0;i<count;++i){o[i]=std::isfinite(onset[i])?std::max(0.0,double(onset[i])):0;mean+=o[i];}
    mean/=double(count);double var=0;for(double v:o)var+=(v-mean)*(v-mean);
    double sd=std::sqrt(var/double(count));if(sd<1e-9)return 0;
    for(auto&v:o)v=(v-mean)/sd;
    // Tempo: autocorrelation, weighted around the hint (or 120 BPM) on a log scale.
    double centre=(bpm_hint>=40&&bpm_hint<=240)?bpm_hint:120,width=bpm_hint>=40&&bpm_hint<=240?0.35:1.0;
    size_t minLag=size_t(60/(240*hop_seconds)),maxLag=size_t(60/(40*hop_seconds))+1;
    if(minLag<2)minLag=2;
    if(maxLag>=count/2)maxLag=count/2-1;
    if(maxLag<=minLag+2)return 0;
    std::vector<double> ac(maxLag+2,0);
    for(size_t lag=minLag-1;lag<=maxLag+1&&lag<count;++lag){double s=0;for(size_t i=lag;i<count;++i)s+=o[i]*o[i-lag];ac[lag]=s/double(count-lag);}
    size_t best=0;double bestScore=-1e300;
    for(size_t lag=minLag;lag<=maxLag;++lag){
        double bpm=60/(double(lag)*hop_seconds),w=std::log2(bpm/centre)/width;
        double score=ac[lag]*std::exp(-0.5*w*w);
        if(ac[lag]>=ac[lag-1]&&ac[lag]>=ac[lag+1]&&score>bestScore){bestScore=score;best=lag;}
    }
    if(!best)return 0;
    double period=double(best)+vertex(ac[best-1],ac[best],ac[best+1]);
    // Dynamic programming: onset strength plus a penalty for intervals far from the period.
    const double tight=100;
    std::vector<double> score(count);std::vector<long> back(count,-1);
    size_t lo=size_t(std::max(1.0,period*0.5)),hi=size_t(period*2)+1;
    for(size_t t=0;t<count;++t){
        double bestPrev=0;long arg=-1;
        for(size_t d=lo;d<=hi&&d<=t;++d){
            double r=std::log(double(d)/period),s=score[t-d]-tight*r*r;
            if(arg<0||s>bestPrev){bestPrev=s;arg=long(t-d);}
        }
        score[t]=o[t]+(arg>=0?std::max(0.0,bestPrev):0);
        back[t]=arg>=0&&bestPrev>0?arg:-1;
    }
    // The last beat: best score within the last two periods (later silence only lowers it).
    size_t tail=count>size_t(2*period)?count-size_t(2*period):0;
    size_t end=tail;for(size_t t=tail;t<count;++t)if(score[t]>score[end])end=t;
    std::vector<size_t> path;for(long t=long(end);t>=0;t=back[size_t(t)])path.push_back(size_t(t));
    std::reverse(path.begin(),path.end());
    if(path.size()<4)return 0;
    // Refine each beat to the onset peak nearby (sub-frame).
    size_t n=std::min(path.size(),capacity);
    long reach=std::max(1L,long(period/8));
    for(size_t k=0;k<n;++k){
        long t=long(path[k]),peak=t;
        for(long d=-reach;d<=reach;++d){long u=t+d;if(u>0&&u<long(count)-1&&o[size_t(u)]>o[size_t(peak)])peak=u;}
        double pos=double(t);
        if(peak>0&&peak<long(count)-1&&o[size_t(peak)]>0.5)pos=double(peak)+vertex(o[size_t(peak-1)],o[size_t(peak)],o[size_t(peak+1)]);
        beats[k]=pos*hop_seconds;
    }
    if(info){
        // Least-squares line through the beats: overall tempo; spread over 4-beat windows: drift.
        double sx=0,sy=0,sxx=0,sxy=0;
        for(size_t k=0;k<n;++k){double x=double(k);sx+=x;sy+=beats[k];sxx+=x*x;sxy+=x*beats[k];}
        double dn=double(n),slope=(dn*sxy-sx*sy)/(dn*sxx-sx*sx);
        double sum=0;int windows=0;
        for(size_t k=0;k+4<n;++k){double local=(beats[k+4]-beats[k])/4;if(slope>0&&local>0){double r=local/slope-1;sum+=r*r;++windows;}}
        double onBeats=0,all=0;
        for(size_t k=0;k<n;++k){size_t f=size_t(std::lround(beats[k]/hop_seconds));if(f<count)onBeats+=std::max(0.0,double(onset[f]));}
        for(size_t i=0;i<count;++i)all+=std::max(0.0,double(onset[i]));
        double ratio=all>0?(onBeats/dn)/(all/double(count)):0;
        info->bpm=slope>0?60/slope:0;
        info->deviation_percent=windows?std::sqrt(sum/windows)*100:0;
        info->drum_clarity=clamp((ratio-1)/3,0,1);
        info->confidence=clamp(100*(0.35+0.65*info->drum_clarity)*(1-std::min(1.0,info->deviation_percent/12)),0,100);
        info->beats=int(n);info->first_beat=beats[0];
    }
    return n;
}

extern "C" int st_loop_seam(const float*mono,size_t frames,double rate,double start,double end,double beat_seconds,STLoopSeam*out){
    if(!mono||!out||!(rate>=4000)||!(start>=0)||!(end>start))return 0;
    size_t a=size_t(std::lround(start*rate)),b=size_t(std::lround(end*rate));
    if(b>frames)b=frames;
    size_t win=size_t(rate*0.03);
    if(b<a+2*win+2)return 0;
    auto rms=[&](size_t from,size_t to){double s=0;for(size_t i=from;i<to;++i){double v=mono[i];s+=v*v;}return std::sqrt(s/double(std::max<size_t>(1,to-from)));};
    double head=rms(a,a+win),endRms=rms(b-win,b),level=std::max(1e-6,0.5*(head+endRms));
    // Sample jump and slope jump where the loop wraps from end back to start.
    // A jump is only a click if it is larger than the steps the audio makes anyway.
    double jump=std::fabs(double(mono[b-1])-double(mono[a])),natural=0;
    for(size_t i=a+1;i<a+win;++i)natural+=std::fabs(double(mono[i])-double(mono[i-1]));
    for(size_t i=b-win+1;i<b;++i)natural+=std::fabs(double(mono[i])-double(mono[i-1]));
    natural/=double(2*win-2);
    out->click=clamp((jump-3*natural)/(1.5*level),0,1);
    // Compare the end with the level just before the other beats of the loop:
    // that is what the ear expects right before the loop starts again.
    double before=head;
    if(beat_seconds>0.1){double sum=0;int k=0;
        for(double t=start+beat_seconds;t<end-beat_seconds*0.5;t+=beat_seconds){
            size_t at=size_t(std::lround(t*rate));if(at<a+win||at>b)continue;sum+=rms(at-win,at);++k;}
        if(k)before=sum/k;}
    out->level_jump_db=20*std::log10(std::max(1e-6,endRms)/std::max(1e-6,before));
    if(beat_seconds>0){double beatsIn=(end-start)/beat_seconds;out->rhythm_error_ms=std::fabs(beatsIn-std::round(beatsIn))*beat_seconds*1000;}
    else out->rhythm_error_ms=0;
    out->ok=out->click<0.5&&std::fabs(out->level_jump_db)<6&&out->rhythm_error_ms<15?1:0;
    return 1;
}

extern "C" int st_grid_check(const float*onset,size_t count,double hop_seconds,double start,double end,double beat_seconds,STGridCheck*out){
    if(!onset||!out||count<8||!(hop_seconds>0)||!(beat_seconds>0.1)||!(end>start))return 0;
    *out=STGridCheck{0,0,0};
    double mean=0,peak=0;for(size_t i=0;i<count;++i){mean+=onset[i];peak=std::max(peak,double(onset[i]));}
    mean/=double(count);double var=0;for(size_t i=0;i<count;++i)var+=(onset[i]-mean)*(onset[i]-mean);
    double limit=std::max(mean+1.5*std::sqrt(var/double(count)),0.15*peak);
    double grid=beat_seconds/4,sum=0;int hits=0,total=0;
    long gap=std::max(1L,long(0.05/hop_seconds));long last=-gap;
    for(size_t i=1;i+1<count;++i){
        if(!(onset[i]>limit&&onset[i]>=onset[i-1]&&onset[i]>onset[i+1])||long(i)-last<gap)continue;
        last=long(i);
        double t=(double(i)+vertex(onset[i-1],onset[i],onset[i+1]))*hop_seconds;
        if(t<start-0.02||t>=end)continue;
        double rel=(t-start)/grid,off=std::fabs(rel-std::round(rel))*grid;
        ++total;sum+=off;if(off<=0.025)++hits;
    }
    out->onsets=total;
    if(total){out->on_grid_percent=100.0*hits/total;out->mean_offset_ms=1000*sum/total;}
    return 1;
}
