#include "StageCore.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <new>

namespace {
struct Config{int enabled=0,num=4,den=4;double host=0,quarter=0,bpm=120,gain=.1,latency=0;uint64_t epoch=0;};
}
struct STClick{
    std::atomic<uint64_t> serial{0},epoch{0};
    std::atomic<int> enabled{0},num{4},den{4};
    std::atomic<double> host{0},quarter{0},bpm{120},gain{.1},latency{0};
    Config last{};
    int64_t beat=std::numeric_limits<int64_t>::min();
    uint64_t renderedEpoch=0;
    double age=1,frequency=1100;
};
static_assert(std::atomic<double>::is_always_lock_free,"Click requires lock-free 64-bit atomics");
static_assert(std::atomic<uint64_t>::is_always_lock_free,"Click requires lock-free 64-bit atomics");
extern "C" STClick*st_click_create(void){return new(std::nothrow) STClick;}
extern "C" void st_click_destroy(STClick*c){delete c;}
extern "C" int st_click_set(STClick*c,int enabled,double host,double quarter,double bpm,int num,int den,double gain,double latency,uint64_t epoch){
    if(!c||(enabled!=0&&enabled!=1)||!std::isfinite(host)||host<0||!std::isfinite(quarter)||std::abs(quarter)>1e9||
       !std::isfinite(bpm)||bpm<20||bpm>600||num<1||num>32||
       (den!=1&&den!=2&&den!=4&&den!=8&&den!=16&&den!=32)||
       !std::isfinite(gain)||gain<0||gain>.3||!std::isfinite(latency)||latency<0||latency>2)return 0;
    c->serial.fetch_add(1,std::memory_order_acq_rel);
    c->host.store(host);c->quarter.store(quarter);
    c->bpm.store(bpm);c->num.store(num);c->den.store(den);
    c->gain.store(gain);c->latency.store(latency);
    c->epoch.store(epoch);c->enabled.store(enabled);
    c->serial.fetch_add(1,std::memory_order_release);return 1;
}
extern "C" int st_click_render(STClick*c,double host,double sr,float*out,size_t frames){
    if(!out)return 0;
    std::fill(out,out+frames,0.0f);
    if(!c||!std::isfinite(host)||host<0||!std::isfinite(sr)||sr<8000||sr>192000)return 0;
    // At most two attempts; an unfinished UI update never blocks the audio thread.
    for(int attempt=0;attempt<2;++attempt){
        const auto serial=c->serial.load(std::memory_order_acquire);
        if(serial&1)continue;
        Config p;
        p.enabled=c->enabled.load();p.host=c->host.load();
        p.quarter=c->quarter.load();p.bpm=c->bpm.load();
        p.num=c->num.load();p.den=c->den.load();
        p.gain=c->gain.load();p.latency=c->latency.load();p.epoch=c->epoch.load();
        if(c->serial.load(std::memory_order_acquire)==serial){c->last=p;break;}
    }
    const auto p=c->last;
    if(!p.enabled){c->beat=std::numeric_limits<int64_t>::min();c->age=1;return 0;}
    if(p.epoch!=c->renderedEpoch){c->renderedEpoch=p.epoch;c->beat=std::numeric_limits<int64_t>::min();c->age=1;}
    const double beatSeconds=60/p.bpm*4/p.den,step=1/sr;
    bool audible=false;
    for(size_t frame=0;frame<frames;++frame){
        const double q=p.quarter+(host+frame/sr+p.latency-p.host)*p.bpm/60;
        if(!std::isfinite(q)||q<0||q>1e9)continue;
        const double position=q*p.den/4;
        const auto beat=int64_t(std::floor(position+1e-8));
        if(beat!=c->beat){
            c->beat=beat;c->age=std::max(0.0,(position-beat)*beatSeconds);
            c->frequency=(beat%p.num)==0?1760:1100;
        }
        if(c->age<.018){
            const double x=std::sin(6.283185307179586*c->frequency*c->age)*std::exp(-250*c->age)*p.gain;
            out[frame]=float(x);audible=audible||x!=0;
        }
        c->age+=step;
    }
    return audible?1:0;
}
