#include "StageCore.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {
struct Part{std::string tag;size_t first,last;};
uint32_t be(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
void little(uint8_t*p,uint32_t v,int n){for(int i=0;i<n;++i)p[i]=uint8_t(v>>(8*i));}
bool parts(const uint8_t*p,size_t n,std::vector<Part>&out){
 if(!p||n<8||n>150000000)return false;
 size_t a=0;
 while(a<n){if(n-a<8||out.size()>=256)return false;size_t z=be(p+a+4);if(z>n-a-8)return false;
  std::string tag(reinterpret_cast<const char*>(p+a),4);
  if(std::any_of(out.begin(),out.end(),[&](const Part&v){return v.tag==tag;}))return false;
  out.push_back({tag,a+8,a+8+z});a+=8+z;
 }return a==n;
}
const Part*find(const std::vector<Part>&v,const char*tag){for(const auto&p:v)if(p.tag==tag)return &p;return nullptr;}
bool sampleName(const std::string&s){
 if(s=="SKIPPEDSAMPL")return true;
 const auto dot=s.find('.');if(dot==std::string::npos||dot==0||dot>8||s.size()>12)return false;
 std::string ext=s.substr(dot);std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(c>='a'&&c<='z'?c-32:c);});
 if(ext!=".KSF")return false;
 return std::all_of(s.begin(),s.begin()+dot,[](unsigned char c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-';});
}
bool sample(const uint8_t*p,size_t n,STKsfInfo&info,size_t&pcm){
 std::vector<Part>v;if(!parts(p,n,v))return false;
 const auto h=find(v,"SMP1"),d=find(v,"SMD1"),name=find(v,"NAME");
 if(!h||!d||h->last-h->first!=32||d->last-d->first<12||find(v,"SMF1"))return false;
 const uint8_t*q=p+d->first;info={};info.rate=be(q);info.frames=be(q+8);info.bits=q[7];
 // Only proved forward, uncompressed PCM without a second start is imported.
 if((q[4]!=0x20&&q[4]!=0xa0)||q[5]!=0||q[6]!=1||(q[7]!=8&&q[7]!=16)||info.rate<8000||info.rate>192000||info.frames<2||info.frames>64000000)return false;
 const size_t bytes=size_t(info.frames)*(q[7]/8);if(d->last-d->first!=12+bytes)return false;
 const uint8_t*r=p+h->first;info.first=be(r+16)&0xffffffU;info.loop_start=be(r+24);info.loop_end=be(r+28);
 info.looped=(q[4]&0x80)?0:1;
 if(info.first>=info.frames||info.loop_end>=info.frames||info.loop_end<info.first||
    (info.looped&&(info.loop_start<info.first||info.loop_start>=info.loop_end)))return false;
 size_t length=16;const uint8_t*label=r;
 if(name){if(name->last-name->first!=24)return false;label=p+name->first;length=24;}
 for(size_t i=0;i<length;++i){if(label[i]&&label[i]<32)return false;info.name[i]=char(label[i]);}
 pcm=d->first+12;return true;
}
}
extern "C" size_t st_kmp_import(const uint8_t*p,size_t n,STKmpImportRegion*out,size_t cap){
 try{
  std::vector<Part>v;if(!parts(p,n,v))return 0;
  const auto h=find(v,"MSP1"),r=find(v,"RLP1");if(!h||!r||h->last-h->first!=18)return 0;
  size_t count=p[h->first+16];
  if(!count||count>128||r->last-r->first!=18*count||(p[h->first+17]&~1))return 0;
  std::vector<STKmpImportRegion>result;int previous=-1;
  for(size_t i=0;i<count;++i){const auto*q=p+r->first+i*18;
   if(q[0]>127||q[1]>127||q[1]<=previous||int8_t(q[2])<-99||int8_t(q[2])>99||q[3]!=0||(q[4]!=0&&q[4]!=64)||q[5]!=0)return 0;
   size_t length=0;while(length<12&&q[6+length])++length;
   std::string filename(reinterpret_cast<const char*>(q+6),length);if(!sampleName(filename))return 0;
   STKmpImportRegion region{};region.low=uint8_t(previous+1);region.high=q[1];region.root=q[0];region.tune=int8_t(q[2]);
   std::memcpy(region.sample,filename.data(),filename.size());result.push_back(region);previous=q[1];
  }
  if(previous!=127)return 0;
  if(out&&cap>=result.size())std::copy(result.begin(),result.end(),out);
  return result.size();
 }catch(...){return 0;}
}
extern "C" int st_ksf_info(const uint8_t*p,size_t n,STKsfInfo*out){
 try{STKsfInfo info{};size_t pcm=0;if(!out||!sample(p,n,info,pcm))return 0;*out=info;return 1;}catch(...){return 0;}
}
extern "C" size_t st_ksf_wav(const uint8_t*p,size_t n,uint8_t*out,size_t cap){
 try{
  STKsfInfo info{};size_t pcm=0;if(!sample(p,n,info,pcm))return 0;
  const size_t size=44+size_t(info.frames)*2;if(!out||cap<size)return size;
  std::memset(out,0,44);std::memcpy(out,"RIFF",4);little(out+4,uint32_t(size-8),4);std::memcpy(out+8,"WAVEfmt ",8);
  little(out+16,16,4);little(out+20,1,2);little(out+22,1,2);little(out+24,info.rate,4);little(out+28,info.rate*2,4);little(out+32,2,2);little(out+34,16,2);
  std::memcpy(out+36,"data",4);little(out+40,info.frames*2,4);
  for(size_t i=0;i<info.frames;++i){
   if(info.bits==16){out[44+i*2]=p[pcm+i*2+1];out[45+i*2]=p[pcm+i*2];}
   else{out[44+i*2]=0;out[45+i*2]=p[pcm+i];}
  }return size;
 }catch(...){return 0;}
}
