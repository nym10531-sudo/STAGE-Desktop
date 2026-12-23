#pragma once
#include "project.hpp"
namespace live {
using Blob=std::vector<uint8_t>;
inline void put(Blob& v,uint32_t x,int n=4){for(int i=0;i<n;i++)v.push_back(uint8_t(x>>(i*8)));}
inline Blob wave(std::span<const int16_t> pcm,int hz=48000){
    if(pcm.empty()||pcm.size()%2||pcm.size()>536870912)return {};
    Blob v;v.reserve(44+2*pcm.size());put(v,0x46464952);put(v,36+pcm.size()*2);put(v,0x45564157);
    put(v,0x20746d66);put(v,16);put(v,0x20001);put(v,hz);put(v,hz*4);put(v,0x100004);
    put(v,0x61746164);put(v,pcm.size()*2);
    auto p=(const uint8_t*)pcm.data();v.insert(v.end(),p,p+2*pcm.size());return v;
}
inline Blob renderWave(const Track& t,double speed,int hz=48000){
    double len=double(t.frames())/t.hz*t.bpm/speed;
    if(!t.frames()||len>1800||len*hz<1)return {};
    Mixer m;m.tracks[0]=t;m.bpm=speed;m.play(0);
    std::vector<int16_t> raw(2*size_t(len*48000+.5));
    m.render(raw.data(),int(raw.size()/2));
    if(hz==48000)return wave(raw);
    std::vector<int16_t> res(2*size_t(len*hz+.5));
    for(size_t j=0;j<res.size()/2;j++){
        double x=j*48000./hz;size_t a=std::min(size_t(x),raw.size()/2-1),b=std::min(a+1,raw.size()/2-1);
        for(int k=0;k<2;k++)res[2*j+k]=int16_t(raw[2*a+k]*(1-(x-a))+raw[2*b+k]*(x-a));
    }
    return wave(res,hz);
}
template<class F> Blob encode(F writer){
    size_t n=writer(nullptr,0);if(!n||n>536870912)return {};
    Blob b(n);if(writer(b.data(),n)!=n)return {};return b;
}
inline Blob ksf(const Track&t){
    if(t.frames()<2||t.frames()>64000000)return {};
    std::vector<int16_t> mono(t.frames());
    for(size_t j=0;j<t.frames();j++)mono[j]=int16_t(32767*std::clamp(.5*(t.audio[2*j]+t.audio[2*j+1]),-1.,1.));
    return encode([&](uint8_t*p,size_t n){return st_korg_ksf(mono.data(),mono.size(),t.hz,"STAGE",0,t.loop,0,uint32_t(mono.size()-1),p,n);});
}
inline Blob sf2(const Mixer&m,bool drums,int root){
    STSoundFontSample samples[4]{};STSoundFontZone zones[4]{};int used=0;std::vector<int16_t> pool;
    for(int i=0;i<4;i++){
        auto&t=m.tracks[i];if(!t.frames())continue;
        if(t.frames()<48||t.hz>50000||t.frames()+pool.size()+46>64000000)return {};
        int key=drums?root+i:root;
        auto& s=samples[used];auto& z=zones[used];s.rate=t.hz;s.type=1;s.root=key;
        std::memcpy(s.name,"STAGE 1",7);s.name[6]=char('1'+i);
        s.start=s.loop_start=uint32_t(pool.size());
        for(size_t j=0;j<t.frames();j++)pool.push_back(int16_t(32767*std::clamp(.5*(t.audio[2*j]+t.audio[2*j+1]),-1.,1.)));
        s.end=s.loop_end=uint32_t(pool.size());pool.resize(pool.size()+46,0);
        z.sample=used;z.root=key;z.low=drums?key:0;z.high=drums?key:127;
        z.velocity_low=1;z.velocity_high=127;z.level=std::min(1.,t.gain);
        z.release=.05;z.sustain=1;z.cutoff=16000;z.continuous_loop=!drums&&t.loop;
        ++used;
    }
    if(!used)return {};
    return encode([&](uint8_t*p,size_t n){return st_sf2_file(pool.data(),pool.size(),samples,used,zones,used,drums?"STAGE Drums":"STAGE Layer",p,n);});
}
inline Blob audioStyle(const Mixer&m,const int* ids,double speed=0){
    if(!speed)speed=m.bpm;
    auto w=st_aus_writer_create(speed,m.num,m.den);if(!w)return {};
    bool ok=true;int count=0;
    for(int i=0;i<4&&ok;i++){
        const auto&t=m.tracks[i];if(!t.frames()||ids[i]<0)continue;
        int bars=int(st_bar_count(double(t.frames())/t.hz,t.bpm,m.num,m.den)+.5);
        if(bars<1||bars>32){ok=false;break;}
        auto a=renderWave(t,speed,44100);
        ok=st_aus_writer_add(w,ids[i],bars,a.data(),a.size())!=0;count++;
    }
    Blob b;if(ok&&count)b=encode([&](uint8_t*p,size_t n){return st_aus_writer_file(w,p,n);});
    st_aus_writer_destroy(w);return b;
}
struct Pattern{
    uint16_t masks[4]={0x0101,0x1010,0x5555,0};
    uint8_t notes[4]={36,38,42,45};
    std::vector<STNote> sequence(double bar)const{
        std::vector<STNote> hits;
        for(int s=0;s<16;s++)for(int k=0;k<4;k++)if(masks[k]&(1<<s))
            hits.push_back({bar*s/16,bar/32,notes[k],uint8_t(s%4?85:112),9});
        return hits;
    }
    Blob file(const Mixer&m,int section,double speed=0)const{
        if(!speed)speed=m.bpm;
        auto a=sequence(m.bar());if(a.empty())return {};
        STStylePattern pat{unsigned(section),1,unsigned(a.size())};
        return encode([&](uint8_t*p,size_t n){return section<0?
            st_midi_file(a.data(),a.size(),speed,m.num,m.den,p,n):
            st_yamaha_rhythm_style(&pat,1,a.data(),a.size(),speed,m.num,m.den,127,0,0,p,n);});
    }
};
inline std::vector<size_t> slices(const Track&t){
    std::vector<size_t> points{0};int hop=std::max(1,int(t.hz/200));
    std::vector<float> e;
    for(size_t i=0;i+hop<=t.frames()&&e.size()<400000;i+=hop){
        double sum=0;
        for(int j=0;j<2*hop;j++){double x=t.audio[2*i+j];sum+=x*x;}
        e.push_back(float(std::sqrt(sum/(2*hop))));
    }
    double times[128]{};
    auto n=st_slices(e.data(),e.size(),double(hop)/t.hz,.6,times,128);
    for(size_t j=0;j<n&&j<128;j++){
        size_t f=size_t(std::max(0.,times[j])*t.hz);
        if(f>points.back()+t.hz/30&&f+t.hz/30<t.frames())points.push_back(f);
    }
    points.push_back(t.frames());return points;
}
inline bool cut(Track&t,size_t a,size_t b){
    if(b>t.frames()||b<=a+t.hz/100)return false;
    t.audio.resize(2*b);t.audio.erase(t.audio.begin(),t.audio.begin()+2*a);return true;
}
inline bool alignBars(Track&t,double bar){
    double bars=std::round(t.frames()*t.bpm/(t.hz*60.*bar));
    if(bars<1)return false;
    double rate=bars*bar*60*t.hz/t.frames();
    if(rate<20||rate>400)return false;
    t.bpm=rate;return true;
}
inline bool ext(const wchar_t* path,const wchar_t* suffix){
    size_t n=0,m=0;while(path[n])n++;while(suffix[m])m++;
    if(n<=m)return false;
    for(size_t j=0;j<m;j++){auto c=path[n-m+j];if(c>=L'A'&&c<=L'Z')c+=32;if(c!=suffix[j])return false;}
    return true;
}
}
