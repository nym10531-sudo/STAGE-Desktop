#undef NDEBUG
#include <filesystem>
#include "StageCore.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){
 int checks=0;
 for(double bpm:{48.,75.,91.,100.,116.,120.,151.,180.,198.,240.}){
    for(int test=0;test<9;test++){
      auto c=st_clock_create(); double p=2.5/bpm;
      st_clock_byte(c,0xfa,8);
      auto pulse=[&](double at){st_clock_byte(c,0xf8,8+at*p);};
      for(int k=0;k<=96;k++)pulse(k);
      pulse(98);
      if(test==0){pulse(99);pulse(100);assert(st_clock_ticks(c)==100);}
      if(test==1){pulse(98);pulse(99);pulse(100);assert(st_clock_ticks(c)==100);}
      if(test==2){pulse(100);pulse(102);pulse(104);assert(st_clock_ticks(c)==100);assert(std::abs(st_clock_bpm(c)-bpm/2.)<.01);}
      if(test==3){pulse(99);st_clock_byte(c,0xfc,8+99.1*p);pulse(100);assert(st_clock_ticks(c)==98);}
      if(test==4){pulse(99);st_clock_byte(c,0xfa,8+99.1*p);pulse(100);assert(st_clock_ticks(c)==0);}
      if(test==5){pulse(99);pulse(99.001);pulse(100);assert(st_clock_ticks(c)==100);}
      if(test==6){pulse(99);pulse(100.4);assert(st_clock_ticks(c)==99);}
      if(test==7){pulse(99);st_clock_byte(c,0xf2,8+99.1*p);st_clock_byte(c,4,8+99.2*p);st_clock_byte(c,0,8+99.2*p);pulse(100);assert(st_clock_ticks(c)==24);}
      if(test==8){pulse(99);pulse(100);pulse(101);assert(std::abs(st_clock_bpm(c)-bpm)<.01);}
      st_clock_destroy(c);checks++;
    }
 }
 std::cout<<checks<<" tests passed\n";
}
