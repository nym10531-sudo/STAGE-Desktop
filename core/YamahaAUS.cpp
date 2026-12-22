#include "StageCore.h"
#include <cstring>
namespace {
uint32_t u32(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
bool is(const uint8_t*p,const char*t){return std::memcmp(p,t,4)==0;}
bool vlq(const uint8_t*p,size_t n,size_t&o,uint32_t&v){v=0;for(int i=0;i<4;++i){if(o>=n)return false;uint8_t b=p[o++];v=(v<<7)|(b&127);if(!(b&128))return true;}return false;}
bool midi(const uint8_t*p,size_t n,STAusInfo&r){
 size_t o=0;uint8_t running=0;bool ended=false;uint32_t tick=0;
 while(o<n){uint32_t delta=0;if(!vlq(p,n,o,delta)||delta>0x0fffffff-tick)return false;tick+=delta;if(o>=n)return false;
  uint8_t status=p[o];if(status&128)++o;else{if(!running)return false;status=running;}
  if(status==0xff){running=0;if(o>=n)return false;uint8_t kind=p[o++];uint32_t len=0;if(!vlq(p,n,o,len)||len>n-o)return false;
   if(kind==0x51){if(len!=3)return false;uint32_t tempo=uint32_t(p[o])<<16|uint32_t(p[o+1])<<8|p[o+2];if(!tempo)return false;if(tick==0)r.bpm=60000000.0/tempo;}
   if(kind==0x58){if(len!=4||!p[o]||p[o+1]>5)return false;if(tick==0){r.numerator=p[o];r.denominator=1u<<p[o+1];}}
   if(kind==0x2f){if(len!=0||o!=n)return false;ended=true;}
   o+=len;
  }else if(status==0xf0||status==0xf7){running=0;uint32_t len=0;if(!vlq(p,n,o,len)||len>n-o)return false;o+=len;
  }else if(status>=0x80 && status<=0xef){running=status;size_t len=((status&0xf0)==0xc0||(status&0xf0)==0xd0)?1:2;if(len>n-o)return false;for(size_t i=0;i<len;++i)if(p[o+i]&128)return false;o+=len;
  }else return false;
 }
 return ended;
}
}
extern "C" int st_yamaha_aus_info(const uint8_t*p,size_t n,STAusInfo*out){
 if(!p||!out||n<22||n>512*1024*1024||!is(p,"MThd")||u32(p+4)!=6||p[8]||p[9]||p[10]||p[11]!=1||p[12]&128)return 0;
 STAusInfo r{};r.ticks_per_quarter=uint32_t(p[12])<<8|p[13];if(!r.ticks_per_quarter)return 0;
 bool track=false,casm=false,assembly=false,audio=false;
 for(size_t o=14;o<n;){if(n-o<8)return 0;size_t len=u32(p+o+4);if(len>n-o-8)return 0;const uint8_t*q=p+o+8;
  if(is(p+o,"MTrk")){if(track||!midi(q,len,r))return 0;track=true;}
  else if(is(p+o,"CASM")){if(casm||!len)return 0;casm=true;}
  else if(is(p+o,"AASM")){if(assembly)return 0;assembly=true;
   for(size_t a=0;a<len;){if(len-a<8||!is(q+a,"ASEG"))return 0;size_t size=u32(q+a+4);if(size>len-a-8||size<8||!is(q+a+8,"Adec"))return 0;
    size_t namesize=u32(q+a+12);if(!namesize||namesize>size-8||++r.sections>15)return 0;a+=8+size;}
  }else if(is(p+o,"AFil")){if(audio||!len)return 0;audio=true;r.audio_bytes=static_cast<uint32_t>(len);}
  o+=8+len;
 }
 if(!track||!casm||!assembly||!audio||!r.sections||r.bpm<20||r.bpm>600||!r.numerator||!r.denominator)return 0;
 *out=r;return 1;
}

#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <utility>
// Audio Phraser PCM16 subset. Section names come from Adec/Atab links,
// never from ANdc file-name guesses (e.g. "Break" may be Fill In BA).
namespace {
struct AusChunk {std::string tag;size_t first,last;};
bool ausChunks(const uint8_t*p,size_t first,size_t last,std::vector<AusChunk>&out){
 for(size_t o=first;o<last;){
  if(last-o<8 || out.size()>=256)return false;
  size_t size=u32(p+o+4);if(size>last-o-8)return false;
  out.push_back({std::string(reinterpret_cast<const char*>(p+o),4),o+8,o+8+size});o+=8+size;
 }
 return true;
}
const AusChunk*uniqueChunk(const std::vector<AusChunk>&chunks,const char*tag){
 const AusChunk*result=nullptr;
 for(const auto&c:chunks)if(c.tag==tag){if(result)return nullptr;result=&c;}
 return result;
}
std::string textName(const uint8_t*p,size_t first,size_t last){
 size_t end=first;while(end<last && p[end]){if(p[end]<32||p[end]>126)return {}; ++end;}
 return std::string(reinterpret_cast<const char*>(p+first),end-first);
}
bool ausSections(const uint8_t*p,size_t n,std::vector<STAusSection>&out,std::vector<std::vector<STWarpPoint>>*maps=nullptr){
 STAusInfo header{};if(!st_yamaha_aus_info(p,n,&header))return false;
 std::vector<AusChunk>top,assembly,audio;
 if(!ausChunks(p,0,n,top))return false;
 auto aasm=uniqueChunk(top,"AASM"),afil=uniqueChunk(top,"AFil");
 if(!aasm||!afil||!ausChunks(p,aasm->first,aasm->last,assembly)||!ausChunks(p,afil->first,afil->last,audio))return false;
 struct Wave {std::string name;size_t first,last;uint32_t frames;double quarters;bool regular;std::vector<STWarpPoint>map;};
 std::vector<Wave>waves;
 for(const auto&segment:audio){
  if(segment.tag!="ADSg" || waves.size()>=15)return false;
  std::vector<AusChunk>parts,wave,info;
  if(!ausChunks(p,segment.first,segment.last,parts))return false;
  auto name=uniqueChunk(parts,"ANdc"),awav=uniqueChunk(parts,"AWav");
  if(!name||!awav||name->last-name->first>50||awav->last-awav->first<4||!is(p+awav->first,"WAVE"))return false;
  std::string filename=textName(p,name->first,name->last);
  if(filename.empty()||std::any_of(waves.begin(),waves.end(),[&](const Wave&w){return w.name==filename;}))return false;
  if(!ausChunks(p,awav->first+4,awav->last,wave))return false;
  auto fmt=uniqueChunk(wave,"Afmt"),data=uniqueChunk(wave,"Adat"),ainf=uniqueChunk(wave,"AInf");
  if(!fmt||!data||!ainf||fmt->last-fmt->first!=16||data->last==data->first||(data->last-data->first)%4)return false;
  const uint8_t*f=p+fmt->first;
  if(f[0]!=0||f[1]!=1||f[2]!=0||f[3]!=2||u32(f+4)!=44100||u32(f+8)!=176400||f[12]!=0||f[13]!=4||f[14]!=0||f[15]!=16)return false;
  if(!ausChunks(p,ainf->first,ainf->last,info))return false;
  auto points=uniqueChunk(info,"BPnt");if(!points||points->last-points->first<16||(points->last-points->first)%8)return false;
  uint32_t frames=uint32_t((data->last-data->first)/4),previousFrame=0,previousBeat=0;
  bool regular=true;const size_t count=(points->last-points->first)/8;
  if(maps&&count>513)return false;
  std::vector<STWarpPoint>map;if(maps)map.reserve(count);
  uint32_t finalFrame=u32(p+points->last-8),finalBeat=u32(p+points->last-4);
  if(!finalBeat||finalFrame!=frames||u32(p+points->first)!=0||u32(p+points->first+4)!=0)return false;
  for(size_t i=0;i<count;++i){
   uint32_t frame=u32(p+points->first+i*8),beat=u32(p+points->first+i*8+4);
   if(frame>frames||beat>finalBeat||(i && (frame<=previousFrame||beat<=previousBeat)))return false;
   if(std::abs(double(frame)-double(frames)*beat/finalBeat)>88.2)regular=false; // 2 ms
   previousFrame=frame;previousBeat=beat;
   if(maps){map.push_back({double(frame)/44100,double(beat)/65536});}
  }
  waves.push_back({filename,data->first,data->last,frames,double(finalBeat)/65536.0,regular,std::move(map)});
 }
 for(const auto&segment:assembly){
  std::vector<AusChunk>parts;if(segment.tag!="ASEG"||!ausChunks(p,segment.first,segment.last,parts))return false;
  auto adec=uniqueChunk(parts,"Adec"),atab=uniqueChunk(parts,"Atab");if(!adec||!atab)return false;
  std::string title=textName(p,adec->first,adec->last);if(title.empty()||title.size()>63)return false;
  if(std::any_of(out.begin(),out.end(),[&](const STAusSection&s){return title==s.name;}))return false;
  const Wave*matched=nullptr;
  for(const auto&w:waves){
   std::string needle=w.name+std::string(1,'\0');
   auto first=p+atab->first,last=p+atab->last;
   if(std::search(first,last,needle.begin(),needle.end())!=last){if(matched)return false;matched=&w;}
  }
  if(!matched)return false;
  STAusSection s{};std::memcpy(s.name,title.data(),title.size());s.pcm_offset=matched->first;s.pcm_bytes=matched->last-matched->first;
  s.frames=matched->frames;s.rate=44100;s.quarter_beats=matched->quarters;s.regular_grid=matched->regular?1:0;out.push_back(s);
  if(maps){maps->push_back(matched->map);}
 }
 return out.size()==header.sections;
}
void le32(uint8_t*p,uint32_t v){for(int i=0;i<4;++i)p[i]=uint8_t(v>>(i*8));}
}
extern "C" size_t st_yamaha_aus_sections(const uint8_t*p,size_t n,STAusSection*out,size_t capacity){
 std::vector<STAusSection>sections;if(!ausSections(p,n,sections))return 0;
 if(out && capacity>=sections.size())std::copy(sections.begin(),sections.end(),out);
 return sections.size();
}
extern "C" size_t st_yamaha_aus_wav(const uint8_t*p,size_t n,size_t index,uint8_t*out,size_t capacity){
 std::vector<STAusSection>sections;if(!ausSections(p,n,sections)||index>=sections.size())return 0;
 const auto&s=sections[index];size_t size=44+size_t(s.pcm_bytes);
 if(!out || capacity<size)return size;
 std::memset(out,0,44);std::memcpy(out,"RIFF",4);le32(out+4,uint32_t(size-8));std::memcpy(out+8,"WAVEfmt ",8);
 le32(out+16,16);out[20]=1;out[22]=2;le32(out+24,44100);le32(out+28,176400);out[32]=4;out[34]=16;
 std::memcpy(out+36,"data",4);le32(out+40,uint32_t(s.pcm_bytes));std::memcpy(out+44,p+s.pcm_offset,size_t(s.pcm_bytes));return size;
}
extern "C" size_t st_yamaha_aus_warp(const uint8_t*p,size_t n,size_t index,STWarpPoint*out,size_t capacity){
 try{
  std::vector<STAusSection>sections;std::vector<std::vector<STWarpPoint>>maps;
  if(!ausSections(p,n,sections,&maps)||index>=maps.size())return 0;
  const auto&points=maps[index];if(out&&capacity>=points.size()){std::copy(points.begin(),points.end(),out);}
  return points.size();
 }catch(...){return 0;}
}
