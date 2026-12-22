#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using Bytes=std::vector<uint8_t>;
void u16(Bytes&b,uint16_t n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));}
void u32(Bytes&b,uint32_t n){u16(b,uint16_t(n));u16(b,uint16_t(n>>16));}
void text(Bytes&b,const char*s,size_t n){
    size_t i=0;
    for(;i<n && s && s[i];++i){auto c=static_cast<unsigned char>(s[i]);b.push_back(c>=32&&c<=126?c:'_');}
    b.insert(b.end(),n-i,0);
}
Bytes chunk(const char*id,const Bytes&data){
    Bytes b; text(b,id,4);u32(b,uint32_t(data.size()));b.insert(b.end(),data.begin(),data.end());
    if(data.size()%2)b.push_back(0);
    return b;
}
void add(Bytes&b,const char*id,const Bytes&data){auto c=chunk(id,data);b.insert(b.end(),c.begin(),c.end());}
void gen(Bytes&b,uint16_t op,int n){u16(b,op);u16(b,uint16_t(n));}
int tc(double seconds){return seconds==0 ? -32768:std::clamp(int(std::llround(1200*std::log2(seconds))),-12000,8000);}
int attenuation(double gain){return gain==0?1440:std::clamp(int(std::llround(-200*std::log10(gain))),0,1440);}
bool finite(double v,double lo,double hi){return std::isfinite(v)&&v>=lo&&v<=hi;}
}

size_t st_sf2_file(const int16_t*pcm,size_t frames,const STSoundFontSample*samples,size_t ns,
                   const STSoundFontZone*zones,size_t nz,const char*name,uint8_t*out,size_t cap){
    if(!pcm||!frames||frames>64000000||!samples||!ns||ns>256||!zones||!nz||nz>4095)return 0;
    for(size_t i=0;i<ns;++i){
        const auto&s=samples[i];
        if(s.start>=s.end||uint64_t(s.end)+46>frames||s.end-s.start<48||s.rate<400||s.rate>50000||s.root>127)return 0;
        for(size_t k=s.end;k<size_t(s.end)+46;++k)if(pcm[k]!=0)return 0;
        if(s.type==1){if(s.link!=0)return 0;}
        else if(s.type==2||s.type==4){
            if(s.link>=ns||s.link==i)return 0;
            const auto&other=samples[s.link];
            if(other.link!=i||other.type!=(s.type==2?4:2)||other.rate!=s.rate||other.root!=s.root||
               other.end-other.start!=s.end-s.start)return 0;
        }else return 0;
    }
    for(size_t i=0;i<nz;++i){
        const auto&z=zones[i];
        if(z.continuous_loop>1)return 0;
        if(z.continuous_loop){
            if(z.sample>=ns)return 0;
            const auto&s=samples[z.sample];
            if(s.loop_start<s.start||s.loop_end>s.end||s.loop_end<=s.loop_start||s.loop_end-s.loop_start<32)return 0;
        }
        if(z.sample>=ns||z.low>z.high||z.high>127||z.velocity_low<1||z.velocity_low>z.velocity_high||z.velocity_high>127||z.root>127||z.pan< -500||z.pan>500||
           !finite(z.tune_cents,-12000,12000)||!finite(z.level,0,1)||!finite(z.attack,0,5)||!finite(z.decay,0,5)||!finite(z.sustain,0,1)||!finite(z.release,0,10)||!finite(z.cutoff,40,20000))return 0;
    }
    Bytes info; text(info,"INFO",4);Bytes v;u16(v,2);u16(v,1);add(info,"ifil",v);
    add(info,"isng",Bytes{'E','M','U','8','0','0','0',0});
    Bytes label;text(label,name,19);label.push_back(0);add(info,"INAM",label);
    Bytes pdta;text(pdta,"pdta",4);
    Bytes phdr;text(phdr,name,20);u16(phdr,0);u16(phdr,0);u16(phdr,0);u32(phdr,0);u32(phdr,0);u32(phdr,0);
    text(phdr,"EOP",20);u16(phdr,0);u16(phdr,0);u16(phdr,1);u32(phdr,0);u32(phdr,0);u32(phdr,0);add(pdta,"phdr",phdr);
    Bytes pbag;u16(pbag,0);u16(pbag,0);u16(pbag,1);u16(pbag,0);add(pdta,"pbag",pbag);
    add(pdta,"pmod",Bytes(10,0));Bytes pgen;gen(pgen,41,0);gen(pgen,0,0);add(pdta,"pgen",pgen);
    Bytes inst;text(inst,name,20);u16(inst,0);text(inst,"EOI",20);u16(inst,uint16_t(nz));add(pdta,"inst",inst);
    Bytes ibag,igen;
    for(size_t i=0;i<nz;++i){
        const auto&z=zones[i];
        u16(ibag,uint16_t(igen.size()/4));u16(ibag,0);
        // Key/velocity ranges first, sampleID last, as required by the hydra format.
        gen(igen,43,int(z.low)|(int(z.high)<<8));gen(igen,44,int(z.velocity_low)|(int(z.velocity_high)<<8));
        gen(igen,8,std::clamp(int(std::llround(1200*std::log2(z.cutoff/8.176))),1500,13500));
        gen(igen,17,z.pan);gen(igen,34,tc(z.attack));gen(igen,36,tc(z.decay));
        gen(igen,37,attenuation(z.sustain));gen(igen,38,tc(z.release));gen(igen,48,attenuation(z.level));
        const int coarse=int(std::llround(z.tune_cents/100));
        gen(igen,51,coarse);gen(igen,52,int(std::llround(z.tune_cents-coarse*100)));
        gen(igen,54,z.continuous_loop?1:0);gen(igen,58,z.root);gen(igen,53,z.sample);
    }
    u16(ibag,uint16_t(igen.size()/4));u16(ibag,0);gen(igen,0,0);
    add(pdta,"ibag",ibag);add(pdta,"imod",Bytes(10,0));add(pdta,"igen",igen);
    Bytes shdr;
    for(size_t i=0;i<ns;++i){
        const auto&s=samples[i];text(shdr,s.name,20);u32(shdr,s.start);u32(shdr,s.end);
        u32(shdr,s.loop_end>s.loop_start?s.loop_start:s.start+8);u32(shdr,s.loop_end>s.loop_start?s.loop_end:s.end-8);u32(shdr,s.rate);
        shdr.push_back(s.root);shdr.push_back(0);u16(shdr,s.link);u16(shdr,s.type);
    }
    text(shdr,"EOS",20);shdr.insert(shdr.end(),26,0);add(pdta,"shdr",shdr);
    auto infoChunk=chunk("LIST",info),pdtaChunk=chunk("LIST",pdta);
    const size_t total=12+infoChunk.size()+20+frames*2+pdtaChunk.size();
    if(!out||cap<total)return total;
    // Write directly to the caller's buffer; do not make a second PCM-sized copy.
    Bytes prefix;text(prefix,"RIFF",4);u32(prefix,uint32_t(total-8));text(prefix,"sfbk",4);
    prefix.insert(prefix.end(),infoChunk.begin(),infoChunk.end());
    text(prefix,"LIST",4);u32(prefix,uint32_t(12+frames*2));text(prefix,"sdta",4);
    text(prefix,"smpl",4);u32(prefix,uint32_t(frames*2));
    std::memcpy(out,prefix.data(),prefix.size());size_t cursor=prefix.size();
    for(size_t i=0;i<frames;++i){auto n=uint16_t(pcm[i]);out[cursor++]=uint8_t(n);out[cursor++]=uint8_t(n>>8);}
    std::memcpy(out+cursor,pdtaChunk.data(),pdtaChunk.size());
    return total;
}
