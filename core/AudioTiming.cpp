#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
bool valid(const STWarpPoint*p,size_t n){
    if(!p||n<2||n>513||p[0].quarter!=0)return false;
    for(size_t i=0;i<n;++i){
        if(!std::isfinite(p[i].seconds)||!std::isfinite(p[i].quarter)||
           p[i].seconds<0||p[i].seconds>1800||p[i].quarter<0||p[i].quarter>16384)return false;
        if(i&&(p[i].seconds-p[i-1].seconds<.001||p[i].quarter-p[i-1].quarter<1.0/480))return false;
    }
    return true;
}
}
extern "C" size_t st_warp_plan(const STWarpPoint*p,size_t n,double sr,int64_t frames,
                               double bpm,STWarpSegment*out,size_t cap){
    try{
    if(!valid(p,n)||!std::isfinite(sr)||sr<8000||sr>192000||frames<2||
       !std::isfinite(bpm)||bpm<20||bpm>600||p[n-1].seconds>double(frames)/sr+1e-9||
       p[n-1].quarter*60/bpm>1800)return 0;
    std::vector<STWarpSegment> plan;plan.reserve(n-1);
    for(size_t i=1;i<n;++i){
        STWarpSegment s{};
        s.source_begin=std::llround(p[i-1].seconds*sr);s.source_end=std::llround(p[i].seconds*sr);
        s.output_begin=std::llround(p[i-1].quarter*60/bpm*sr);s.output_end=std::llround(p[i].quarter*60/bpm*sr);
        if(s.source_begin<0||s.source_end>frames||s.source_end<=s.source_begin||s.output_end<=s.output_begin)return 0;
        s.rate=double(s.source_end-s.source_begin)/double(s.output_end-s.output_begin);
        if(s.rate<1.0/32||s.rate>32)return 0;
        plan.push_back(s);
    }
    const int64_t fade=std::llround(sr*.005),trimFirst=plan.front().source_begin,trimLast=plan.back().source_end;
    for(size_t i=1;i<plan.size();++i){
        auto&left=plan[i-1];auto&right=plan[i];
        const auto f=std::min({fade,(left.output_end-left.output_begin)/4,(right.output_end-right.output_begin)/4,
            int64_t(std::floor(double(trimLast-left.source_end)/left.rate)),
            int64_t(std::floor(double(right.source_begin-trimFirst)/right.rate))});
        left.trailing=right.leading=uint32_t(f);
    }
    for(auto&s:plan){
        s.source_begin-=std::llround(s.leading*s.rate);
        s.source_end+=std::llround(s.trailing*s.rate);
        if(s.source_begin<0||s.source_end>frames||s.source_end-s.source_begin>UINT32_MAX)return 0;
    }
    if(out&&cap>=plan.size())std::memcpy(out,plan.data(),plan.size()*sizeof(STWarpSegment));
    return plan.size();
    }catch(...){return 0;}
}
extern "C" double st_warp_quarter(const STWarpPoint*p,size_t n,double seconds){
    if(!valid(p,n)||!std::isfinite(seconds)||seconds<p[0].seconds||seconds>p[n-1].seconds)return -1;
    for(size_t i=1;i<n;++i)if(seconds<=p[i].seconds){
        const auto&a=p[i-1];const auto&b=p[i];
        return a.quarter+(seconds-a.seconds)/(b.seconds-a.seconds)*(b.quarter-a.quarter);
    }
    return -1;
}
extern "C" double st_sync_node_start(double beat,double latency,double manual){
    if(!std::isfinite(beat)||beat<=0||!std::isfinite(latency)||latency<0||latency>2||
       !std::isfinite(manual)||manual< -250||manual>250)return -1;
    const auto host=beat-latency+manual/1000;
    return host>0?host:-1;
}
extern "C" int st_sync_launch(double target,double position,double host,double bpm,
                                double now,double latency,double manual,STLaunchPlan *plan){
    if(!plan)return -1;
    *plan=STLaunchPlan{};
    if(!std::isfinite(target)||target<0||!std::isfinite(position)||position<0||
       !std::isfinite(host)||host<=0||!std::isfinite(now)||now<host||now-host>=.15||
       !std::isfinite(bpm)||bpm<20||bpm>600)return -1;
    const double beat=host+(target-position)*60/bpm;
    const double remaining=st_sync_node_start(beat,latency,manual)-now;
    // AudioService needs >8 ms. Never submit a missed boundary as "now".
    if(remaining<=.012)return -1;
    plan->beat_host=beat;
    // 100 ms leaves room for a busy screen without losing tempo changes.
    if(remaining<=.100)return 1;
    // Re-evaluate the MIDI position just before reserving the audio node.
    // Slow down polling for distant targets, e.g. the end of a long loop.
    plan->recheck_seconds=std::min(remaining>.45 ? .080:.020,remaining-.093);
    return 0;
}
