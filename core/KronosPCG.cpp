#include "StageCore.h"
#include <cstring>
#include <vector>
#include <algorithm>
// Container layout cross-checked against OpenKronos (MIT, see Docs/PCG_ATTRIBUTION.md).
// Unknown objects are preserved. HD-1 controls below require the documented version.
namespace {
struct Block {size_t offset,size; bool bank;};
bool tag(const uint8_t*p,const char*t){return std::memcmp(p,t,4)==0;}
uint32_t be(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
bool container(const uint8_t*p){for(auto t:{"PCG1","PRG1","CMB1","DKT1","WSQ1","SLS1","SLD1","STL1","DPI1","DPS1"})if(tag(p,t))return true;return false;}
bool bank(const uint8_t*p){for(auto t:{"MBK1","PBK1","CBK1","DBK1","WBK1"})if(tag(p,t))return true;return false;}
uint8_t checksum(const uint8_t*p,size_t n){uint8_t sum=0;for(size_t i=0;i<n;++i)sum=uint8_t(sum+p[i]);return sum;}
// Like the Sets editor: a chunk checksum is only written when header byte 8 says the file has them.
void seal(uint8_t*p,const Block&b){if(p[8])p[b.offset+11]=checksum(p+b.offset+12,b.size);}
// checked = header byte 8: 1 = chunk checksums present (OS 2.x and later). Passed
// down, never global: files are validated on several threads at once.
bool range(const uint8_t*p,size_t begin,size_t end,int depth,std::vector<Block>&banks,bool checked){
    if(depth>8)return false;
    for(size_t o=begin;o<end;){
        if(end-o<12)return false;
        size_t n=be(p+o+4);if(n>end-o-12)return false;
        if(container(p+o)){if(!range(p,o+12,o+12+n,depth+1,banks,checked))return false;}
        else{
            if(checked && !tag(p+o,"DIV1") && std::memcmp(p+o,"INI",3)!=0 && checksum(p+o+12,n)!=p[o+11])return false;
            if(bank(p+o)){
                if(n<12)return false;
                uint32_t count=be(p+o+12),size=be(p+o+16);
                if(size<24 || size_t(count)>(n-12)/size || 12+size_t(count)*size!=n || banks.size()>=256)return false;
                banks.push_back({o,n,true});
            }
        }
        o+=12+n;
    }
    return true;
}
bool parse(const uint8_t*p,size_t n,std::vector<Block>&banks){
    // Kronos product marker 0x68. Other KORG families are intentionally rejected.
    return p && n>=28 && n<=128*1024*1024 && tag(p,"KORG") && p[4]==0x68 && tag(p+16,"PCG1") &&
        size_t(be(p+20))==n-28 && range(p,16,n,0,banks,p[8]!=0);
}
bool locate(const uint8_t*p,size_t n,size_t b,size_t entry,Block&out,size_t&start){
    std::vector<Block> banks;if(!parse(p,n,banks)||b>=banks.size())return false;
    out=banks[b];if(entry>=be(p+out.offset+12))return false;
    start=out.offset+24+entry*be(p+out.offset+16);return true;
}
}
extern "C" int st_pcg_validate(const uint8_t*p,size_t n){std::vector<Block>b;return parse(p,n,b)?1:0;}
extern "C" size_t st_pcg_banks(const uint8_t*p,size_t n,STPcgBank*out,size_t capacity){
    std::vector<Block>b;if(!parse(p,n,b))return 0;
    if(out && capacity>=b.size())for(size_t i=0;i<b.size();++i){auto o=b[i].offset;auto&r=out[i];
        std::memset(&r,0,sizeof(r));std::memcpy(r.tag,p+o,4);r.count=be(p+o+12);r.entry_size=be(p+o+16);r.bank_id=be(p+o+20);
    }
    return b.size();
}
extern "C" int st_pcg_name(const uint8_t*p,size_t n,size_t b,size_t entry,char*out,size_t capacity){
    Block leaf{};size_t start=0;if(!out||capacity<25||!locate(p,n,b,entry,leaf,start))return 0;
    std::memcpy(out,p+start,24);out[24]=0;return 1;
}
extern "C" int st_pcg_rename(uint8_t*p,size_t n,size_t b,size_t entry,const char*name){
    if(!name)return 0;
    size_t length=0;
    while(length<25 && name[length]){if(name[length]<32||name[length]>126)return 0;++length;}
    if(length==0||length>24)return 0;
    Block leaf{};size_t start=0;if(!locate(p,n,b,entry,leaf,start))return 0;
    std::memset(p+start,0,24);std::memcpy(p+start,name,length);
    seal(p,leaf);return 1;
}
extern "C" int st_pcg_copy_entry(uint8_t*p,size_t n,size_t b,size_t source,size_t target){
    Block leaf{};size_t start=0;if(!locate(p,n,b,source,leaf,start)||target>=be(p+leaf.offset+12))return 0;
    size_t size=be(p+leaf.offset+16),destination=leaf.offset+24+target*size;
    std::memmove(p+destination,p+start,size);seal(p,leaf);return 1;
}
// Copy one complete bank entry from another PCG. Both banks must have the
// same tag, object version and entry size; only the destination bank checksum
// changes. References to samples or other banks are copied unchanged.
extern "C" int st_pcg_merge_entry(uint8_t*p,size_t n,size_t b,size_t target,
                                  const uint8_t*source,size_t sn,size_t sb,size_t entry){
    if(!p||!source)return 0;
    Block to{},from{};size_t destination=0,start=0;
    if(!locate(p,n,b,target,to,destination)||!locate(source,sn,sb,entry,from,start))return 0;
    if(!tag(p+to.offset,reinterpret_cast<const char*>(source+from.offset)))return 0;
    if((be(p+to.offset+8)&0xffffff00u)!=(be(source+from.offset+8)&0xffffff00u))return 0;
    const size_t size=be(p+to.offset+16);
    if(size!=be(source+from.offset+16))return 0;
    std::memmove(p+destination,source+start,size);
    seal(p,to);return 1;
}
namespace {
struct HdControl {size_t offset;int minimum,maximum;};
// KORG Prog_HD-1.txt, object version 5, Jan 7 2015. Full-byte fields only.
const HdControl hdControls[]={{3012,-2,1},{3013,-12,12},{3047,0,99},{3048,0,99},
 {3141,0,127},{3152,0,99},{3154,0,99},{3156,0,99},{3157,0,99},{3158,0,99}};
bool hdLocate(const uint8_t*p,size_t n,size_t b,size_t e,size_t param,Block&leaf,size_t&start,HdControl&control){
 if(param>=20||!locate(p,n,b,e,leaf,start)||!tag(p+leaf.offset,"PBK1")||
    (be(p+leaf.offset+8)>>16)!=5||be(p+leaf.offset+16)!=4960)return false;
 control=hdControls[param%10];control.offset+=(param/10)*466;return true;
}
}
extern "C" int st_pcg_hd1_get(const uint8_t*p,size_t n,size_t b,size_t e,size_t param,int*out){
 Block leaf{};size_t start=0;HdControl c{};
 if(!out||!hdLocate(p,n,b,e,param,leaf,start,c))return 0;
 int v=p[start+c.offset];if(c.minimum<0 && v>=128)v-=256;
 if(v<c.minimum||v>c.maximum)return 0;
 *out=v;return 1;
}
extern "C" int st_pcg_hd1_values(const uint8_t*p,size_t n,size_t b,size_t e,int*out,size_t capacity){
 Block leaf{};size_t start=0;HdControl c{};int values[20];
 if(!out||capacity<20||!hdLocate(p,n,b,e,0,leaf,start,c))return 0;
 for(size_t i=0;i<20;++i){c=hdControls[i%10];c.offset+=(i/10)*466;
  int v=p[start+c.offset];if(c.minimum<0&&v>=128)v-=256;
  if(v<c.minimum||v>c.maximum)return 0;
  values[i]=v;
 }
 std::copy(values,values+20,out);return 1;
}
extern "C" int st_pcg_hd1_set(uint8_t*p,size_t n,size_t b,size_t e,size_t param,int value){
 Block leaf{};size_t start=0;HdControl c{};
 if(!hdLocate(p,n,b,e,param,leaf,start,c)||value<c.minimum||value>c.maximum)return 0;
 p[start+c.offset]=uint8_t(value);seal(p,leaf);return 1;
}
extern "C" int st_pcg_hd1_ram(uint8_t*p,size_t n,size_t b,size_t e,uint32_t first,int stereo,uint8_t low,uint8_t high){
 Block leaf{};size_t start=0;HdControl c{};
 if(!hdLocate(p,n,b,e,0,leaf,start,c)||first>16382||stereo<0||stereo>1||(stereo&&first==16382)||low<1||high>127||high<low)return 0;
 uint8_t*q=p+start;
 // Single/Double normal multisample program, Poly, no inherited Hold/chord.
 q[2558]=uint8_t(stereo?1:0);
 const uint8_t ram[16]={'K','O','R','G',0,0,0,0,0,0,0,0,'M','S',0,2};
 for(size_t osc=0;osc<2;++osc){size_t shift=466*osc;
  for(size_t zone=0;zone<8;++zone){size_t o=2774+shift+22*zone;q[o]&=0xfc;}
  if(osc==0||stereo){size_t o=2774+shift;q[o]=uint8_t((q[o]&0xfc)|1);std::memcpy(q+o+1,ram,16);
   // Multi-byte object parameters store their least significant part first.
   uint32_t number=first+uint32_t(osc);q[o+18]=uint8_t(number);q[o+19]=uint8_t(number>>8);q[o+20]=127;q[o+21]=0;
  }
  for(size_t i=0;i<7;++i){q[2950+shift+i*3]=1;q[2951+shift+i*3]=0;q[2952+shift+i*3]&=0xfc;}
  q[2971+shift]=uint8_t(q[2971+shift]&0x80);q[2972+shift]=low;q[2973+shift]=high;
  q[3012+shift]=0;q[3013+shift]=0;q[3014+shift]=0;q[3015+shift]=0;
  q[3141+shift]=uint8_t((osc==0||stereo)?127:0);
  q[3193+shift]=uint8_t(stereo?(osc==0?1:127):64);q[3194+shift]=0;q[3195+shift]=0;
 }
 seal(p,leaf);return 1;
}
static int assignLayers(uint8_t*p,size_t n,size_t b,size_t e,uint32_t first,int stereo,const uint8_t*lows,const uint8_t*highs,size_t count,const uint8_t*uuid){
 if(!lows||!highs||count<1||count>8||stereo<0||stereo>1)return 0;
 const size_t channels=size_t(stereo+1);
 if(first>16382||count*channels-1>16382-first)return 0;
 for(size_t i=0;i<count;++i){
  if(lows[i]<1||highs[i]>127||highs[i]<lows[i]||(i&&int(highs[i])+1!=lows[i-1]))return 0;
 }
 Block leaf{};size_t start=0;HdControl c{};
 if(!hdLocate(p,n,b,e,0,leaf,start,c))return 0;
 if(!st_pcg_hd1_ram(p,n,b,e,first,stereo,lows[count-1],highs[0]))return 0;
 uint8_t*q=p+start;
 for(size_t osc=0;osc<channels;++osc){size_t shift=466*osc;
  for(size_t i=0;i<count;++i){size_t at=2774+shift+22*i;uint32_t number=first+uint32_t(i*channels+osc);
   q[at]=uint8_t((q[at]&0xfc)|1);std::memcpy(q+at+1,uuid,16);q[at+18]=uint8_t(number);q[at+19]=uint8_t(number>>8);q[at+20]=127;q[at+21]=0;
  }
  for(size_t i=0;i<7;++i)q[2950+shift+i*3]=(i+1<count)?lows[i]:1;
 }
 seal(p,leaf);return 1;
}
extern "C" int st_pcg_hd1_ram_layers(uint8_t*p,size_t n,size_t b,size_t e,uint32_t first,int stereo,const uint8_t*lows,const uint8_t*highs,size_t count){
    const uint8_t ram[16]={'K','O','R','G',0,0,0,0,0,0,0,0,'M','S',0,2};
    return assignLayers(p,n,b,e,first,stereo,lows,highs,count,ram);
}
extern "C" int st_pcg_hd1_user_layers(uint8_t*p,size_t n,size_t b,size_t e,const uint8_t*uuid,int stereo,const uint8_t*lows,const uint8_t*highs,size_t count){
    if(!uuid || std::all_of(uuid,uuid+16,[](uint8_t v){return v==0;}) || !std::memcmp(uuid,"KORG",4))return 0;
    return assignLayers(p,n,b,e,0,stereo,lows,highs,count,uuid);
}
extern "C" size_t st_pcg_program(const uint8_t*p,size_t n,size_t b,size_t e,int*kind,uint8_t*out,size_t cap){
 Block leaf{};size_t start=0;
 if(!kind||!locate(p,n,b,e,leaf,start)||(be(p+leaf.offset+8)>>16)!=5||be(p+leaf.offset+16)!=4960)return 0;
 if(tag(p+leaf.offset,"PBK1"))*kind=0;
 else if(tag(p+leaf.offset,"MBK1"))*kind=1;
 else return 0;
 if(out&&cap>=4960)std::memcpy(out,p+start,4960);
 return 4960;
}
extern "C" int st_pcg_replace_program(uint8_t*p,size_t n,size_t b,size_t e,const uint8_t*object,size_t size){
 Block leaf{};size_t start=0;int kind=0;
 if(!object||size!=4960||st_pcg_program(p,n,b,e,&kind,nullptr,0)!=4960||!locate(p,n,b,e,leaf,start))return 0;
 if(kind==1&&(p[start+2857]!=object[2857]||p[start+3909]!=object[3909]))return 0;
 std::memmove(p+start,object,size);seal(p,leaf);return 1;
}
extern "C" size_t st_pcg_combi(const uint8_t*p,size_t n,size_t b,size_t e,uint8_t*out,size_t cap){
 Block leaf{};size_t start=0;
 if(!locate(p,n,b,e,leaf,start)||!tag(p+leaf.offset,"CBK1")||(be(p+leaf.offset+8)>>16)!=3||be(p+leaf.offset+16)!=7810)return 0;
 if(out&&cap>=7810)std::memcpy(out,p+start,7810);
 return 7810;
}
extern "C" int st_pcg_replace_combi(uint8_t*p,size_t n,size_t b,size_t e,const uint8_t*object,size_t size){
 Block leaf{};size_t start=0;
 if(!object||size!=7810||st_pcg_combi(p,n,b,e,nullptr,0)!=7810||!locate(p,n,b,e,leaf,start))return 0;
 std::memmove(p+start,object,size);seal(p,leaf);return 1;
}
