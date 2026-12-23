#pragma once
#include "StageCore.h"
#include <array>
#include <vector>
#include <cmath>
#include <string>
#include <algorithm>
#include <stdexcept>
#include <span>
#include <cstring>

namespace live {
using Bytes=std::span<const uint8_t>;
inline uint32_t word(Bytes b,size_t at,int n=4){
    if(at>b.size() || size_t(n)>b.size()-at) return 0;
    uint32_t x=0;
    for(int i=0;i<n;++i)x|=uint32_t(b[at+i])<<(8*i);
    return x;
}
struct Track{
    wchar_t name[260]{};
    std::vector<float> audio;
    unsigned hz=48000;
    double gain=1,bpm=100;
    bool loop=true;
    double pitch=0;
    size_t frames() const{return audio.size()/2;}
};
inline Track wav(Bytes b){
    if(b.size()<44||word(b,0)!=0x46464952||word(b,8)!=0x45564157)return {};
    Bytes fmt,data;
    for(size_t p=12;p+8<=b.size();){
        auto id=word(b,p),n=word(b,p+4);p+=8;
        if(n>b.size()-p)return {};
        if(id==0x20746d66)fmt=b.subspan(p,n);
        if(id==0x61746164)data=b.subspan(p,n);
        p+=n+(n&1);
    }
    Track t;
    unsigned code=word(fmt,0,2),ch=word(fmt,2,2),bits=word(fmt,14,2);
    t.hz=word(fmt,4);
    if(code==65534&&fmt.size()>=40)code=word(fmt,24,2);
    if(fmt.size()<16||!((code==1&&(bits==16||bits==24||bits==32))||(code==3&&bits==32))||
       (ch!=1&&ch!=2)||t.hz<8000||t.hz>192000||data.empty()||data.size()%(ch*bits/8))
        return {};
    t.audio.reserve(data.size()/(ch*bits/8)*2);
    for(size_t p=0;p<data.size();p+=bits/8){
        uint32_t v=word(data,p,bits/8);float f;
        if(code==3)std::memcpy(&f,&v,4);
        else f=float(int32_t(v<<(32-bits))/2147483648.);
        if(!std::isfinite(f))f=0;
        t.audio.push_back(f);if(ch==1)t.audio.push_back(f);
    }
    return t;
}
struct Mixer {
    std::array<Track,4> tracks;
    int current=-1,next=-1,mode=1,num=4,den=4;
    double adjust=1;
    int tail=-1,fade=0;
    double tailPos=0;
    void detach(int i){
        if(current==i)stop();
        if(next==i)next=-1;
        if(tail==i){fade=0;tail=-1;}
    }
    void transition(){
        tail=current;tailPos=pos;
        fade=tail>=0&&tracks[tail].frames()>=480?240:0;
    }
    void follow(double q){
        double correction=st_sync_rate(1,q*60/bpm,quarter*60/bpm);
        if(correction>0)adjust=correction;
        else if(current>=0&&tracks[current].loop){
            auto&t=tracks[current];transition();quarter=q;adjust=1;stretching=false;
            pos=std::fmod(q*60/t.bpm*t.hz,double(t.frames()));
            if(next>=0)due=(std::floor(q/bar())+1)*bar();
        }
    }
    double pos=0,quarter=0,due=0,bpm=100,master=1,limiter=1;
    double bar()const{return num*4./den;}
    void stop(){tail=-1;fade=0;current=next=-1;quarter=pos=0;adjust=1;stretching=false;}
    void play(int i){
        if(!tracks[i].frames())return;
        if(current<0||mode==0){
            if(current<0)quarter=0;
            transition();auto &t=tracks[i];current=i;next=-1;stretching=false;
            pos=t.loop?std::fmod(quarter*60/t.bpm*t.hz,double(t.frames())):0;
        }else if(next==i)next=-1;
        else{
            next=i;auto &t=tracks[current];
            due=mode==2?quarter+(t.frames()-pos)*t.bpm/(60*t.hz):
                (std::floor(quarter/bar()+1e-8)+1)*bar();
        }
    }
    // Overlap two grains. Transport follows MIDI while the read speed inside
    // each grain follows the pitch control. Match the join by waveform error.
    double grain=0,previous=0;
    int age=0;
    bool stretching=false;
    static double sample(const Track& t,double x,int k){
        double n=double(t.frames());
        if(x<0||x>=n){
            if(!t.loop)return 0;
            x=std::fmod(x,n);if(x<0)x+=n;if(x>=n)x=0;
        }
        size_t a=size_t(x),b=a+1<t.frames()?a+1:(t.loop?0:a);
        return (1-(x-a))*t.audio[2*a+k]+(x-a)*t.audio[2*b+k];
    }
    void stretch(const Track& t,double speed,double* s){
        constexpr int hop=960;
        if(!stretching){
            stretching=true;previous=grain=pos;age=0;
        }else if(age==hop){
            age=0;previous=grain;grain=pos;
            double best=1e100;
            const double stride=t.hz/48000.;
            for(int j=-480;j<=480;j+=4){
                double at=pos+j*stride;
                if(!t.loop&&(at<0||at>=t.frames()))continue;
                double cost=.00000001*j*j;
                for(int q=0;q<192&&cost<best;q+=8){
                    for(int k=0;k<2;k++){
                        double err=sample(t,previous+speed*q,k)-sample(t,at+speed*q,k);
                        cost+=err*err;
                    }
                }
                if(cost<best){best=cost;grain=at;}
            }
        }
        double x=double(age)/hop;
        for(int k=0;k<2;k++)s[k]=sample(t,previous,k)*(1-x)+sample(t,grain,k)*x;
        previous+=speed;grain+=speed;++age;
    }
    void render(int16_t* out,int count,const float* click=nullptr){
        for(int j=0;j<count;++j,out+=2){
            out[0]=out[1]=0;
            if(next>=0&&quarter+1e-8>=due){transition();current=next;next=-1;pos=0;stretching=false;}
            if(current<0){if(next>=0)quarter+=adjust*bpm/2880000;continue;}
            auto &t=tracks[current];auto n=t.frames();
            if(!n){stop();continue;}
            if(pos>=n){
                if(t.loop)pos=std::fmod(pos,double(n));
                else if(next<0){stop();continue;}
                else {quarter+=adjust*bpm/2880000;continue;}
            }
            double s[2];
            if(t.pitch==0&&std::abs(bpm/t.bpm-1)<.00001){
                stretching=false;
                for(int k=0;k<2;k++)s[k]=sample(t,pos,k);
            }else{
                double step=t.hz/48000.*std::pow(2.,t.pitch/12.);
                stretch(t,step,s);
            }
            for(double &v:s)v*=t.gain;
            if(fade&&tail>=0){
                auto& prior=tracks[tail];double f=fade/240.;
                for(int k=0;k<2;k++)s[k]=s[k]*(1-f)+sample(prior,tailPos,k)*prior.gain*f;
                tailPos+=prior.hz/48000.*bpm/prior.bpm;--fade;
            }
            for(double &v:s)v=(v+(click?click[j]:0))*master;
            limiter=std::min(limiter+.0001,1/std::max({1.,std::abs(s[0]),std::abs(s[1])}));
            for(int k=0;k<2;k++)out[k]=int16_t(std::clamp(s[k]*limiter,-1.,1.)*32767);
            pos+=t.hz/48000.*adjust*bpm/t.bpm;
            quarter+=adjust*bpm/2880000;
        }
    }
};
}
