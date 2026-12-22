#include "StageCore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>
#include <limits>
// KORG SongControl/SongEvent tables, cross-checked against KRONOS factory SNG.
// Disk chunks use BE, SDK1 directory records and SongControl offsets use LE.
// Synth/effect settings are retained from an explicit user-imported template.
namespace {
using Bytes=std::vector<uint8_t>;
uint32_t be(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
uint32_t le(const uint8_t*p){return uint32_t(p[3])<<24|uint32_t(p[2])<<16|uint32_t(p[1])<<8|p[0];}
void put(Bytes&b,size_t o,uint32_t v,bool little=false){for(int i=0;i<4;++i)b[o+i]=uint8_t(v>>(little?i*8:(3-i)*8));}
void word(Bytes&b,uint32_t v){auto o=b.size();b.resize(o+4);put(b,o,v);}
void append(Bytes&b,const Bytes&v){b.insert(b.end(),v.begin(),v.end());}
Bytes chunk(const char*t,const Bytes&v,uint32_t version){Bytes b(t,t+4);word(b,uint32_t(v.size()));word(b,version);append(b,v);return b;}
struct Chunk{std::string tag;size_t offset,first,last;uint32_t version;};
bool chunks(const uint8_t*p,size_t a,size_t z,std::vector<Chunk>&out){
 while(a<z){if(z-a<12||out.size()>=256)return false;size_t n=be(p+a+4);if(n>z-a-12)return false;
  out.push_back({std::string(reinterpret_cast<const char*>(p+a),4),a,a+12,a+12+n,be(p+a+8)});a+=12+n;
 }return true;
}
const Chunk*one(const std::vector<Chunk>&v,const char*t){const Chunk*r=nullptr;for(const auto&c:v)if(c.tag==t){if(r)return nullptr;r=&c;}return r;}
bool atMostOne(const std::vector<Chunk>&v,const char*t){return std::count_if(v.begin(),v.end(),[&](const Chunk&c){return c.tag==t;})<=1;}
struct Song{Chunk whole,spr,bmt;const Chunk*unused=nullptr;Bytes bmt2;uint32_t number;std::string name;};
struct File{std::vector<Song>songs;Bytes header;};
bool patternExists(const uint8_t*p,const Chunk&song,uint8_t number){
 std::vector<Chunk>parts,patterns;if(!chunks(p,song.first,song.last,parts))return false;
 const auto*ptn=one(parts,"PTN1");if(!ptn||ptn->version!=0x400||!chunks(p,ptn->first,ptn->last,patterns))return false;
 size_t matches=0;
 for(const auto&part:patterns){
  if(part.tag!="PEV1"||part.version!=0x100||part.last-part.first<12)return false;
  const uint32_t count=be(p+part.first),width=be(p+part.first+4),index=be(p+part.first+8);
  if(width!=8||index>99||count>(part.last-part.first-12)/8||12+size_t(count)*8!=part.last-part.first)return false;
  if(index==number)++matches;
 }return matches==1;
}
bool parse(const uint8_t*p,size_t n,File&f){
 if(!p||n<100||n>128*1024*1024||std::memcmp(p,"KORG\x68\x01\x02\x01",8)||be(p+24)!=n)return false;
 size_t h=be(p+32);if(h<44||h>n-36)return false;
 uint32_t ns=be(p+40),nr=be(p+44);if(!ns||ns>200||nr>100000||h!=44+size_t(ns)*8+size_t(nr)*4)return false;
 if(be(p+48)!=124||be(p+56)!=4||be(p+60)!=8)return false;
 std::vector<Chunk>top,root,all;
 if(!chunks(p,36+h,n,top)||top.size()!=1||top[0].tag!="SNG1"||top[0].version!=0x400||!chunks(p,top[0].first,top[0].last,root))return false;
 auto sdk=one(root,"SDK1"),sgs=one(root,"SGS1");
 if(!sdk||!sgs||sdk->version!=0x100||sgs->version!=0x400||sdk->last-sdk->first!=12+size_t(ns)*64||be(p+sdk->first)!=ns||be(p+sdk->first+4)!=64)return false;
 if(!atMostOne(root,"RGN1"))return false;
 auto rgn=one(root,"RGN1");
 if(nr||rgn){if(!rgn||rgn->version!=0x100||rgn->last-rgn->first!=12+size_t(nr)*124||be(p+rgn->first)!=nr||be(p+rgn->first+4)!=124)return false;}
 if(!chunks(p,sgs->first,sgs->last,all)||all.size()!=ns)return false;
 f.header.assign(p,p+80);
 for(size_t i=0;i<ns;++i){
  const auto&s=all[i];std::vector<Chunk>parts;if(s.tag!="SDT1"||s.version!=0x400||!chunks(p,s.first,s.last,parts))return false;
  if(!atMostOne(parts,"BMT2")||!atMostOne(parts,"PTN1"))return false;
  auto spr=one(parts,"SPR1"),bmt=one(parts,"BMT1"),bmt2=one(parts,"BMT2");
  if(!spr||!bmt||spr->version!=0x100||bmt->version!=0x30100||spr->last-spr->first!=5276||bmt->last-bmt->first!=7822)return false;
  if(be(p+spr->first)!=1||be(p+spr->first+4)!=5264||be(p+bmt->first)!=1||be(p+bmt->first+4)!=7810)return false;
  const size_t rec=sdk->first+12+i*64;uint32_t number=be(p+spr->first+8);
  if(number>199||number!=be(p+bmt->first+8)||number!=be(p+80+i*8)||
     le(p+rec+52)!=s.first||le(p+rec+56)!=s.last-s.first)return false;
  auto ptn=one(parts,"PTN1");
  if(le(p+rec+60)!=(ptn?ptn->first-s.first:s.last-s.first))return false;
  if(std::any_of(f.songs.begin(),f.songs.end(),[&](const Song&x){return x.number==number;}))return false;
  size_t end=0;while(end<24&&p[rec+end]){if(p[rec+end]<32||p[rec+end]>126)return false;++end;}
  Song out{s,*spr,*bmt,nullptr,{},number,std::string(reinterpret_cast<const char*>(p+rec),end)};
  if(bmt2){if(bmt2->last-bmt2->first!=36)return false;out.bmt2.assign(p+bmt2->first,p+bmt2->last);}
  f.songs.push_back(out);
 }return true;
}
struct Note{int start,end;uint8_t key,velocity,track;};
using Event=std::array<uint8_t,8>;
Event bar(int number,int count,uint8_t meter){return {1,0,0,meter,uint8_t(count>>8),uint8_t(count),uint8_t(number>>8),uint8_t(number)};}
Event end(int last){return {3,0,0,0,0,0,uint8_t(last>>8),uint8_t(last)};}
Bytes events(const std::vector<Event>&v,int track){Bytes b;word(b,uint32_t(v.size()));word(b,8);word(b,uint32_t(track));for(const auto&e:v)b.insert(b.end(),e.begin(),e.end());return b;}
void plainTimbre(uint8_t*q,uint8_t track,uint8_t bank,uint8_t program){
 q[0]=program;q[1]=bank;q[2]=uint8_t(0x20|track);q[5]=127;
 q[7]=0;q[8]=0;q[9]=0;q[10]=0;q[11]=0;q[12]&=0x7f;q[14]=64;
 q[15]=0;q[16]=0;q[29]=0;
 q[36]=0;q[37]=127;q[38]=0;q[39]=0;q[40]=127;q[41]=1;q[42]=0;q[46]|=0x80;
}
bool make(const uint8_t*p,size_t n,size_t selected,const STNote*input,size_t count,double bpm,int num,int den,const char*name,Bytes&out,const STPatternOptions*patternOptions=nullptr,int emptyBars=0){
 File f;if(!parse(p,n,f)||selected>=f.songs.size()||(count&&!input)||(!count&&!emptyBars)||count>16384||emptyBars<0||emptyBars>999||!std::isfinite(bpm)||bpm<30||bpm>300||num<1||num>16||(den!=4&&den!=8&&den!=16)||!name)return false;
 size_t length=0;while(length<25&&name[length]){if(name[length]<32||name[length]>126)return false;++length;}if(!length||length>24)return false;
 std::vector<Note>notes;int last=0;
 const int barTicks=num*1920/den;
 for(size_t i=0;i<count;++i){const auto&v=input[i];
  if(!std::isfinite(v.beat)||!std::isfinite(v.length)||v.beat<0||v.length<=0||v.beat+v.length>double(barTicks)*999/480||v.note>127||!v.velocity||v.velocity>127||v.channel>15)return false;
  int start=int(std::lround(v.beat*480)),finish=int(std::lround((v.beat+v.length)*480));if(finish<=start)return false;
  notes.push_back({start,finish,v.note,v.velocity,v.channel});last=std::max(last,finish);
 }
 std::sort(notes.begin(),notes.end(),[](const Note&a,const Note&b){if(a.track!=b.track)return a.track<b.track;if(a.key!=b.key)return a.key<b.key;return a.start<b.start;});
 for(size_t i=1;i<notes.size();++i)if(notes[i].track==notes[i-1].track&&notes[i].key==notes[i-1].key&&notes[i].start<notes[i-1].end)return false;
 std::sort(notes.begin(),notes.end(),[](const Note&a,const Note&b){if(a.start!=b.start)return a.start<b.start;return a.key<b.key;});
 int bars=emptyBars?emptyBars:(last+barTicks-1)/barTicks;if(bars<1||bars>999)return false;
 std::vector<uint8_t>used;
 if(patternOptions){
  for(uint8_t t=0;t<16;++t)if(std::any_of(notes.begin(),notes.end(),[&](const Note&v){return v.track==t;}))used.push_back(t);
  if(bars>99||patternOptions->first_pattern+used.size()>100||patternOptions->first_key<37||patternOptions->first_key+used.size()>109||patternOptions->mode>2||patternOptions->sync>3)return false;
 }
 auto&source=f.songs[selected];Bytes control(p+source.spr.first+12,p+source.spr.last);
 control[0]&=0x7f;control[1]=0;uint8_t meter=uint8_t((den==4?0x10:den==8?0x20:0x30)|(num-1));control[2]=meter;control[3]=0;
 // Clear inherited automation/audio/pattern references and RPPR assignments.
 for(int i=0;i<16;++i){put(control,592+i*36,0xffffffff,true);put(control,1168+i*24,0xffffffff,true);control[592+i*36+29]&=0x1f;}
 for(int i=0;i<100;++i){size_t o=1552+i*32;std::fill(control.begin()+o,control.begin()+o+24,0);control[o+24]=1;control[o+25]=meter;put(control,o+28,0xffffffff,true);}
 std::fill(control.begin()+4752,control.end(),0);
 Bytes tracks;uint32_t midiBytes=0;
 for(int track=0;track<16;++track){
  put(control,12+track*36,midiBytes,true);control[41+track*36]&=0x1f;std::fill(control.begin()+44+track*36,control.begin()+48+track*36,0);
  std::vector<Event>v;
  for(int measure=0;measure<bars;++measure){std::vector<Event>body;const int first=measure*barTicks,z=first+barTicks;
   for(const auto&note:notes)if(!patternOptions&&note.track==track&&note.start<z&&note.end>first){
    int start=note.start<first?0x7fff:note.start-first;int duration=note.end>z?0x7fff:note.end-std::max(first,note.start);
    body.push_back({9,0,note.key,note.velocity,uint8_t(duration>>8),uint8_t(duration),uint8_t(start>>8),uint8_t(start)});
   }
   if(body.size()>=65535||v.size()+body.size()+2>(2399992-midiBytes)/8)return false;
   v.push_back(bar(measure,int(body.size()+1),0));v.insert(v.end(),body.begin(),body.end());
  }v.push_back(end(bars-1));midiBytes+=uint32_t(v.size()*8);append(tracks,chunk("MTE1",events(v,track),0x100));
 }
 put(control,588,midiBytes,true);std::vector<Event>master;
 for(int i=0;i<bars;++i){master.push_back(bar(i,i==0?2:1,meter));if(i==0){int tempo=int(std::lround(bpm*100));master.push_back({11,1,0,0x6b,uint8_t(tempo>>8),uint8_t(tempo),0,0});}}
 master.push_back(end(bars-1));uint32_t masterBytes=uint32_t(master.size()*8);
 if(midiBytes+masterBytes>2399992)return false;
 Bytes patternData;uint32_t patternBytes=0;
 for(size_t i=0;i<used.size();++i){
  const uint8_t track=used[i],number=uint8_t(patternOptions->first_pattern+i),key=uint8_t(patternOptions->first_key+i);
  std::vector<Event>v;
  for(int measure=0;measure<bars;++measure){
   std::vector<Event>body;const int first=measure*barTicks,z=first+barTicks;
   for(const auto&note:notes)if(note.track==track&&note.start<z&&note.end>first){
    int start=note.start<first?0x7fff:note.start-first,duration=note.end>z?0x7fff:note.end-std::max(first,note.start);
    body.push_back({9,0,note.key,note.velocity,uint8_t(duration>>8),uint8_t(duration),uint8_t(start>>8),uint8_t(start)});
   }
   if(body.size()>=65535||v.size()+body.size()+2>(2399992-midiBytes-masterBytes-patternBytes)/8)return false;
   v.push_back(bar(measure,int(body.size()+1),meter));v.insert(v.end(),body.begin(),body.end());
  }
  v.push_back(end(bars-1));
  const size_t o=1552+size_t(number)*32;std::string title="STAGE Track "+std::to_string(track+1);
  std::copy(title.begin(),title.end(),control.begin()+o);control[o+24]=uint8_t(bars);control[o+25]=meter;
  put(control,o+28,midiBytes+masterBytes+patternBytes,true);
  patternBytes+=uint32_t(v.size()*8);append(patternData,chunk("PEV1",events(v,number),0x100));
  const size_t r=4752+size_t(key)*4;control[r]=number;control[r+1]=uint8_t(track|(patternOptions->sync<<4));control[r+2]=uint8_t(0x10|patternOptions->mode);control[r+3]=0;control[0]|=0x80;
 }
 Bytes mdt=chunk("MTK1",tracks,0x400);append(mdt,chunk("TMA1",chunk("EVM1",events(master,0),0x100),0x400));
 Bytes spr;word(spr,1);word(spr,5264);word(spr,0);append(spr,control);
 Bytes bmt(p+source.bmt.first,p+source.bmt.last);put(bmt,8,0);std::fill(bmt.begin()+12,bmt.begin()+36,0);std::copy(name,name+length,bmt.begin()+12);
 for(uint8_t track=0;track<16;++track)if(std::any_of(notes.begin(),notes.end(),[&](const Note&v){return v.track==track;})){
  auto*q=bmt.data()+12+4802+size_t(track)*188;if(q[0]>127||q[1]>30)return false;
  plainTimbre(q,track,q[1],q[0]);
 }
 Bytes song=chunk("SPR1",spr,0x100);append(song,chunk("BMT1",bmt,0x30100));
 if(!source.bmt2.empty()){put(source.bmt2,0,0);append(song,chunk("BMT2",source.bmt2,0));}
 append(song,chunk("TRK1",chunk("MDT1",mdt,0x400),0x400));
 const uint32_t patternFileOffset=uint32_t(song.size()+12);
 if(!patternData.empty())append(song,chunk("PTN1",patternData,0x400));
 out=f.header;put(out,32,52);put(out,40,1);put(out,44,0);word(out,0);word(out,midiBytes+masterBytes+patternBytes);
 // Header 88 + SNG1 12 + SDK1(12+12+64) + RGN1(12+12) + SGS1 12 + SDT1 12.
 const uint32_t songOffset=236;
 Bytes record(64,0);std::copy(name,name+length,record.begin());put(record,24,5264+midiBytes+masterBytes+patternBytes,true);put(record,28,midiBytes,true);put(record,32,masterBytes,true);put(record,44,patternBytes,true);put(record,52,songOffset,true);put(record,56,uint32_t(song.size()),true);put(record,60,patternData.empty()?uint32_t(song.size()):patternFileOffset,true);
 Bytes sdk;word(sdk,1);word(sdk,64);word(sdk,0);append(sdk,record);
 Bytes regions;word(regions,0);word(regions,124);word(regions,0);
 Bytes root=chunk("SDK1",sdk,0x100);append(root,chunk("RGN1",regions,0x100));append(root,chunk("SGS1",chunk("SDT1",song,0x400),0x400));append(out,chunk("SNG1",root,0x400));put(out,24,uint32_t(out.size()));
 File result;return parse(out.data(),out.size(),result);
}
bool text(const char*p,size_t cap,std::string&out){
 size_t n=0;while(n<cap&&p[n]){if(p[n]<32||p[n]>126)return false;++n;}
 if(!n||n==cap)return false;
 out.assign(p,p+n);return true;
}
bool makeAudio(const uint8_t*p,size_t n,size_t selected,const STSongAudio*input,size_t count,double bpm,int num,int den,const char*name,Bytes&out){
 if(!input||!count||count>16||!std::isfinite(bpm)||bpm<30||bpm>300||num<1||num>16||(den!=4&&den!=8&&den!=16))return false;
 std::vector<const STSongAudio*>audio;double lastBeat=0;bool occupied[16]={};
 for(size_t i=0;i<count;++i){const auto&v=input[i];std::string title,path;
  if(v.track>15||occupied[v.track]||v.pan<1||v.pan>127||v.frames<2||v.frames>86400000||(v.sample_rate!=44100&&v.sample_rate!=48000)||!std::isfinite(v.beat)||v.beat<0||!text(v.name,25,title)||!text(v.path,81,path))return false;
  std::string number=std::to_string(v.track+1),prefix=std::string("SONG000\\ATRACK")+(number.size()==1?"0":"")+number+"\\";
  if(path.compare(0,prefix.size(),prefix)!=0)return false;
  const std::string file=path.substr(prefix.size());
  if(file.size()<5||file.size()>12||file.substr(file.size()-4)!=".WAV"||!std::all_of(file.begin(),file.end()-4,[](char c){return(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';}))return false;
  occupied[v.track]=true;audio.push_back(&v);lastBeat=std::max(lastBeat,v.beat+double(v.frames)/v.sample_rate*bpm/60);
 }
 const double quarters=double(num)*4/den,barCount=std::ceil(lastBeat/quarters);
 if(!std::isfinite(barCount)||barCount<1||barCount>999)return false;
 Bytes base;if(!make(p,n,selected,nullptr,0,bpm,num,den,name,base,nullptr,int(barCount)))return false;
 File f;if(!parse(base.data(),base.size(),f))return false;
 const auto&song=f.songs[0];std::vector<Chunk>parts;if(!chunks(base.data(),song.whole.first,song.whole.last,parts))return false;
 // The single-song base's SDK1 record starts at byte 124.
 Bytes record(base.begin()+124,base.begin()+188);
 const uint32_t beforeAudio=le(record.data()+28)+le(record.data()+32);
 std::sort(audio.begin(),audio.end(),[](const STSongAudio*a,const STSongAudio*b){return a->track<b->track;});
 Bytes regions;word(regions,uint32_t(count));word(regions,124);word(regions,0);Bytes audioTracks;
 for(size_t i=0;i<audio.size();++i){const auto&v=*audio[i];std::string title,path;text(v.name,25,title);text(v.path,81,path);
  Bytes region(124,0);std::copy(title.begin(),title.end(),region.begin());std::copy(path.begin(),path.end(),region.begin()+24);
  put(region,104,0,true);put(region,108,v.frames-1,true);region[112]=0;region[113]=v.track;append(regions,region);
  const int ticks=int(std::lround(v.beat*480)),barTicks=num*1920/den,measure=ticks/barTicks,tick=ticks%barTicks;
  if(measure>=int(barCount))return false;
  Bytes events;word(events,2);word(events,10);word(events,v.track);
  events.insert(events.end(),{9,127,uint8_t(i>>8),uint8_t(i),0,0,uint8_t(tick>>8),uint8_t(tick),uint8_t(measure>>8),uint8_t(measure)});
  events.insert(events.end(),{3,0,0,0,0,0,0,0,0,0});append(audioTracks,chunk("ATE1",events,0x100));
 }
 Bytes songData;
 for(const auto&part:parts){Bytes payload(base.begin()+part.first,base.begin()+part.last);
  if(part.tag=="SPR1")for(size_t i=0;i<audio.size();++i){const auto&v=*audio[i];size_t o=12+1168+size_t(v.track)*24;
   put(payload,o,beforeAudio+uint32_t(i*20),true);payload[o+4]=1;payload[o+5]&=0x3f;payload[o+6]=0;payload[o+7]=127;
   payload[o+8]=0;payload[o+9]=0;payload[o+10]&=0x7f;payload[o+11]=1;payload[o+12]=v.pan;payload[o+13]=0;payload[o+14]=0;payload[o+15]=0;payload[o+16]=0;payload[o+18]=0xe3;
  }
  if(part.tag=="BMT1")for(size_t track=0;track<16;++track){size_t o=12+4802+track*188;payload[o]=0;payload[o+1]=0;payload[o+2]=uint8_t(track);payload[o+5]=0;}
  if(part.tag=="TRK1")append(payload,chunk("ADT1",chunk("ATK1",audioTracks,0x400),0x400));
  append(songData,chunk(part.tag.c_str(),payload,part.version));
 }
 const uint32_t audioBytes=uint32_t(count*20);put(record,24,5264+beforeAudio+audioBytes,true);put(record,36,audioBytes,true);
 put(record,56,uint32_t(songData.size()),true);put(record,60,uint32_t(songData.size()),true);
 out.assign(base.begin(),base.begin()+88);put(out,32,uint32_t(52+count*4));put(out,44,uint32_t(count));put(out,84,beforeAudio+audioBytes);
 for(size_t i=0;i<count;++i)word(out,uint32_t(i));
 // File offset to the rebuilt SPR1 after header, SNG1, SDK1, RGN1, SGS1 and SDT1.
 put(record,52,uint32_t(236+count*128),true);
 Bytes sdk;word(sdk,1);word(sdk,64);word(sdk,0);append(sdk,record);
 Bytes root=chunk("SDK1",sdk,0x100);append(root,chunk("RGN1",regions,0x100));append(root,chunk("SGS1",chunk("SDT1",songData,0x400),0x400));append(out,chunk("SNG1",root,0x400));put(out,24,uint32_t(out.size()));
 File result;return parse(out.data(),out.size(),result);
}
}
extern "C" size_t st_kronos_sng_songs(const uint8_t*p,size_t n,STSongInfo*out,size_t cap){
 File f;if(!parse(p,n,f))return 0;if(out&&cap>=f.songs.size())for(size_t i=0;i<f.songs.size();++i){out[i]={};std::memcpy(out[i].name,f.songs[i].name.data(),f.songs[i].name.size());out[i].number=f.songs[i].number;}return f.songs.size();
}
extern "C" size_t st_kronos_sng_file(const uint8_t*p,size_t n,size_t song,const STNote*notes,size_t count,double bpm,int num,int den,const char*name,uint8_t*out,size_t cap){
 Bytes result;if(!make(p,n,song,notes,count,bpm,num,den,name,result))return 0;if(out&&cap>=result.size())std::copy(result.begin(),result.end(),out);return result.size();
}
extern "C" size_t st_kronos_sng_patterns(const uint8_t*p,size_t n,size_t song,const STNote*notes,size_t count,double bpm,int num,int den,const char*name,const STPatternOptions*options,uint8_t*out,size_t cap){
 try{
  if(!options)return 0;
  Bytes result;if(!make(p,n,song,notes,count,bpm,num,den,name,result,options))return 0;
  if(out&&cap>=result.size())std::copy(result.begin(),result.end(),out);
  return result.size();
 }catch(...){return 0;}
}
extern "C" size_t st_kronos_sng_audio(const uint8_t*p,size_t n,size_t song,const STSongAudio*audio,size_t count,double bpm,int num,int den,const char*name,uint8_t*out,size_t cap){
 try{
  Bytes result;if(!makeAudio(p,n,song,audio,count,bpm,num,den,name,result))return 0;
  if(out&&cap>=result.size())std::copy(result.begin(),result.end(),out);
  return result.size();
 }catch(...){return 0;}
}
extern "C" int st_kronos_sng_rppr_get(const uint8_t*p,size_t n,size_t song,uint8_t key,STRppr*out){
 File f;if(!out||key<37||key>108||!parse(p,n,f)||song>=f.songs.size())return 0;
 size_t control=f.songs[song].spr.first+12,o=control+4752+size_t(key)*4;
 STRppr v{};v.enabled=(p[control]&0x80)?1:0;v.pattern=p[o];v.track=p[o+1]&15;v.sync=p[o+1]>>4;v.mode=p[o+2]&15;v.status=p[o+2]>>4;v.shift=int8_t(p[o+3]);
 if(v.sync>3||v.mode>2||v.status>2||v.shift< -12||v.shift>12)return 0;
 *out=v;return 1;
}
extern "C" int st_kronos_sng_assign_program(uint8_t*p,size_t n,size_t song,uint8_t track,uint8_t bank,uint8_t program){
 File f;if(track>15||bank>30||program>127||!parse(p,n,f)||song>=f.songs.size())return 0;
 // KORG CombiAndSongTimbreSet.txt, v3: 16 timbres, 188 bytes each.
 uint8_t*q=p+f.songs[song].bmt.first+12+4802+size_t(track)*188;
 plainTimbre(q,track,bank,program);
 return 1;
}
extern "C" int st_kronos_sng_rppr_set(uint8_t*p,size_t n,size_t song,uint8_t key,const STRppr*v){
 File f;if(!v||key<37||key>108||v->enabled>1||v->sync>3||v->mode>2||v->status>2||v->track>15||v->shift< -12||v->shift>12||!parse(p,n,f)||song>=f.songs.size())return 0;
 size_t control=f.songs[song].spr.first+12,o=control+4752+size_t(key)*4;
 if(v->status==1&&v->pattern<100&&(!patternExists(p,f.songs[song].whole,v->pattern)||le(p+control+1580+size_t(v->pattern)*32)==0xffffffff))return 0;
 p[control]=uint8_t((p[control]&0x7f)|(v->enabled?0x80:0));p[o]=v->pattern;p[o+1]=uint8_t(v->track|(v->sync<<4));p[o+2]=uint8_t(v->mode|(v->status<<4));p[o+3]=uint8_t(v->shift);return 1;
}
