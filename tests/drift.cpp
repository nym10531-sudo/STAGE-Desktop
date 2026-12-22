#include "StageCore.h"
#include <iostream>
#include <cmath>
#include <algorithm>
int main(){
 for(bool drop:{false,true})for(double error:{0., .0002,-.0002}){
    STClock *c=st_clock_create(); double pos=0, rate=1,peak=0; int pulses=0; long long last=-1;
    st_clock_byte(c,0xfa,10.);
    for(int k=0;k<=33600;k++){
        double t=k*.020,now=10.+2.4+t;
        while(10.+pulses/40.<=now+1e-10){
            if(!drop || pulses%2688!=1100)st_clock_byte(c,0xf8,10.+pulses/40.);
            ++pulses;
        }
        double at=std::max(now,10.+(pulses-1)/40.);
        if(last!=st_clock_ticks(c)){
            double q=st_clock_quarter_position(c,at)-4;
            if(q>=0)rate=st_sync_rate(st_clock_bpm(c)/100,q*.6,round(pos*44100)/44100);
            if(!(rate>0))break;
            last=st_clock_ticks(c);
        }
        peak=std::max(peak,std::abs(t-pos));
        if(k<33600)pos+=rate*.020*(1+error);
    }
    if(std::abs(pos-672)>.006)return 1;
    std::cout<<"100 BPM, 10 x 28 bars, 20 ms samples, missing/loop="<<drop<<" ppm="<<error*1e6<<" max_ms="<<peak*1000<<" end_ms="<<(pos-672)*1000<<" ticks="<<last<<" expected=26976"<<std::endl;
    st_clock_destroy(c);
 }
}
