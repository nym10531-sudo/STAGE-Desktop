// Time-Slice style placement: cut at every attack, put each slice unstretched
// at its exact grid position. Used by "Auf 4/4 anpassen" > "Slices".
#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <vector>

extern "C" {

size_t st_refine_onsets(const float *mono,size_t frames,double rate,double *times,size_t count,double window){
    if(!mono || !times || frames<64 || !(rate>=8000) || !(window>0))return 0;
    const auto block=std::max<long>(8,long(std::lround(rate*.0015)));
    const auto before=std::max<long>(16,long(std::lround(rate*.005)));
    const auto step=std::max<long>(1,long(std::lround(rate*.00025)));
    const long n=long(frames);
    std::vector<double> sums(size_t(n)+1,0.);
    for(long i=0;i<n;++i){const double v=std::isfinite(mono[i]) ? mono[i]:0.;sums[size_t(i+1)]=sums[size_t(i)]+v*v;}
    auto energy=[&](long a,long b){a=std::clamp(a,0L,n);b=std::clamp(b,0L,n);return b>a ? (sums[size_t(b)]-sums[size_t(a)])/double(b-a):0.;};
    size_t done=0;
    for(size_t i=0;i<count;++i){
        const double t=times[i];
        if(!std::isfinite(t))continue;
        const long from=long(std::floor((t-window)*rate)),to=long(std::ceil((t+window*.5)*rate));
        double loudest=0;
        for(long x=from;x<=to;x+=step)loudest=std::max(loudest,energy(x,x+block));
        if(!(loudest>0))continue;
        double best=-1;long at=-1;
        for(long x=std::max(from,0L);x<=std::min(to,n-block);x+=step){
            const double now=energy(x,x+block);
            if(now<loudest*.1)continue;
            const double score=now/(energy(x-before,x)+loudest*1e-4);
            if(score>best*1.0001){best=score;at=x;}
        }
        if(at>=0){times[i]=double(at)/rate;++done;}
    }
    // Keep strictly ascending order after refinement.
    for(size_t i=1;i<count;++i)if(times[i]<=times[i-1])times[i]=times[i-1]+1/rate;
    return done;
}

size_t st_slice_targets(const STWarpPoint *map,size_t map_count,const double *onsets,size_t count,
                        double grid,double tolerance,double bpm,double *src,double *dst,size_t capacity){
    if(!map || map_count<2 || !src || !dst || capacity<1 || !(bpm>0) || !(grid>0) || tolerance<0)return 0;
    const double start=map[0].seconds,end=map[map_count-1].seconds;
    const double q0=map[0].quarter,q1=map[map_count-1].quarter;
    if(!(end>start) || !(q1>q0))return 0;
    size_t n=0;src[n]=start;dst[n]=0;++n;
    const double dstEnd=(q1-q0)*60/bpm;
    for(size_t i=0;onsets && i<count && n<capacity;++i){
        const double t=onsets[i];
        if(!std::isfinite(t) || t<=start+.005 || t>=end-.005)continue;
        double q=st_warp_quarter(map,map_count,t);
        if(!std::isfinite(q) || q<=q0 || q>=q1)continue;
        const double snapped=q0+std::round((q-q0)/grid)*grid;
        if(std::abs(q-snapped)<=tolerance)q=snapped;
        const double d=(q-q0)*60/bpm;
        if(d<=dst[n-1]+.010 || t<=src[n-1]+.010 || d>=dstEnd-.005)continue;
        src[n]=t;dst[n]=d;++n;
    }
    return n;
}

int st_slice_place(const float *in,size_t frames,double rate,const double *src,const double *dst,size_t count,
                   double src_end,double dst_end,float *out,size_t out_frames){
    if(!in || !out || !src || !dst || count<1 || !(rate>=8000) || out_frames<1)return -1;
    std::fill(out,out+out_frames,0.f);
    const long pre=std::max<long>(4,long(std::lround(rate*.0015)));
    const long inN=long(frames),outN=long(out_frames);
    for(size_t i=0;i<count;++i){
        const double nextSrc=i+1<count ? src[i+1]:src_end,nextDst=i+1<count ? dst[i+1]:dst_end;
        const long s0=long(std::lround(src[i]*rate)),d0=long(std::lround(dst[i]*rate));
        const long len=std::min(long(std::lround(nextSrc*rate))-s0,long(std::lround(nextDst*rate))-d0);
        if(len<=0)continue;
        const bool last=i+1==count;
        const long from=i==0 ? 0:-pre,to=last ? len:len;
        for(long k=from;k<to;++k){
            const long si=s0+k,di=d0+k;
            if(si<0 || si>=inN || di<0 || di>=outN)continue;
            double gain=1;
            if(k<0)gain=double(k+pre)/double(pre);
            // Crossfade: fade out over the next slice's pre-roll.
            if(!last && k>=len-pre)gain*=double(len-k)/double(pre);
            const float v=std::isfinite(in[si]) ? in[si]:0.f;
            out[di]+=float(v*gain);
        }
    }
    return 0;
}

}
