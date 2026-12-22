#include <bit>
#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <regex>
#include <string>
#include <cctype>
#include <vector>

namespace {
std::vector<double> onset(const float *x, size_t n) {
    std::vector<double> y(n, 0.0);
    double smoothed = 0;
    for (size_t i = 0; i < n; ++i) {
        double v = std::isfinite(x[i]) ? std::max(0.0, double(x[i])) : 0;
        y[i] = std::max(0.0, v - smoothed);
        smoothed = smoothed * .82 + v * .18;
    }
    return y;
}
// A syncopated bass line can repeat more clearly than its pulse. Only offer a
// tentative subdivision if the loud attacks themselves supply a repeated
// interval, the full waveform envelope repeats, and the grid is unambiguous.
// Neither the file name nor an assumed meter is used.
bool repeatedPulse(const std::vector<double>& y,const std::vector<size_t>& indices,
                   double peak,double hop,STAnalysis *r) {
    std::vector<size_t> strong;
    for (auto i:indices) if (y[i] >= .50*peak) strong.push_back(i);
    if (strong.size()<9) return false;
    const size_t limit=std::min(y.size()/3,size_t(std::ceil(5./hop)));
    if (!limit) return false;
    // Test only phrase lengths suggested by a repeat of the first loud attack.
    // Bound the cost on long recordings. Validate the winning grid on all hits.
    const size_t n=std::min(y.size(),size_t(std::ceil(24./hop)));
    double best=.60;
    size_t phrase=0;
    for (auto i:strong) {
        const auto candidate=i-strong.front();
        if (candidate>limit+2) break;
        if (candidate*hop<.55 || candidate<3) continue;
        for (size_t lag=candidate-2;lag<=std::min(limit,candidate+2);++lag) {
            double a=0,b=0,c=0;
            for(size_t j=lag;j<n;++j) {
                a+=y[j]*y[j-lag];b+=y[j]*y[j];c+=y[j-lag]*y[j-lag];
            }
            const double value=a/std::sqrt(std::max(1e-24,b*c));
            if(value>best) {best=value;phrase=lag;}
        }
    }
    if(!phrase) return false;
    double pulse=0;
    for(int count=2;count<=8;++count) {
        const double period=double(phrase)/count;
        if(period*hop<.2 || period*hop>2) continue;
        const double tolerance=std::max(2.,period*.055);
        size_t matches=0,grid=0;
        for(size_t j=1;j<strong.size();++j) {
            const double delta=double(strong[j]-strong[j-1]);
            if(std::abs(delta-period)<=tolerance) ++matches;
            if(std::abs(delta-std::round(4*delta/period)*period/4)<=tolerance) ++grid;
        }
        if(matches<3 || matches<.16*(strong.size()-1) || grid<.9*(strong.size()-1)) continue;
        if(pulse>0) return false; // two defensible pulse rates
        pulse=period;
    }
    if(!pulse) return false;
    r->bpm=60./(hop*pulse);
    r->confidence=std::min(.49,.5*best);
    r->ambiguous=1;
    r->first_beat_seconds=strong.front()*hop;
    return true;
}
void be32(std::vector<uint8_t>& v, uint32_t n) {
    for (int i = 3; i >= 0; --i) v.push_back(uint8_t(n >> (8 * i)));
}
void vlq(std::vector<uint8_t>& v, uint32_t n) {
    uint8_t b[4]; int count = 0;
    b[count++] = uint8_t(n & 127);
    while ((n >>= 7) && count < 4) b[count++] = uint8_t((n & 127) | 128);
    while (count) v.push_back(b[--count]);
}
}
int st_analyze(const float *x, size_t n, double hop, STAnalysis *r) {
    if (!r) return 0;
    *r = STAnalysis{0, 0, 0, 1};
    if (!x || n < 16 || n > 400000 || !std::isfinite(hop) || hop <= 0 || hop > .1 || n * hop < .5) return 0;
    for (size_t i=0;i<n;++i) if (!std::isfinite(x[i]) || x[i]<0) return 0;
    auto y = onset(x, n);
    double energy = 0;
    for (auto v : y) energy += v*v;
    if (energy < 1e-10) return 0;

    // At least three distinct attacks are required. A decaying onset caused by
    // a sustained sound must not be presented as a confidently detected beat.
    const double peak=*std::max_element(y.begin(),y.end());
    const double minimumGap=.06;
    std::vector<size_t> peakIndices;
    for (size_t i=0;i<n;++i) {
        if (y[i]<peak*.18 || (i && y[i]<y[i-1]) || (i+1<n && y[i]<=y[i+1])) continue;
        if (!peakIndices.empty() && (i-peakIndices.back())*hop<minimumGap) {
            if (y[i]>y[peakIndices.back()]) peakIndices.back()=i;
        } else peakIndices.push_back(i);
    }
    if (peakIndices.size()<3) return 0;
    std::vector<double> intervals;
    for (size_t i=1;i<peakIndices.size();++i)
        intervals.push_back((peakIndices[i]-peakIndices[i-1])*hop);

    // A broad 30–300 BPM search with observed attack intervals as an additional
    // cue. Correlation alone ties at whole multiples and used to halve 120 BPM.
    const int low=std::max(2,int(std::floor(60.0/300/hop)));
    const int high=std::min(int(n/2),int(std::ceil(60.0/30/hop)));
    if (high<low) return 0;
    double best=-1;
    int bestLag=low;
    std::vector<double> scores(high + 1, 0);
    std::vector<double> correlations(high+1,0);
    std::vector<double> intervalSupports(high+1,0);
    for (int lag = low; lag <= high; ++lag) {
        double a=0, b=0, c=0;
        for (size_t i=lag; i<n; ++i) { a+=y[i]*y[i-lag]; b+=y[i]*y[i]; c+=y[i-lag]*y[i-lag]; }
        const double correlation=a/std::sqrt(std::max(1e-24,b*c));
        const double period=lag*hop;
        double support=0;
        for (auto dt:intervals) {
            const double tolerance=std::max(2*hop,period*.06);
            if (std::abs(dt-period)<=tolerance) support+=1;
        }
        support/=intervals.size();
        intervalSupports[lag]=support;
        correlations[lag]=correlation;
        scores[lag]=.45*correlation+.55*support;
        if (scores[lag] > best) { best=scores[lag]; bestLag=lag; }
    }
    // A repeating bar/phrase can correlate strongly without being a beat.
    // Never use the full phrase as the pulse without direct interval support.
    if (correlations[bestLag]<.2 || best<.3 || intervalSupports[bestLag]<.1)
        return repeatedPulse(y,peakIndices,peak,hop,r) ? 1:0;
    double period=bestLag*hop;
    double total=0; int matchedIntervals=0;
    for (size_t i=1;i<peakIndices.size();++i) {
        double dt=(peakIndices[i]-peakIndices[i-1])*hop;
        if(std::abs(dt-period)<std::max(2*hop,period*.08)) { total+=dt; ++matchedIntervals; }
    }
    if(matchedIntervals>=2) period=total/matchedIntervals;
    // Fit a longer sequence of attacks on the selected pulse grid. Averaging
    // adjacent intervals alone biases the result when the first RMS window is
    // a few milliseconds later than subsequent attacks (notably after resampling).
    // This refines an already selected beat; it does not infer a time signature.
    const double coarsePeriod=bestLag*hop,origin=peakIndices.front()*hop;
    double sw=0,sx=0,sy=0,sxx=0,sxy=0,minimumTick=1e30,maximumTick=-1e30;
    size_t aligned=0;
    for(auto index:peakIndices){
        const double time=index*hop,tick=std::round((time-origin)/coarsePeriod);
        if(std::abs(time-origin-tick*coarsePeriod)>std::max(2*hop,coarsePeriod*.06))continue;
        const double weight=y[index]/peak;
        sw+=weight;sx+=weight*tick;sy+=weight*time;sxx+=weight*tick*tick;sxy+=weight*tick*time;
        minimumTick=std::min(minimumTick,tick);maximumTick=std::max(maximumTick,tick);++aligned;
    }
    const double denominator=sw*sxx-sx*sx;
    if(aligned>=6 && maximumTick-minimumTick>=4 && denominator>1e-12){
        const double fitted=(sw*sxy-sx*sy)/denominator;
        if(std::isfinite(fitted) && fitted>=coarsePeriod*.97 && fitted<=coarsePeriod*1.03)period=fitted;
    }
    r->bpm=std::clamp(60.0/period,30.0,300.0);
    r->confidence=std::clamp(best*std::min(1.0,peakIndices.size()/8.0),0.0,1.0);
    bool harmonic=false;
    for (double multiple:{.5,2.0}) {
        int lag=int(std::llround(bestLag*multiple));
        if (lag>=low && lag<=high) {
            for (int neighbour=std::max(low,lag-1);neighbour<=std::min(high,lag+1);++neighbour)
                if(correlations[neighbour]>.9*correlations[bestLag]) harmonic=true;
        }
    }
    r->ambiguous=(harmonic || best<.6 || peakIndices.size()<8) ? 1:0;
    // This is an attack candidate, not an asserted musical downbeat.
    r->first_beat_seconds=peakIndices.front()*hop;
    return 1;
}
double st_bar_count(double duration,double bpm,int numerator,int denominator) {
    if(!std::isfinite(duration)||duration<0||!std::isfinite(bpm)||bpm<20||bpm>600||
       numerator<1||numerator>32||denominator<1||denominator>32||(denominator&(denominator-1)))return -1;
    return duration*bpm/60/(double(numerator)*4/denominator);
}
size_t st_slices(const float *x,size_t n,double hop,double sensitivity,double *times,size_t cap) {
    if(!x || !times || !cap || n<3 || n>400000 || !std::isfinite(hop) || hop<=0 || hop>.1 || !std::isfinite(sensitivity)) return 0;
    for(size_t i=0;i<n;++i)if(!std::isfinite(x[i]) || x[i]<0)return 0;
    auto y=onset(x,n); double peak=*std::max_element(y.begin(),y.end());
    if(peak<1e-8) return 0;
    sensitivity=std::clamp(sensitivity,0.0,1.0);
    double threshold=peak*(.75-.65*sensitivity), last=-1;
    const double minimumGap=.012+.05*(1-sensitivity);
    size_t written=0;
    for(size_t i=1;i+1<n && written<cap;++i) {
        double t=i*hop;
        if(y[i]>=threshold && y[i]>=y[i-1] && y[i]>y[i+1] && t-last>=minimumGap) {
            times[written++]=t;last=t;
        }
    }
    return written;
}
int st_name_hint(const char *filename,int *note,int *velocity) {
    if(!filename || !note || !velocity)return 0;
    const std::string name(filename);if(name.size()>2048)return 0;
    std::smatch m;int flags=0;*note=60;*velocity=100;
    if(std::regex_search(name,m,std::regex(R"((?:^|[_ .-])note([0-9]{1,3})(?:[_ .-]|$))",std::regex::icase))) {
        int n=std::stoi(m[1].str());if(n<=127){*note=n;flags|=1;}
    }else if(std::regex_search(name,m,std::regex(R"((?:^|[_ .-])([A-Ga-g])([#b]?)(-?[0-9])(?:[_ .-]|$))"))) {
        char letter=char(std::toupper(static_cast<unsigned char>(m[1].str()[0])));
        const std::string letters="C D EF G A B";int semitone=int(letters.find(letter));
        int accidental=m[2].str()=="#"?1:(m[2].str()=="b"?-1:0);
        int n=(std::stoi(m[3].str())+1)*12+semitone+accidental;
        if(n>=0 && n<=127){*note=n;flags|=1;}
    }
    if(std::regex_search(name,m,std::regex(R"((?:^|[_ .-])v(?:el)?([0-9]{1,3})(?:[_ .-]|$))",std::regex::icase))) {
        int v=std::stoi(m[1].str());if(v>=1&&v<=127){*velocity=v;flags|=2;}
    }
    return flags;
}
int st_zone_bounds(const int *a,size_t n,int target,int minimum,int maximum,int *low,int *high) {
    if(!a||!n||n>128||!low||!high||minimum<0||maximum>127||minimum>maximum)return 0;
    for(size_t i=0;i<n;++i)if(a[i]<minimum||a[i]>maximum||(i&&a[i]<=a[i-1]))return 0;
    for(size_t i=0;i<n;++i)if(a[i]==target){
        *low=i ? (a[i-1]+a[i])/2+1:minimum;
        *high=i+1<n ? (a[i]+a[i+1])/2:maximum;
        return 1;
    }
    return 0;
}
size_t st_sample_plan(int first,int last,int step,const int *velocities,size_t layers,int *notes,int *strengths,size_t capacity){
    if(first<0||last>127||first>last||step<1||step>24||!velocities||!layers||layers>16)return 0;
    for(size_t i=0;i<layers;++i)if(velocities[i]<1||velocities[i]>127||(i&&velocities[i]<=velocities[i-1]))return 0;
    size_t count=size_t((last-first)/step+1)*layers;
    if(count>128)return 0;
    if(notes&&strengths&&capacity>=count){
        size_t index=0;
        for(size_t layer=0;layer<layers;++layer)for(int note=first;note<=last;note+=step){
            notes[index]=note;strengths[index++]=velocities[layer];
        }
    }
    return count;
}
// Clock pulses may pause this long before STAGE treats the clock as lost.
// 20 BPM sends a pulse every 125 ms; 0.5 s bridges several missing pulses.
constexpr double kClockDropout=.5;
struct STClock {
    double last=-1, bpm=0;
    std::vector<double> deltas;
    int64_t ticks=0;
    int64_t barOrigin=0; // tick of a bar 1 set by the app (meter change mid-run); Start/SPP clear it
    uint64_t epoch=1;
    bool running=false, known=false, firstPulse=false;
    int sppBytes=0, sppLSB=0;
    int drift=0, turn=0;
    double gap=0, follow=-1; // unconfirmed double-length interval and its first neighbour
    double startHost=-1; // first pulse after Start = beat 1
    double noise=.002;  // pulse timing spread (s), learned; starts careful (no false steps)
    bool cut=false;     // window was cut for a tempo step since the clock started
};
namespace {
void clockInterval(STClock &c,double dt){
    auto &d=c.deltas;
    // Eight beats of pulses, fitted with a straight line (least squares):
    // USB jitter of about 1 ms per pulse then moves 103 BPM by about 0.01 BPM.
    if(d.size()==192)d.erase(d.begin());
    d.push_back(dt);
    // On a fresh Start we still need twelve intervals. Once locked,
    // consecutive intervals can establish a step without a full-beat delay.
    if(c.bpm==0 && d.size()<6)return;
    const size_t n=d.size();
    if(n>=6){
        const double a=d[n-3],b=d[n-2],z=d[n-1];
        const double recent=(a+b+z)/3;
        const double prior=c.bpm>0 ? 2.5/c.bpm:(d[n-6]+d[n-5]+d[n-4])/3;
        const double low=std::min({a,b,z}),high=std::max({a,b,z});
        // Above the measured timing spread only: heavy USB jitter must not
        // fake a step (the robust slope below still catches real ones).
        const double jitter=c.bpm>0 ? c.noise:0;
        if(c.bpm>0 && (std::min(b,z)>prior*1.10+4*jitter||std::max(b,z)<prior*.90-4*jitter) &&
           std::abs(b-z)<=prior*.08){
            d.erase(d.begin(),d.end()-2);c.drift=0;c.turn=0;c.cut=true;
        }else if((low>prior*1.04||high<prior*.96) && std::abs(recent-prior)>2*jitter && high-low<=recent*.12){
            d.erase(d.begin(),d.end()-3);c.drift=0;c.turn=0;c.cut=true;
        }
    }
    // Tempo steps of about 0.5 % and more: robust slope (Theil-Sen, median of
    // all pair slopes) of the last 13 pulses. One late or bundled pulse cannot
    // move a median; a real change shows after about half of them.
    if(c.bpm>0 && d.size()>=36){
        const size_t w=12,base=d.size()-w;
        double at[13];at[0]=0;
        for(size_t i=0;i<w;++i)at[i+1]=at[i]+d[base+i];
        double slopes[78];size_t ns=0;
        for(size_t i=0;i<=w;++i)for(size_t j=i+1;j<=w;++j)slopes[ns++]=(at[j]-at[i])/double(j-i);
        std::nth_element(slopes,slopes+ns/2,slopes+ns);
        const double period=2.5/c.bpm,ratio=slopes[ns/2]/period;
        const double spread=c.noise*.074/period;
        if(std::abs(ratio-1)>std::max(.003,3*spread)){
            if(++c.turn>=3){d.erase(d.begin(),d.end()-8);c.turn=0;c.drift=0;c.cut=true;}
        }else c.turn=0;
    }
    // Small tempo steps (e.g. +1 BPM): the last beat stays clearly off the
    // long fit for a third of a beat, then only the recent pulses are kept.
    if(c.bpm>0 && d.size()>=72){
        double last=0;for(size_t i=d.size()-16;i<d.size();++i)last+=d[i];
        const double ratio=(2.5*16/last)/c.bpm;
        if(std::abs(ratio-1)>.006){if(++c.drift>=8){d.erase(d.begin(),d.end()-16);c.drift=0;c.cut=true;}}
        else c.drift=0;
    }
    const size_t m=d.size();
    double ordered[192];
    std::copy(d.begin(),d.end(),ordered);
    std::sort(ordered,ordered+m);
    const double median=ordered[m/2];
    // Pulse times from the intervals; fit time = offset + k * period.
    // Pulses that arrive in a burst or after a gap are left out of the fit.
    double t[193];t[0]=0;
    for(size_t i=0;i<m;++i)t[i+1]=t[i]+d[i];
    auto fit=[&](double guess,double tolerance)->double{
        double sk=0,st=0,skk=0,skt=0;int count=0;
        // residuals against the guessed line through the mean
        double mk=0,mt=0;for(size_t k=0;k<=m;++k){mk+=double(k);mt+=t[k];}
        mk/=double(m+1);mt/=double(m+1);
        for(size_t k=0;k<=m;++k){
            const double expected=mt+(double(k)-mk)*guess;
            if(std::abs(t[k]-expected)>tolerance)continue;
            sk+=double(k);st+=t[k];skk+=double(k)*k;skt+=double(k)*t[k];++count;
        }
        const double den=count*skk-sk*sk;
        if(count<3||den<=0)return guess;
        return (count*skt-sk*st)/den;
    };
    double elapsed=0;int used=0;
    for(double interval:d)if(std::abs(interval-median)<=std::max(.002,median*.15)){elapsed+=interval;++used;}
    // Average over the whole window: packet bursts move single pulses but
    // never the total time, so it is the fallback whenever the fit is unsure.
    // A last pulse held back (sent together with the next one) is left out
    // until its partner arrives; it would move the whole-window average.
    const double mean=m>=7 && d[m-1]>1.5*median ? t[m-1]/double(m-1):t[m]/double(m);
    double period=used*2>=int(m) ? elapsed/used:mean;
    if(m>=6){
        period=fit(period,std::max(.004,median*.5));
        period=fit(period,std::max(.003,median*.25));
        if(!(period>0) || std::abs(period/mean-1)>.02)period=mean;
        // Timing spread for the step test: median distance from the line.
        double mk=double(m)/2,mt=0,dev[193];
        for(size_t k=0;k<=m;++k)mt+=t[k];
        mt/=double(m+1);
        for(size_t k=0;k<=m;++k)dev[k]=std::abs(t[k]-(mt+(double(k)-mk)*period));
        std::nth_element(dev,dev+(m+1)/2,dev+m+1);
        // Slowly, and not while a step is suspected: a change must not raise its own bar.
        // From the start on (heavy jitter is learned before the step tests run),
        // after a step cut only once the window is long again.
        if(c.turn==0 && (m>=48 || !c.cut))c.noise=.9*c.noise+.1*std::clamp(dev[(m+1)/2]*1.4826,.0002,.004);
    }
    if(!(period>0))return;
    const double estimate=2.5/period;
    // Only absorb rounding at a supported endpoint. An implausible
    // stream must not claim to be a valid 20 or 600 BPM clock.
    c.bpm=estimate>=19.999999 && estimate<=600.000001 ?
          std::clamp(estimate,20.,600.):0;
}
// Wait for two regular neighbours before counting a single lost clock.
// A late packet often includes its partner. A real half-tempo change
// produces another long interval. In both cases replay the measured data.
void observePulse(STClock &c,double dt){
    const auto near=[](double interval,double p){
        return std::abs(interval-p)<=std::min(.0016,p*.065);
    };
    const double period=c.bpm>0 ? 2.5/c.bpm:0;
    if(c.gap>0){
        if(c.follow<0 && near(dt,period)){c.follow=dt;return;}
        if(c.follow>0 && near(dt,period) &&
           std::abs(c.gap+c.follow+dt-4*period)<=std::min(.002,period*.08)){
            ++c.ticks;
            clockInterval(c,c.gap*.5);
            clockInterval(c,c.gap*.5);
        }else clockInterval(c,c.gap);
        if(c.follow>=0)clockInterval(c,c.follow);
        c.gap=0;c.follow=-1;
    }else if(c.running && c.known && !c.firstPulse && period>0 &&
             c.deltas.size()>=24 && near(dt-period,period) &&
             std::all_of(c.deltas.end()-24,c.deltas.end(),[&](double v){return near(v,period);})){
        c.gap=dt;c.follow=-1;return;
    }
    clockInterval(c,dt);
}

}
STClock *st_clock_create(){return new STClock();}
void st_clock_destroy(STClock *c){delete c;}
void st_clock_reset(STClock *c){if(c){const auto epoch=c->epoch+1;*c=STClock();c->epoch=epoch;}}
void st_clock_byte(STClock *c,uint8_t b,double t) {
    if(!c || !std::isfinite(t)) return;
    if(b==0xF8) {
        if(c->last>=0) {
            double dt=t-c->last;
            if(dt<0 || dt>=.15){c->gap=0;c->follow=-1;}
            if(dt>=0 && dt<.15)observePulse(*c,dt);
            else if(dt>=.15 && dt<kClockDropout && c->bpm>0) {
                // Short dropout (USB hiccup, registration load): keep tempo and
                // position. Count the pulses the keyboard sent meanwhile.
                const double pulse=2.5/c->bpm;
                const auto missing=int64_t(std::llround(dt/pulse))-1;
                if(c->running && !c->firstPulse && missing>0)c->ticks+=missing;
            }
            else if(dt>=.15 || dt<0) {
                // Long gap: tempo and bar position are gone, and so is beat 1 of the old Start
                // (Build 69: BEREIT must wait for a new Start, not launch in the stale phase).
                c->deltas.clear();c->bpm=0;c->known=false;c->cut=false;c->startHost=-1;
            }
        }
        c->last=t;
        // Beat 1 only for a start from the top (Start, or Song Position 0 + Continue).
        if(c->running){if(c->firstPulse){c->firstPulse=false;c->startHost=c->ticks==0?t:-1;}else ++c->ticks;}
        return;
    }
    // Realtime can interleave with SPP without disturbing its byte state.
    if(b==0xFA||b==0xFB||b==0xFC||b==0xF2){c->gap=0;c->follow=-1;}
    if(b==0xFA){
        ++c->epoch;c->running=true;c->known=true;c->firstPulse=true;c->ticks=0;c->barOrigin=0;c->startHost=-1;
        // A new Start can also change the style/tempo. Do not mark the last
        // transport's rate fresh on receipt of the very first clock pulse.
        c->last=-1;c->bpm=0;c->deltas.clear();c->cut=false;return;
    }
    if(b==0xFB){c->running=true;return;}
    if(b==0xFC){c->running=false;c->startHost=-1;return;}
    if(b>=0xF8)return;
    if(b==0xF2){c->sppBytes=1;return;}
    if(b&0x80){c->sppBytes=0;return;}
    if(c->sppBytes==1){c->sppLSB=b;c->sppBytes=2;}
    else if(c->sppBytes==2){++c->epoch;c->ticks=((b<<7)|c->sppLSB)*6;c->barOrigin=0;c->known=true;c->firstPulse=true;c->startHost=-1;c->sppBytes=0;}
}
double st_clock_bpm(const STClock*c){return c?c->bpm:0;}
int st_clock_running(const STClock*c){return c&&c->running;}
int st_clock_fresh(const STClock*c,double now){return c&&c->last>=0&&now>=c->last&&now-c->last<kClockDropout&&c->bpm>0;}
int64_t st_clock_ticks(const STClock*c){return c?c->ticks:0;}
int64_t st_clock_bar_origin(const STClock*c){return c?c->barOrigin:0;}
void st_clock_set_bar_origin(STClock*c,int64_t tick){if(c&&tick>=0&&tick<=c->ticks+96*32)c->barOrigin=tick;}
int st_clock_position_known(const STClock*c){return c&&c->known;}
double st_clock_next_bar(const STClock*c,double now,int beats) {
    return st_clock_next_bar_signature(c,now,beats,4);
}
double st_clock_next_bar_signature(const STClock*c,double now,int numerator,int denominator) {
    if(!c || !c->known || !c->running || !st_clock_fresh(c,now) ||
       numerator<1 || numerator>32 || denominator<1 || denominator>32 || (denominator&(denominator-1))) return -1;
    const int64_t perBar=96*numerator/denominator;
    if(perBar<1)return -1;
    auto remaining=perBar-(((c->ticks-c->barOrigin)%perBar+perBar)%perBar);
    double when=c->last+remaining*60.0/(c->bpm*24.0);
    // Never return a past deadline after the caller was delayed.
    double bar=double(numerator)*4/denominator*60.0/c->bpm;
    while(when<=now+.015)when+=bar;
    return when;
}
size_t st_midi_file(const STNote*notes,size_t n,double bpm,int num,int den,uint8_t*out,size_t cap) {
    if((n&&!notes)||n>100000 || !std::isfinite(bpm)||bpm<20||bpm>600||num<1||num>32 ||
        den<1||den>32||(den&(den-1)))return 0;
    struct Event{uint32_t t;bool on;uint8_t note,vel,ch;};
    std::vector<Event> ev;
    for(size_t i=0;i<n;++i){auto q=notes[i];
        if(!std::isfinite(q.beat)||!std::isfinite(q.length)||q.beat<0||q.length<=0||
            q.beat+q.length>500000||q.note>127||q.velocity<1||q.velocity>127||q.channel>15)return 0;
        const auto start=uint32_t(std::llround(q.beat*480));
        const auto end=std::max(start+1,uint32_t(std::llround((q.beat+q.length)*480)));
        ev.push_back({start,true,q.note,q.velocity,q.channel});
        ev.push_back({end,false,q.note,0,q.channel});
    }
    std::stable_sort(ev.begin(),ev.end(),[](auto a,auto b){return a.t!=b.t?a.t<b.t:a.on<b.on;});
    uint32_t us=uint32_t(std::llround(60000000/bpm));int exp=0;while((1<<exp)<den)++exp;
    std::vector<uint8_t> track={0,0xFF,0x51,3,uint8_t(us>>16),uint8_t(us>>8),uint8_t(us),
        0,0xFF,0x58,4,uint8_t(num),uint8_t(exp),24,8};
    uint32_t prev=0;
    for(auto e:ev){vlq(track,e.t-prev);prev=e.t;track.push_back(uint8_t((e.on?0x90:0x80)|e.ch));track.push_back(e.note);track.push_back(e.vel);}
    track.insert(track.end(),{0,0xFF,0x2F,0});
    std::vector<uint8_t> file={'M','T','h','d',0,0,0,6,0,0,0,1,1,0xE0,'M','T','r','k'};
    be32(file,uint32_t(track.size()));file.insert(file.end(),track.begin(),track.end());
    if(out && cap>=file.size())std::memcpy(out,file.data(),file.size());
    return file.size();
}

// A bounded continuous rate correction; never seek or wrap the measured timeline.
// Return 0 when a transport jump/stale measurement requires an explicit restart.
double st_sync_rate(double base,double expected,double actual) {
    if(!std::isfinite(base)||!std::isfinite(expected)||!std::isfinite(actual)||
       base<1.0/32||base>32||expected<0||actual<0)return 0;
    const double error=(expected-actual)/base;
    if(std::abs(error)>.25)return 0;
    const double correction=std::abs(error)<=.002 ? 0:std::copysign(std::abs(error)-.002,error)/2;
    return std::max(1.0/32,std::min(32.0,base*(1+std::max(-.01,std::min(.01,correction)))));
}
double st_clock_quarter_position(const STClock*c,double now) {
    if(!c||!c->known||!c->running||!st_clock_fresh(c,now))return -1;
    // Normally stay within the current pulse. During a tolerated dropout keep
    // counting time so audio and position do not drift apart.
    const double elapsed=std::max(0.0,(now-c->last)*c->bpm/60);
    return double(c->ticks)/24+std::min(elapsed,std::max(1.0/24,elapsed-.5/24));
}
uint64_t st_clock_epoch(const STClock*c){return c?c->epoch:0;}
double st_clock_start_host(const STClock*c){return c&&c->running ? c->startHost:-1;}

// Propose a live loop. Automatic mode requires independent evidence from pulse,
// duration, attacks and boundaries. A requested grid is allowed to fit a phrase
// with an uncertain pulse, but will not present that as detected meter.
size_t st_live_grid(const float* x,size_t n,double hop,double duration,double detected,
                    int numerator,int denominator,double subdivision,int bars,
                    int requested,STWarpPoint* out,size_t cap,STLiveGrid* info) {
    if(!info)return 0;
    *info=STLiveGrid{};
    if(!x||n<16||n>400000||!out||cap<2||!std::isfinite(hop)||hop<.001||hop>.025||
       !std::isfinite(duration)||duration<.1||duration>1800||std::abs(n*hop-duration)>hop+.000001||
       !std::isfinite(detected)||detected<0||detected>600||numerator<1||numerator>16||
       denominator<1||denominator>32||(denominator&(denominator-1))||
       !std::isfinite(subdivision)||subdivision<0||subdivision>64||bars<0||bars>128)return 0;
    double peak=0;
    for(size_t i=0;i<n;++i){if(!std::isfinite(x[i])||x[i]<0)return 0;peak=std::max(peak,double(x[i]));}
    if(peak<.00001)return 0;
    size_t first=0,last=n-1;
    while(first+1<n&&x[first]<peak*.008)++first;
    while(last>first&&x[last]<peak*.008)--last;
    const auto env=onset(x,n);
    const double high=*std::max_element(env.begin(),env.end());
    std::vector<size_t> hits;
    for(size_t i=first;i<=last;++i){
        if(env[i]<.17*high||(i&&env[i]<env[i-1])||(i+1<n&&env[i]<=env[i+1]))continue;
        if(!hits.empty()&&(i-hits.back())*hop<.066){
            if(env[i]>env[hits.back()])hits.back()=i;
        }else hits.push_back(i);
    }
    const double qbar=4.*numerator/denominator;
    double start=first*hop;
    if(start<2*hop)start=0;
    // Refuse to throw away a quiet introduction or to make a dominant offbeat the downbeat.
    if(!requested && (hits.size()<4 || hits[0]*hop-start>.042 || start>2.0))return 0;
    std::vector<double> intervals;
    for(size_t i=1;i<hits.size();++i)intervals.push_back((hits[i]-hits[i-1])*hop);
    double period=detected>=20 ? 60./detected:0;
    if(intervals.size()>=3){
        auto ordered=intervals;
        std::sort(ordered.begin(),ordered.end());
        const double median=ordered[ordered.size()/2];
        const bool direct=median>=.2&&median<=1.5&&
            std::all_of(ordered.begin(),ordered.end(),[median](double dt){return std::abs(dt-median)<=.31*median;});
        if(direct&&(period==0||std::abs(period-median)<median*.25)){
            const double fitted=double(hits.back()-hits.front())*hop/(hits.size()-1);
            if(fitted>=.2 && fitted<=1.5)period=fitted;
        }
        // A regular stream of eighth notes at 120 BPM is easily misread as
        // quarter notes at 240. Only infer groups from repeated loud downbeats,
        // a complete phrase, and consistent attack spacing across every bar.
        const double unit=(duration-start)/hits.size();
        if(!bars && unit>=.075 && unit<=1.25 && hits.size()>=6 &&
           std::all_of(ordered.begin(),ordered.end(),[unit](double dt){return std::abs(dt-unit)<=.27*unit;})){
            for(size_t group=2;group<=16;++group){
                if(hits.size()%group || hits.size()<group*2 || hits.size()>group*128)continue;
                bool consistent=true;
                for(size_t j=0;j<hits.size();j+=group){
                    const double down=env[hits[j]];
                    double strongest=0,sum=0;
                    for(size_t k=1;k<group;++k){
                        strongest=std::max(strongest,env[hits[j+k]]);
                        sum+=env[hits[j+k]];
                    }
                    if(down<.65*high || down<1.10*strongest || down*(group-1)<1.24*sum ||
                       std::abs(hits[j]*hop-start-j*unit)>.16*unit){
                        consistent=false;
                        break;
                    }
                }
                if(!consistent)continue;
                const int suggestedUnit=unit<.15625 ? 16:(unit<.3125 ? 8:4);
                const double suggestedQuarter=unit*suggestedUnit/4.;
                info->hint_numerator=int(group);
                info->hint_denominator=suggestedUnit;
                info->hint_bars=int(hits.size()/group);
                info->hint_bpm=60./suggestedQuarter;
                const double pulses=qbar*suggestedUnit/4.;
                if(int(group)==numerator && denominator>=8){
                    period=unit*denominator/4.;
                }else if(std::abs(pulses-group)<1e-6 || (denominator>=8 && std::abs(std::remainder(pulses,group))<1e-6)){
                    period=suggestedQuarter;
                }else if(!requested && numerator!=int(group) &&
                         (group%2==1 || numerator%2==1) &&
                         std::abs(std::remainder(pulses,group))>1e-6){
                    return 0;
                }else if(requested && std::abs(pulses-group)>.0001){
                    period=suggestedQuarter;
                }
                break;
            }
        }
    }
    if(period<=0 || duration-start<.1)return 0;
    const double nominal=(duration-start)/period/qbar;
    const int count=bars>0 ? bars:std::max(1,int(std::round(nominal)));
    if(count>128)return 0;
    const double quarters=count*qbar;
    double end=duration;
    const double predicted=start+quarters*period;
    if(!requested){
        if(quarters<3.99 || quarters>512 || std::abs(predicted-duration)>std::min(period*.72,0.65))return 0;
        if(std::abs(predicted-duration)>.075*period){
            if((last+1)*hop>std::min(duration,predicted)-.025)return 0;
            end=predicted;
        }
    }
    // Preserve the full audible region when doing a user-requested length fit.
    if(requested && bars==0 && std::abs(predicted-duration)<period*.72 &&
       (last+1)*hop<std::min(duration,predicted)-.035 && std::abs(predicted-duration)>.06*period)
        end=predicted;
    const double fit=(end-start)/quarters;
    if(!std::isfinite(fit) || fit<.1-1e-8 || fit>3.0+1e-8)return 0;
    if(!requested&&std::abs(fit-period)>.05*period)return 0;
    info->start=start;info->end=end;info->bpm=60./fit;info->bars=count;
    const double step=subdivision>0 ? subdivision:std::min(1.0,4.0/denominator);
    if(step<.02)return 0;
    // Strongest plausible attack per cell. Never pull two attacks to one time.
    const int cells=int(std::ceil(quarters/step-1e-7));
    if(cells<1 || cells>65536)return 0;
    std::vector<int> pick(cells,-1);
    std::vector<double> scores(cells,0);
    const double cell=step*fit;
    const double window=std::min(requested ? .145:.090,cell*(requested ? .43:.205));
    for(auto i:hits) {
        double t=i*hop;
        int k=int(std::llround((t-start)/cell));
        if(k<0||k>=cells)continue;
        double delta=std::abs(t-(start+k*cell));
        if(delta>window)continue;
        double score=env[i]*(1-.45*delta/window);
        if(score>scores[k]){scores[k]=score;pick[k]=int(i);}
    }
    size_t matched=0;double worst=0;
    std::vector<STWarpPoint> points={{start,0}};
    std::vector<double> strengths(cells,0);
    for(int k=0;k<cells;++k) {
        if(pick[k]<0)continue;
        ++matched;
        strengths[k]=env[pick[k]];
        if(k==0)continue;
        const double original=pick[k]*hop;
        const double ideal=start+cell*k;
        if(original-start<.025||end-original<.025||quarters-k*step<.01)continue;
        // A dotted note can leave a fraction of a cell before the loop ends.
        // Keep both boundaries fixed. Omit an explicit snap if it would make
        // the adjacent audio too short or too long to render cleanly.
        if(requested){
            const auto &prev=points.back();
            const double before=(original-prev.seconds)/((k*step-prev.quarter)*fit);
            const double after=(end-original)/((quarters-k*step)*fit);
            if(before<.42||before>1.8||after<.42||after>1.8)continue;
        }
        worst=std::max(worst,std::abs(original-ideal));
        points.push_back({original,k*step});
    }
    if(!requested){
        // Eighth-note meters can have a pulse only on the quarters.
        if(pick[0]<0 || matched<4 || double(matched)/cells<(denominator>4 ? .45:.73))return 0;
        const int group=int(std::llround(qbar/step));
        if(group>1 && count>=2){
            std::vector<double> accents(group,0);
            for(int i=0;i<cells;++i)accents[i%group]+=strengths[i];
            if(accents.front()<.45 * *std::max_element(accents.begin(),accents.end()))return 0;
        }
        // A clearly accented conflicting meter must be confirmed by the player.
        for(int alt:{3,4,5,7}){
            if(alt==group || group%alt==0 || cells<alt*3 || cells%alt)continue;
            double firsts=0,others=0;
            for(int i=0;i<cells;++i) (i%alt==0 ? firsts:others)+=strengths[i];
            if(firsts>0 && firsts*(alt-1)>others*1.65)return 0;
        }
    }
    points.push_back({end,quarters});
    info->matched=int(matched);info->cells=cells;info->deviation=worst;
    // Skip offline processing for sample grid jitter and already straight files.
    if(worst<=std::max(2.2*hop,requested ? .009:.014) || points.size()<3){
        points={{start,0},{end,quarters}};
    }else{
        // Keep only anchors where linear interpolation misses the attack by >6 ms.
        std::vector<size_t> keep{0};
        std::vector<std::pair<size_t,size_t>> work{{0,points.size()-1}};
        while(!work.empty()){
            const auto part=work.back();work.pop_back();
            const auto &a=points[part.first],&b=points[part.second];
            double maxError=.006;size_t split=0;
            for(size_t j=part.first+1;j<part.second;++j){
                const double expected=a.seconds+(b.seconds-a.seconds)*(points[j].quarter-a.quarter)/(b.quarter-a.quarter);
                const double error=std::abs(expected-points[j].seconds);
                if(error>maxError){split=j;maxError=error;}
            }
            if(split){
                work.emplace_back(part.first,split);work.emplace_back(split,part.second);
            }else keep.push_back(part.second);
            if(keep.size()>513 || work.size()>513)return 0;
        }
        std::sort(keep.begin(),keep.end());
        std::vector<STWarpPoint> compact;
        for(auto index:keep)compact.push_back(points[index]);
        points.swap(compact);
    }
    if(points.size()>cap || points.size()>513)return 0;
    for(size_t i=1;i<points.size();++i){
        double ratio=(points[i].seconds-points[i-1].seconds)/((points[i].quarter-points[i-1].quarter)*fit);
        if(!std::isfinite(ratio)||ratio<(requested ? .42:.64)||ratio>(requested ? 1.8:1.36))return 0;
    }
    std::copy(points.begin(),points.end(),out);
    return points.size();
}


// ---- Chord following -------------------------------------------------------
int st_chord_detect(const int *notes,size_t count,int *root,int *type){
    if(!notes||!root||!type||count==0||count>32)return 0;
    unsigned set=0;int bass=128;
    for(size_t i=0;i<count;++i){
        if(notes[i]<0||notes[i]>127)return 0;
        set|=1u<<(notes[i]%12);bass=std::min(bass,notes[i]);
    }
    struct Shape{unsigned mask;int type;};
    // Full chords first; partial shapes (no fifth) only score lower.
    static const Shape shapes[]={
        {0x091,0},{0x089,1},{0x491,2},{0x891,3},{0x489,4},{0x049,5},{0x111,6},{0x0A1,7},
        {0x081,8},{0x011,0},{0x009,1},{0x411,2},{0x001,9}};
    int bestScore=-1000,bestRoot=-1,bestType=-1;
    for(int r=0;r<12;++r){
        if(!(set&(1u<<r)))continue;
        const unsigned rel=((set>>r)|(set<<(12-r)))&0xFFFu;
        for(const auto &shape:shapes){
            if((rel&shape.mask)!=shape.mask)continue;
            const int size=std::popcount(unsigned(shape.mask));
            const int extra=std::popcount(unsigned(rel&~shape.mask));
            const int score=size*10-extra*4+(r==bass%12 ? 3:0);
            if(score>bestScore){bestScore=score;bestRoot=r;bestType=shape.type;}
        }
    }
    if(bestRoot<0)return 0;
    *root=bestRoot;*type=bestType;return 1;
}
int st_yamaha_chord_sysex(const uint8_t *d,size_t n,int *root,int *type){
    if(!d||!root||!type||n!=9||d[0]!=0xF0||d[1]!=0x43||d[2]!=0x7E||d[3]!=0x02||d[8]!=0xF7)return 0;
    const int note=d[4]&0x0F,accidental=(d[4]>>4)&0x07;
    if(note<1||note>7||accidental>6||d[5]>34)return 0;
    static const int base[8]={0,0,2,4,5,7,9,11};
    *root=((base[note]+accidental-3)%12+12)%12;*type=d[5];return 1;
}
int st_master_transpose_sysex(const uint8_t *d,size_t n,int *semitones){
    if(!d||!semitones||n<8||d[0]!=0xF0||d[n-1]!=0xF7)return 0;
    if(n==9&&d[1]==0x43&&(d[2]&0xF0)==0x10&&d[3]==0x4C&&d[4]==0&&d[5]==0&&d[6]==0x06){
        if(d[7]<0x28||d[7]>0x58)return 0;
        *semitones=int(d[7])-0x40;return 1;
    }
    if(n==8&&d[1]==0x7F&&d[3]==0x04&&d[4]==0x04){
        const int value=int(d[6])-0x40;
        if(value<-24||value>24)return 0;
        *semitones=value;return 1;
    }
    return 0;
}
int st_chord_shift(int key,int root){
    if(key<0||key>11||root<0||root>11)return 0;
    int shift=((root-key)%12+12)%12;
    if(shift>6)shift-=12;
    return shift;
}
