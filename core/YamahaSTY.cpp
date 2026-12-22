#include "StageCore.h"
#include <cstring>
#include <string>
#include <vector>
#include <set>
#include <algorithm>
// Read-only inspection of Yamaha style files (SFF1/SFF2 incl. GE):
// SMF0 track with section markers, then CASM, OTSc, FNRc and for audio
// styles AASM/AFil. Nothing is written; unknown chunks are skipped.
namespace {
uint32_t be32(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
bool tag(const uint8_t*p,const char*t){return std::memcmp(p,t,4)==0;}
bool readVlq(const uint8_t*p,size_t n,size_t&o,uint32_t&v){v=0;for(int i=0;i<4;++i){if(o>=n)return false;uint8_t b=p[o++];v=(v<<7)|(b&127);if(!(b&128))return true;}return false;}
void fnv(uint64_t&h,const uint8_t*p,size_t n){for(size_t i=0;i<n;++i){h^=p[i];h*=1099511628211ull;}}
void copyText(char*out,size_t cap,const std::string&s){size_t n=std::min(cap-1,s.size());std::memcpy(out,s.data(),n);out[n]=0;}
std::string clean(const uint8_t*p,size_t n){std::string s;for(size_t i=0;i<n&&p[i];++i)s.push_back(p[i]>=32&&p[i]<127?char(p[i]):'?');while(!s.empty()&&s.back()==' ')s.pop_back();return s;}
struct Section{std::string name;uint32_t start=0,end=0;uint32_t notes[8]={0,0,0,0,0,0,0,0};};
struct Active{uint32_t count=0;int section=-1;};
bool parseTrack(const uint8_t*p,size_t n,STStyInfo&info,std::vector<Section>&sections,STStyVoice*voices,uint64_t&hash){
 size_t o=0;uint8_t running=0;uint32_t tick=0;bool ended=false;
 std::vector<Active>active(16*128);
 while(o<n){
  size_t eventStart=o;uint32_t delta=0;
  if(!readVlq(p,n,o,delta)||delta>0x0fffffff-tick)return false;
  tick+=delta;
  if(o>=n)return false;
  uint8_t status=p[o];if(status&128)++o;else{if(!running)return false;status=running;}
  if(status==0xff){
   running=0;if(o>=n)return false;uint8_t kind=p[o++];uint32_t len=0;if(!readVlq(p,n,o,len)||len>n-o)return false;
   const uint8_t*d=p+o;
   if(kind<1||kind>3)fnv(hash,p+eventStart,(o-eventStart)+len);
   if(kind==0x03&&!info.name[0])copyText(info.name,sizeof info.name,clean(d,len));
   if(kind==0x51&&len==3&&info.bpm==0){uint32_t t=uint32_t(d[0])<<16|uint32_t(d[1])<<8|d[2];if(t)info.bpm=60000000.0/t;}
   if(kind==0x58&&len==4&&info.numerator==0&&d[0]&&d[1]<=5){info.numerator=d[0];info.denominator=1u<<d[1];}
   if(kind==0x06){
    std::string m=clean(d,len);
    if(m=="SFF1")info.format=1;
    else if(m=="SFF2")info.format=2;
    else if(!m.empty()){
     if(!sections.empty())sections.back().end=tick;
     Section s;s.name=m;s.start=tick;s.end=tick;sections.push_back(s);
    }
   }
   if(kind==0x2f){ended=true;o+=len;break;}
   o+=len;continue;
  }
  if(status==0xf0||status==0xf7){running=0;uint32_t len=0;if(!readVlq(p,n,o,len)||len>n-o)return false;fnv(hash,p+eventStart,(o-eventStart)+len);o+=len;continue;}
  if(status<0x80||status>0xef)return false;
  running=status;size_t len=((status&0xf0)==0xc0||(status&0xf0)==0xd0)?1:2;if(len>n-o)return false;
  for(size_t i=0;i<len;++i)if(p[o+i]&128)return false;
  fnv(hash,&status,1);fnv(hash,p+o,len);
  uint8_t ch=status&15,type=status&0xf0,a=p[o],b=len>1?p[o+1]:0;o+=len;
  int current=sections.empty()?-1:int(sections.size())-1;
  bool init=current<0||sections[size_t(current)].name=="SInt";
  if(type==0x90&&b>0){
   if(ch>=8){if(current>=0)sections[size_t(current)].notes[ch-8]++;}else info.wrong_channel_notes++;
   Active&x=active[ch*128+a];x.count++;x.section=current;
  }else if(type==0x80||(type==0x90&&b==0)){
   Active&x=active[ch*128+a];
   if(x.count){x.count--;
    // Off after the next section has already started: the note rings into it.
    if(x.section>=0&&size_t(x.section)+1<sections.size()&&tick>sections[size_t(x.section)+1].start)info.crossing_notes++;
   }
  }else if(init&&ch>=8&&voices){
   STStyVoice&v=voices[ch-8];
   if(type==0xb0&&a==0){v.msb=b;v.used=1;}
   if(type==0xb0&&a==32){v.lsb=b;v.used=1;}
   if(type==0xc0){v.program=a;v.used=1;}
  }
 }
 if(!ended)return false;
 if(!sections.empty())sections.back().end=tick;
 for(const auto&x:active)info.hanging_notes+=x.count;
 return true;
}
void casmNames(const uint8_t*p,size_t n,std::set<std::string>&names,bool&ctb2,int depth=0){
 if(depth>8)return; // crafted files must not nest without end (stack)
 for(size_t o=0;o+8<=n;){
  size_t len=be32(p+o+4);if(len>n-o-8)return;const uint8_t*q=p+o+8;
  if(tag(p+o,"CSEG"))casmNames(q,len,names,ctb2,depth+1);
  else if(tag(p+o,"Ctb2"))ctb2=true;
  else if(tag(p+o,"Sdec")){
   std::string all(reinterpret_cast<const char*>(q),len),cur;
   for(char c:all){if(c==','||c==0){if(!cur.empty())names.insert(cur);cur.clear();}else cur.push_back(c);}
   if(!cur.empty())names.insert(cur);
  }
  o+=8+len;
 }
}
std::string findName(const uint8_t*p,size_t n){
 for(size_t o=0;o+8<=n;++o)if(tag(p+o,"ANdc")){size_t len=be32(p+o+4);if(len<=n-o-8&&len>0&&len<=64)return clean(p+o+8,len);}
 return {};
}
bool contains(const uint8_t*p,size_t n,const char*t){for(size_t o=0;o+4<=n;++o)if(tag(p+o,t))return true;return false;}
}
extern "C" int st_yamaha_sty_info(const uint8_t*p,size_t n,STStyInfo*out,STStySection*outSections,size_t capacity,STStyVoice*voices8){
 if(!p||!out||n<22||n>512u*1024u*1024u||!tag(p,"MThd")||be32(p+4)<6)return -1;
 uint16_t format=uint16_t(p[8]<<8|p[9]);if(format>1)return -1;
 STStyInfo info{};info.ticks_per_quarter=uint32_t(p[12])<<8|p[13];
 if(!info.ticks_per_quarter||(p[12]&128))return -1;
 STStyVoice voices[8]{};
 std::vector<Section>sections;uint64_t hash=1469598103934665603ull;
 bool track=false;std::set<std::string>casm;bool ctb2=false;
 for(size_t o=8+be32(p+4);o<n;){
  if(n-o<8)break;
  size_t len=be32(p+o+4);
  if(len>n-o-8){if(track)break;return -1;}
  const uint8_t*q=p+o+8;
  if(tag(p+o,"MTrk")&&!track){if(!parseTrack(q,len,info,sections,voices,hash))return -1;track=true;}
  else if(tag(p+o,"CASM")){info.has_casm=1;fnv(hash,q,len);casmNames(q,len,casm,ctb2);}
  // OTSc, FNRc, AASM and AFil count too: two audio styles with the same markers
  // but different audio must not be reported as duplicates (Build 69).
  else if(tag(p+o,"OTSc")){info.has_ots=1;fnv(hash,p+o,8+len);for(size_t a=0;a+8<=len;){size_t l=be32(q+a+4);if(l>len-a-8)break;if(tag(q+a,"MTrk"))info.ots_count++;a+=8+l;}}
  else if(tag(p+o,"FNRc")){info.has_music_finder=1;fnv(hash,p+o,8+len);}
  else if(tag(p+o,"AASM")){info.has_audio_assembly=1;fnv(hash,p+o,8+len);}
  else if(tag(p+o,"AFil")){
   fnv(hash,p+o,8+len);
   if(contains(q,len,"AWav")||contains(q,len,"Adat"))info.has_audio_data=1;
   copyText(info.audio_name,sizeof info.audio_name,findName(q,len));
  }
  o+=8+len;
 }
 if(!track)return -1;
 if(!info.format)info.format=ctb2?2:1;
 if(info.numerator==0){info.numerator=4;info.denominator=4;}
 double bar=double(info.ticks_per_quarter)*4.0*info.numerator/info.denominator;
 info.sections=uint32_t(sections.size());info.fingerprint=hash;
 for(size_t i=0;i<sections.size()&&i<capacity&&outSections;++i){
  STStySection s{};copyText(s.name,sizeof s.name,sections[i].name);
  s.start_tick=sections[i].start;s.end_tick=sections[i].end;
  s.bars=bar>0?double(sections[i].end-sections[i].start)/bar:0;
  std::memcpy(s.notes,sections[i].notes,sizeof s.notes);
  s.in_casm=casm.count(sections[i].name)?1:0;
  outSections[i]=s;
 }
 if(voices8)std::memcpy(voices8,voices,sizeof voices);
 *out=info;
 return int(sections.size());
}
