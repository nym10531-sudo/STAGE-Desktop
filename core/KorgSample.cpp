#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {
using Bytes=std::vector<uint8_t>;
void be(Bytes& b,uint32_t n){for(int i=3;i>=0;--i)b.push_back(uint8_t(n>>(i*8)));}
void text(Bytes& b,const char* s,size_t count){
    const size_t n=s?std::min(count,std::strlen(s)):0;
    for(size_t i=0;i<n;++i){const auto c=static_cast<unsigned char>(s[i]);b.push_back(c>=32&&c<=126?c:'_');}
    b.insert(b.end(),count-n,0);
}
void chunk(Bytes& b,const char* id,const Bytes& payload){b.insert(b.end(),id,id+4);be(b,uint32_t(payload.size()));b.insert(b.end(),payload.begin(),payload.end());}
size_t deliver(const Bytes& b,uint8_t* out,size_t cap){if(out){if(cap<b.size())return 0;std::memcpy(out,b.data(),b.size());}return b.size();}
bool filename(const char* value,size_t count){
    std::string s(value,count);if(s=="SKIPPEDSAMPL")return true;
    const auto dot=s.find('.');
    if(dot==std::string::npos||dot==0||dot>8||s.substr(dot)!=".KSF"||s.size()>12)return false;
    return std::all_of(s.begin(),s.begin()+dot,[](char c){return(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';});
}
}
size_t st_korg_ksf(const int16_t* pcm,size_t frames,uint32_t rate,const char* name,
                   uint32_t number,int loop,uint32_t first,uint32_t last,uint8_t* out,size_t cap){
    // last is inclusive in the file, as on the keyboard's sample editor.
    if(!pcm||frames<2||frames>64000000||rate<8000||rate>192000||(loop!=0&&loop!=1)||
       (loop&&(last<=first||last>=frames)))return 0;
    try{
        Bytes result,parameters;result.reserve(frames*2+128);
        text(parameters,name,16);be(parameters,0);be(parameters,0);
        be(parameters,loop?first:0);be(parameters,loop?last:uint32_t(frames-1));
        chunk(result,"SMP1",parameters);
        Bytes data;data.reserve(frames*2+12);be(data,rate);
        data.push_back(loop?0x20:0xA0); // no 2nd start, forward, uncompressed, 0 dB
        data.push_back(0);data.push_back(1);data.push_back(16);be(data,uint32_t(frames));
        for(size_t i=0;i<frames;++i){const auto n=uint16_t(pcm[i]);data.push_back(uint8_t(n>>8));data.push_back(uint8_t(n));}
        chunk(result,"SMD1",data);
        Bytes index;be(index,number);chunk(result,"SNO1",index);
        Bytes longName;text(longName,name,24);chunk(result,"NAME",longName);
        return deliver(result,out,cap);
    }catch(...){return 0;}
}
size_t st_korg_kmp(const STKorgRegion* regions,size_t count,const char* name,
                   uint32_t number,uint8_t* out,size_t cap){
    if(!regions||!count||count>128)return 0;
    int previous=-1;
    for(size_t i=0;i<count;++i){const auto& r=regions[i];
        const auto n=size_t(std::find(r.sample,r.sample+12,'\0')-r.sample);
        if(r.root>127||r.top>127||r.top<=previous||r.tune< -99||r.tune>99||!filename(r.sample,n))return 0;
        previous=r.top;
    }
    if(previous!=127)return 0;
    try{
        Bytes result,header;text(header,name,16);header.push_back(uint8_t(count));header.push_back(1);chunk(result,"MSP1",header);
        Bytes relative;
        for(size_t i=0;i<count;++i){const auto& r=regions[i];
            relative.push_back(r.root);relative.push_back(r.top);relative.push_back(uint8_t(r.tune));
            relative.push_back(0);relative.push_back(64);relative.push_back(0);
            relative.insert(relative.end(),r.sample,r.sample+12);
        }
        chunk(result,"RLP1",relative);
        Bytes index;be(index,number);chunk(result,"MNO1",index);
        Bytes longName;text(longName,name,24);chunk(result,"NAME",longName);
        return deliver(result,out,cap);
    }catch(...){return 0;}
}
