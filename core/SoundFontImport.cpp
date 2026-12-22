#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Part{size_t first,last;};
using Parts=std::map<std::string,Part>;using Values=std::map<int,int>;
uint16_t u16(const uint8_t*p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
uint32_t u32(const uint8_t*p){return uint32_t(u16(p))|uint32_t(u16(p+2))<<16;}
void need(bool valid,const char*message){if(!valid)throw std::runtime_error(message);}
Parts children(const uint8_t*p,size_t a,size_t z){
 Parts result;
 while(a<z){need(z-a>=8,"Truncated RIFF chunk");size_t n=u32(p+a+4);need(n<=z-a-8,"Invalid RIFF chunk size");
  std::string tag(reinterpret_cast<const char*>(p+a),4);need(result.emplace(tag,Part{a+8,a+8+n}).second,"Duplicate RIFF chunk");
  a+=8+n+(n&1);need(a<=z,"Missing RIFF alignment byte");
 }return result;
}
Part get(const Parts&v,const char*t){auto i=v.find(t);need(i!=v.end(),"Required SoundFont table missing");return i->second;}
struct Font{
 const uint8_t*p;Parts pdta;Part pcm;size_t ns,np,ni;
 Part table(const char*name,size_t stride,size_t minimum)const{auto v=get(pdta,name);need((v.last-v.first)%stride==0&&(v.last-v.first)/stride>=minimum,"Invalid SoundFont table stride");return v;}
 Font(const uint8_t*data,size_t n):p(data){
  need(p&&n>=12&&n<=512*1024*1024,"SoundFont missing or exceeds 512 MB");
  need(!std::memcmp(p,"RIFF",4)&&!std::memcmp(p+8,"sfbk",4)&&u32(p+4)==n-8,"Not a complete SF2 RIFF file");
  // LIST tags repeat at the outer level, unlike hydra table identifiers.
  Parts lists;size_t a=12;
  while(a<n){need(n-a>=12&&!std::memcmp(p+a,"LIST",4),"Invalid SoundFont LIST");size_t size=u32(p+a+4);need(size>=4&&size<=n-a-8,"Invalid LIST size");
   need(lists.emplace(std::string(reinterpret_cast<const char*>(p+a+8),4),Part{a+12,a+8+size}).second,"Duplicate SoundFont LIST");a+=8+size+(size&1);need(a<=n,"Invalid LIST alignment");}
  auto info=get(lists,"INFO");auto fields=children(p,info.first,info.last);auto version=get(fields,"ifil");
  need(version.last-version.first==4&&u16(p+version.first)==2&&u16(p+version.first+2)<=4,"Unsupported SoundFont version");
  auto sd=get(lists,"sdta");auto samples=children(p,sd.first,sd.last);pcm=get(samples,"smpl");
  need((pcm.last-pcm.first)%2==0,"Invalid PCM16 sample pool");need(!samples.count("sm24"),"24-bit SoundFont import not yet supported; convert to PCM16 explicitly");
  auto tables=get(lists,"pdta");pdta=children(p,tables.first,tables.last);
  auto ph=table("phdr",38,2),ih=table("inst",22,2),sh=table("shdr",46,2);
  np=(ph.last-ph.first)/38-1;ni=(ih.last-ih.first)/22-1;ns=(sh.last-sh.first)/46-1;
  need(np<=65535&&ni<=65535&&ns<=65535,"Too many SoundFont records");
  validateBags("phdr",38,24,"pbag","pgen","pmod");validateBags("inst",22,20,"ibag","igen","imod");
 }
 void validateBags(const char*headers,size_t stride,size_t offset,const char*bags,const char*gens,const char*mods){
  auto h=get(pdta,headers),b=table(bags,4,2),g=table(gens,4,1),m=table(mods,10,1);
  size_t nb=(b.last-b.first)/4,ng=(g.last-g.first)/4,nm=(m.last-m.first)/10,previous=0;
  for(size_t a=h.first;a<h.last;a+=stride){size_t v=u16(p+a+offset);need(v>=previous&&v<nb,"Invalid bag reference");previous=v;}
  need(previous==nb-1,"Invalid terminal bag reference");size_t pg=0,pm=0;
  for(size_t a=b.first;a<b.last;a+=4){size_t x=u16(p+a),y=u16(p+a+2);need(x>=pg&&x<ng&&y>=pm&&y<nm,"Invalid generator/modulator reference");pg=x;pm=y;}
  need(pg==ng-1,"Invalid terminal generator reference");
 }
 Values values(const char*bags,const char*gens,const char*mods,size_t index,bool preset){
  const auto b=get(pdta,bags),g=get(pdta,gens),m=get(pdta,mods);need(index+1<(b.last-b.first)/4,"Invalid bag index");
  size_t a=u16(p+b.first+index*4),z=u16(p+b.first+(index+1)*4);
  size_t ma=u16(p+b.first+index*4+2),mz=u16(p+b.first+(index+1)*4+2);
  for(size_t i=ma;i<mz;++i){const auto*q=p+m.first+i*10;need(std::all_of(q,q+10,[](uint8_t v){return v==0;}),"Custom SoundFont modulators require synthesis that STAGE cannot yet preserve");}
  Values v;
  for(size_t i=a;i<z;++i){const auto*q=p+g.first+i*4;const int op=u16(q),raw=u16(q+2);need(op<60&&v.emplace(op,int(int16_t(raw))).second,"Invalid or duplicate generator");
   bool supported=op==0||op==1||op==2||op==3||op==4||op==8||op==12||op==17||op==34||op==36||op==37||op==38||op==43||op==44||op==45||op==48||op==50||op==51||op==52||(preset?op==41:(op==53||op==54||op==58));
   if(op==56){need(raw==100,"Non-standard key tracking cannot be represented");supported=true;}
   if(!supported){bool neutral=(op==21||op==23||op==25||op==26||op==27||op==28||op==30||op==33||op==35)?int16_t(raw)==-12000:raw==0;
    need(neutral&&op!=46&&op!=47&&op!=41&&op!=53,"Unsupported non-neutral SoundFont generator");}
   if(op==43||op==44){need((raw&255)<=((raw>>8)&255)&&((raw>>8)&255)<=127,"Invalid key/velocity range");v[op]=raw;}
   if(op==41||op==53){need(i+1==z,"Instrument/sample selector must be the last generator");v[op]=raw;}
  }return v;
 }
};
Values merge(Values base,const Values&local){for(auto x:local)base[x.first]=x.second;return base;}
int value(const Values&v,int op,int fallback){auto i=v.find(op);return i==v.end()?fallback:i->second;}
double seconds(int tc){return tc==-32768?0:std::pow(2,double(tc)/1200);}
std::vector<STSoundFontImportZone>decode(Font&f,size_t preset){
 need(preset<f.np,"Preset index outside SoundFont");std::vector<STSoundFontImportZone>out;const auto*p=f.p;auto ph=f.table("phdr",38,2),ih=f.table("inst",22,2),sh=f.table("shdr",46,2);
 size_t begin=u16(p+ph.first+preset*38+24),end=u16(p+ph.first+(preset+1)*38+24);Values pg;
 for(size_t pb=begin;pb<end;++pb){auto local=f.values("pbag","pgen","pmod",pb,true);
  if(!local.count(41)){need(pb==begin,"Global preset zone must be first");pg=local;continue;}
  auto pv=merge(pg,local);int inst=value(pv,41,-1);need(inst>=0&&size_t(inst)<f.ni,"Invalid instrument selector");
  size_t ibegin=u16(p+ih.first+size_t(inst)*22+20),iend=u16(p+ih.first+(size_t(inst)+1)*22+20);Values ig;
  for(size_t ib=ibegin;ib<iend;++ib){auto il=f.values("ibag","igen","imod",ib,false);
   if(!il.count(53)){need(ib==ibegin,"Global instrument zone must be first");ig=il;continue;}
   auto iv=merge(ig,il);int sample=value(iv,53,-1);need(sample>=0&&size_t(sample)<f.ns,"Invalid sample selector");const auto*s=p+sh.first+size_t(sample)*46;
   auto sum=[&](int op,int fallback){return value(iv,op,fallback)+value(pv,op,0);};
   STSoundFontImportZone r{};std::memcpy(r.name,s,20);auto&z=r.zone;z.sample=uint16_t(sample);
   const int kr=value(iv,43,0x7f00),pk=value(pv,43,0x7f00),vr=value(iv,44,0x7f00),pr=value(pv,44,0x7f00);
   int low=std::max(kr&255,pk&255),high=std::min(kr>>8,pk>>8),vl=std::max({1,vr&255,pr&255}),vh=std::min(vr>>8,pr>>8);
   if(low>high||vl>vh)continue;
   z.low=uint8_t(low);z.high=uint8_t(high);z.velocity_low=uint8_t(vl);z.velocity_high=uint8_t(vh);
   const uint16_t type=u16(s+44);need(type==1||type==2||type==4,"ROM/linked SoundFont samples are not imported");
   if(type!=1){const size_t peer=u16(s+42);need(peer<f.ns&&peer!=size_t(sample),"Invalid stereo sample link");const auto*other=p+sh.first+peer*46;need(u16(other+42)==sample&&u16(other+44)==(type==2?4:2)&&u32(other+36)==u32(s+36),"Invalid reciprocal stereo sample link");}
   const int root=value(iv,58,s[40]<=127?s[40]:60);need(root>=0&&root<=127,"Invalid sample root");z.root=uint8_t(root);
   z.tune_cents=sum(51,0)*100+sum(52,0)+int8_t(s[41]);z.pan=int16_t(std::clamp(sum(17,0),-500,500));
   const int att=sum(48,0);need(att>=0&&att<=1440,"Sample amplification outside supported range");z.level=std::pow(10,-double(att)/200);
   z.attack=seconds(sum(34,-12000));z.decay=seconds(sum(36,-12000));z.release=seconds(sum(38,-12000));z.sustain=std::pow(10,-double(sum(37,0))/200);z.cutoff=8.176*std::pow(2,double(std::clamp(sum(8,13500),1500,13500))/1200);
   need(z.attack<=5&&z.decay<=5&&z.release<=10&&z.sustain<=1&&z.cutoff>=40&&z.cutoff<=20000&&std::abs(z.tune_cents)<=2400,"Envelope, filter or tuning exceeds the current instrument model");
   const int mode=value(iv,54,0);need(mode==0||mode==1,"Release-only SoundFont loops are not yet represented");z.continuous_loop=uint8_t(mode);
   const int64_t first=int64_t(u32(s+20))+sum(0,0)+int64_t(sum(4,0))*32768;
   const int64_t finish=int64_t(u32(s+24))+sum(1,0)+int64_t(sum(12,0))*32768;
   const int64_t loopFirst=int64_t(u32(s+28))+sum(2,0)+int64_t(sum(45,0))*32768;
   const int64_t loopEnd=int64_t(u32(s+32))+sum(3,0)+int64_t(sum(50,0))*32768;
   need(first>=0&&finish>first&&finish-first>=48&&uint64_t(finish)<=(f.pcm.last-f.pcm.first)/2,"Sample address outside PCM pool");
   r.first=uint32_t(first);r.end=uint32_t(finish);r.rate=u32(s+36);need(r.rate>=8000&&r.rate<=192000&&double(finish-first)/r.rate<=1800,"Sample rate or duration unsupported");
   if(mode){need(loopFirst>=first&&loopEnd<=finish&&loopEnd-loopFirst>=32,"Invalid SoundFont loop");r.loop_start=uint32_t(loopFirst);r.loop_end=uint32_t(loopEnd);}
   r.pcm_offset=uint32_t(f.pcm.first);need(out.size()<128,"More than 128 resolved zones; split the preset");out.push_back(r);
  }
 }
 for(auto&r:out){const auto*s=p+sh.first+size_t(r.zone.sample)*46;const auto type=u16(s+44);if(type==1)continue;
  const uint16_t peer=u16(s+42);
  auto right=std::find_if(out.begin(),out.end(),[&](const STSoundFontImportZone&v){return v.zone.sample==peer&&v.zone.low==r.zone.low&&v.zone.high==r.zone.high&&v.zone.velocity_low==r.zone.velocity_low&&v.zone.velocity_high==r.zone.velocity_high;});
  need(right!=out.end()&&right->rate==r.rate&&right->end-right->first==r.end-r.first,"Stereo sample zone has no matching channel");
  if(type==4){r.zone.root=right->zone.root;r.zone.tune_cents=right->zone.tune_cents;}
 }
 need(!out.empty(),"Preset has no playable sample zones");return out;
}
void error(char*out,size_t cap,const char*message){if(out&&cap){const size_t n=std::min(cap-1,std::strlen(message));std::memcpy(out,message,n);out[n]=0;}}
}
extern "C" size_t st_sf2_presets(const uint8_t*p,size_t n,STSoundFontPreset*out,size_t cap,char*e,size_t ec){
 try{error(e,ec,"");Font f(p,n);auto ph=f.table("phdr",38,2);std::vector<STSoundFontPreset>v;
  for(size_t i=0;i<f.np;++i){const auto*q=p+ph.first+i*38;STSoundFontPreset r{};std::memcpy(r.name,q,20);r.program=u16(q+20);r.bank=u16(q+22);v.push_back(r);}
  if(out&&cap>=v.size())std::copy(v.begin(),v.end(),out);
  return v.size();
 }catch(const std::exception&ex){error(e,ec,ex.what());return 0;}catch(...){error(e,ec,"SoundFont allocation failed");return 0;}
}
extern "C" size_t st_sf2_import(const uint8_t*p,size_t n,size_t preset,STSoundFontImportZone*out,size_t cap,char*e,size_t ec){
 try{error(e,ec,"");Font f(p,n);auto v=decode(f,preset);if(out&&cap>=v.size())std::copy(v.begin(),v.end(),out);return v.size();
 }catch(const std::exception&ex){error(e,ec,ex.what());return 0;}catch(...){error(e,ec,"SoundFont allocation failed");return 0;}
}
