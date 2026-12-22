#include "StageCore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>
// Independent experimental writer. Inferred Sfmt/SPnt/APnt fields are isolated
// here; they must not be described as a manufacturer-certified implementation.
namespace {
using Bytes=std::vector<uint8_t>;
const char*names[]={"Intro A","Intro B","Intro C","Main A","Main B","Main C","Main D","Fill In AA","Fill In BB","Fill In CC","Fill In DD","Fill In BA","Ending A","Ending B","Ending C"};
uint32_t le(const uint8_t*p){return uint32_t(p[3])<<24|uint32_t(p[2])<<16|uint32_t(p[1])<<8|p[0];}
void word(Bytes&b,uint32_t v){for(int i=3;i>=0;--i)b.push_back(uint8_t(v>>(i*8)));}
void half(Bytes&b,uint16_t v){b.push_back(uint8_t(v>>8));b.push_back(uint8_t(v));}
void append(Bytes&b,const Bytes&v){b.insert(b.end(),v.begin(),v.end());}
Bytes chunk(const char*t,const Bytes&v){Bytes b(t,t+4);word(b,uint32_t(v.size()));append(b,v);return b;}
Bytes ascii(const std::string&s){return Bytes(s.begin(),s.end());}
void vlq(Bytes&b,uint32_t v){uint8_t q[4];int i=0;q[i++]=uint8_t(v&127);while((v>>=7))q[i++]=uint8_t((v&127)|128);while(i)b.push_back(q[--i]);}
void meta(Bytes&b,uint32_t delta,uint8_t type,const Bytes&value){vlq(b,delta);b.push_back(255);b.push_back(type);vlq(b,uint32_t(value.size()));append(b,value);}
struct Part{int id,bars;uint32_t frames;Bytes pcm;};
bool pcm(const uint8_t*p,size_t n,Bytes&out,uint32_t&frames){
 if(!p||n<44||n>128*1024*1024||std::memcmp(p,"RIFF",4)||std::memcmp(p+8,"WAVE",4)||le(p+4)!=n-8)return false;
 bool fmt=false,dat=false;
 for(size_t o=12;o<n;){if(n-o<8)return false;size_t size=le(p+o+4);if(size>n-o-8)return false;const uint8_t*q=p+o+8;
  if(!std::memcmp(p+o,"fmt ",4)){
   if(fmt||size<16||q[0]!=1||q[1]||q[2]!=2||q[3]||le(q+4)!=44100||le(q+8)!=176400||q[12]!=4||q[13]||q[14]!=16||q[15])return false;
   fmt=true;
  }else if(!std::memcmp(p+o,"data",4)){if(dat||!size||size%4)return false;dat=true;out.assign(q,q+size);}
  size_t step=8+size+(size&1);if(step>n-o)return false;o+=step;
 }
 frames=uint32_t(out.size()/4);return fmt&&dat;
}
struct Onset{uint32_t frame;double strength;};
std::vector<Onset>onsets(const Part&p){
 // 5 ms RMS envelope with adaptive positive-energy rise; tempo is explicit,
 // never inferred here. No donor analysis is reused for different PCM.
 constexpr uint32_t hop=220;std::vector<double>env;
 for(uint32_t f=0;f<p.frames;f+=hop){double sum=0;uint32_t end=std::min(p.frames,f+hop);
  for(uint32_t i=f;i<end;++i)for(int ch=0;ch<2;++ch){size_t o=size_t(i)*4+ch*2;int v=int(p.pcm[o])|(int(p.pcm[o+1])<<8);if(v>=32768)v-=65536;sum+=double(v)*v/(32768.0*32768.0);}
  env.push_back(std::sqrt(sum/(2*(end-f))));
 }
 std::vector<Onset>out;double mean=0,previous=0;size_t last=0;
 for(size_t i=0;i<env.size();++i){double value=env[i],rise=value-previous;mean=0.95*mean+0.05*value;
  if(value>0.004&&rise>std::max(0.003,mean*0.25)&&(out.empty()||i-last>=4)){
   out.push_back({uint32_t(i*hop),rise});last=i;
  }previous=value;
 }return out;
}
uint32_t beatStamp(uint32_t frame,uint32_t frames,double quarters){
 double beat=double(frame)/frames*quarters;uint32_t whole=uint32_t(std::floor(beat));uint32_t fraction=uint32_t(std::floor((beat-whole)*1920));
 return (whole<<16)|std::min<uint32_t>(fraction,1919);
}
Bytes wave(const Part&p,int num,int den){
 const double quarters=double(p.bars)*num*4/den;auto points=onsets(p);Bytes bp,ap,sp;
 const int beats=int(std::ceil(quarters));
 for(int i=0;i<beats;++i){word(bp,uint32_t(std::llround(p.frames*i/quarters)));word(bp,uint32_t(i)*65536);}
 word(bp,p.frames);word(bp,uint32_t(std::llround(quarters*65536)));
 for(const auto&o:points){word(ap,o.frame);word(ap,beatStamp(o.frame,p.frames,quarters));}
 for(int i=0;i<beats;++i){uint32_t frame=uint32_t(std::llround(p.frames*i/quarters));double strength=-1;
  for(const auto&o:points){double beat=double(o.frame)/p.frames*quarters;if(beat>=i&&beat<std::min(quarters,double(i+1))&&o.strength>strength){frame=o.frame;strength=o.strength;}}
  uint32_t stamp=beatStamp(frame,p.frames,quarters);word(sp,frame);half(sp,uint16_t(stamp>>16));sp.push_back(4);sp.push_back(4);half(sp,uint16_t(stamp));
 }
 // Version-1 Sfmt prefix shared by inspected Audio Phraser exports. Fields:
 // tempo microseconds, time signature, section bars, analysis rates 22050 Hz.
 Bytes sf={0,1,0,0,0,1,0xd4,0xc0,0xb7,0x1b,0,uint8_t(num),0,24,8,0,1,uint8_t(p.bars>>8),uint8_t(p.bars),0,0,0,0,0,0,0,0,0,0,0x56,0x22,0,0,0x56,0x22};
 uint32_t tempo=uint32_t(std::llround(double(p.frames)*1000000/(44100*quarters)));sf[2]=uint8_t(tempo>>16);sf[3]=uint8_t(tempo>>8);sf[4]=uint8_t(tempo);int exponent=0;while((1<<exponent)<den)++exponent;sf[12]=uint8_t(exponent);
 append(sf,chunk("SPnt",sp));append(sf,chunk("Sdec",ascii(names[p.id])));
 Bytes fmt;half(fmt,1);half(fmt,2);word(fmt,44100);word(fmt,176400);half(fmt,4);half(fmt,16);
 Bytes info=chunk("BPnt",bp);append(info,chunk("OPnt",{}));append(info,chunk("APnt",ap));append(info,chunk("ATmp",{}));
 Bytes out=ascii("WAVE");append(out,chunk("Afmt",fmt));append(out,chunk("Sfmt",sf));append(out,chunk("Adat",p.pcm));append(out,chunk("AInf",info));return out;
}
}
struct STAusWriter{double bpm;int num,den;size_t bytes=0;std::vector<Part>parts;mutable Bytes cached;};
extern "C" STAusWriter*st_aus_writer_create(double bpm,int num,int den){
 if(!std::isfinite(bpm)||bpm<30||bpm>300||num<1||num>16||(den!=1&&den!=2&&den!=4&&den!=8&&den!=16&&den!=32))return nullptr;
 try{return new STAusWriter{bpm,num,den,0,{},{}};}catch(...){return nullptr;}
}
extern "C" void st_aus_writer_destroy(STAusWriter*w){delete w;}
extern "C" int st_aus_writer_add(STAusWriter*w,int section,int bars,const uint8_t*p,size_t n){
 try{
 if(!w||section<0||section>=15||bars<1||bars>((section>=7&&section<=11)?1:32)||std::any_of(w->parts.begin(),w->parts.end(),[&](const Part&v){return v.id==section;}))return 0;
 Part v{section,bars,0,{}};if(!pcm(p,n,v.pcm,v.frames)||v.pcm.size()>128*1024*1024-w->bytes)return 0;
 double expected=double(bars)*w->num*4/w->den*60/w->bpm;
 if(std::abs(double(v.frames)/44100-expected)>0.06)return 0;
 const size_t added=v.pcm.size();w->parts.push_back(std::move(v));w->bytes+=added;Bytes{}.swap(w->cached);return 1;
 }catch(...){return 0;}
}
extern "C" size_t st_aus_writer_file(const STAusWriter*w,uint8_t*out,size_t cap){
 try{
 if(!w||w->parts.empty())return 0;
 if(!w->cached.empty()){if(out&&cap>=w->cached.size())std::copy(w->cached.begin(),w->cached.end(),out);return w->cached.size();}
 std::vector<const Part*>parts;for(const auto&part:w->parts)parts.push_back(&part);
 std::sort(parts.begin(),parts.end(),[](const Part*a,const Part*b){return a->id<b->id;});
 int exponent=0;while((1<<exponent)<w->den)++exponent;
 Bytes track;meta(track,0,0x58,{uint8_t(w->num),uint8_t(exponent),24,8});uint32_t tempo=uint32_t(std::llround(60000000/w->bpm));meta(track,0,0x51,{uint8_t(tempo>>16),uint8_t(tempo>>8),uint8_t(tempo)});
 // Audio Phraser places the GM/XG setup in the measure before the first
 // part. Preserve the measure on short/compound signatures as well.
 Bytes title=ascii("STAGE Audio Style");title.resize(32,0);
 meta(track,0,6,ascii("SFF2"));meta(track,0,3,title);meta(track,0,6,ascii("SInt"));
 track.insert(track.end(),{0,0xf0,5,0x7e,0x7f,9,1,0xf7});meta(track,0,0x59,{0,0});
 meta(track,0,0x54,{0x61,0,0,0,0});meta(track,0,0x7f,{0x43,0,1,0});
 uint32_t next=uint32_t(w->num*3840/w->den),tick=std::min<uint32_t>(500,next/2);
 vlq(track,tick);track.insert(track.end(),{0xf0,8,0x43,0x10,0x4c,0,0,0x7e,0,0xf7});
 Bytes assembly,audio;std::string descriptions;
 for(const auto*part:parts){const auto&p=*part;meta(track,next-tick,6,ascii(names[p.id]));tick=next;next+=uint32_t(p.bars*w->num*3840/w->den);
  if(!descriptions.empty())descriptions+=",";
  descriptions+=names[p.id];
  std::string internal="AST_stage_"+std::to_string(p.id);Bytes atab(97,0);atab[0]=0;std::fill(atab.begin()+1,atab.begin()+9,32);atab[9]=41;std::copy(internal.begin(),internal.end(),atab.begin()+10);
  const std::array<uint8_t,10>tail={1,15,255,7,255,255,255,255,0,0};std::copy(tail.begin(),tail.end(),atab.begin()+60);for(size_t o:{71,76,82,88})atab[o]=127;
  Bytes mix={1,0xe0,0,0xff,0x58,4,uint8_t(w->num),uint8_t(exponent),24,8,0,0xb0,7,80,0,10,64,0,91,0,0,255,47,0};
  Bytes segment=chunk("Adec",ascii(names[p.id]));append(segment,chunk("Atab",atab));append(segment,chunk("AMix",mix));append(assembly,chunk("ASEG",segment));
  Bytes name(50,0);std::copy(internal.begin(),internal.end(),name.begin());Bytes sound=chunk("ANdc",name);append(sound,chunk("AWav",wave(p,w->num,w->den)));append(audio,chunk("ADSg",sound));
 }
 meta(track,next-tick,0x2f,{});
 // Audio Phraser rhythm-only Ctb2: root fixed, bypass, no chord pitch following.
 Bytes table={8,'R','h','y','t','h','m','1',' ',8,1,0,0,0,0,0,0,0,0,2,0,127,1,0,6,0,127,1,1,0,6,0,127,1,1,0,6,0,127,1,0,0,0,0,0,0,0};
 Bytes casm=chunk("Sdec",ascii(descriptions));append(casm,chunk("Ctb2",table));
 Bytes result=chunk("MThd",{0,0,0,1,3,0xc0});append(result,chunk("MTrk",track));append(result,chunk("CASM",chunk("CSEG",casm)));append(result,chunk("AASM",assembly));append(result,chunk("AFil",audio));
 STAusInfo info{};if(!st_yamaha_aus_info(result.data(),result.size(),&info)||st_yamaha_aus_sections(result.data(),result.size(),nullptr,0)!=parts.size())return 0;
 w->cached=std::move(result);
 if(out&&cap>=w->cached.size())std::copy(w->cached.begin(),w->cached.end(),out);
 return w->cached.size();
 }catch(...){return 0;}
}

namespace {
struct Hit {
    uint32_t tick;
    uint8_t key;
    uint8_t velocity;
};

bool rhythmNotes(Bytes &track, const STNote *input, size_t count, uint32_t ticks,
                 uint8_t channel, uint32_t &lastTick, uint32_t start) {
    std::vector<Hit> events;
    events.reserve(2*count);
    for (size_t i=0;i<count;++i) {
        const STNote &note=input[i];
        if (!std::isfinite(note.beat) || !std::isfinite(note.length) || note.beat<0 ||
            note.length<=0 || note.note>127 || note.velocity<1 || note.velocity>127 ||
            note.channel!=channel || (note.beat+note.length)*960>ticks+0.50001) return false;
        const uint32_t on=uint32_t(std::llround(note.beat*960));
        const uint32_t off=uint32_t(std::llround((note.beat+note.length)*960));
        if (on>=off || off>ticks) return false;
        events.push_back({on,note.note,note.velocity});
        events.push_back({off,note.note,0});
    }
    std::sort(events.begin(),events.end(),[](const Hit &a,const Hit &b){
        if (a.tick!=b.tick) return a.tick<b.tick;
        if (a.velocity!=b.velocity) return a.velocity<b.velocity; // release before retrigger
        return a.key<b.key;
    });
    std::array<bool,128> held{};
    for (const Hit &hit:events) {
        const bool on=hit.velocity!=0;
        if (held[hit.key]==on) return false;
        held[hit.key]=on;
        const uint32_t when=start+hit.tick;
        vlq(track,when-lastTick);
        track.insert(track.end(),{uint8_t((on ? 0x90:0x80)|channel),hit.key,hit.velocity});
        lastTick=when;
    }
    return true;
}

Bytes rhythmTable(uint8_t channel) {
    // All chord roots and types enabled, root fixed, NTT bypass, bass off.
    // The muted placeholder used by an audio-only AUS must not be used here.
    Bytes table(47,0);
    table[0]=table[9]=channel;
    std::string label=channel==8 ? "Rhythm1 " : "Rhythm2 ";
    std::copy(label.begin(),label.end(),table.begin()+1);
    table[10]=1;
    const uint8_t active[]={15,255,7,255,255,255,255};
    std::copy(std::begin(active),std::end(active),table.begin()+11);
    table[19]=2;
    table[21]=127;
    for (size_t pos:{22,28,34}) {
        table[pos]=1;
        table[pos+2]=6;
        table[pos+4]=127;
        table[pos+5]=1;
    }
    return table;
}
}

extern "C" size_t st_yamaha_rhythm_style(const STStylePattern *parts, size_t partCount,
                                        const STNote *notes, size_t noteCount, double bpm,
                                        int num, int den, int msb, int lsb, int program,
                                        uint8_t *output, size_t capacity) {
    try {
        if (!parts || partCount==0 || partCount>15 || !notes || noteCount==0 || noteCount>100000 ||
            !std::isfinite(bpm) || bpm<30 || bpm>300 || num<1 || num>16 ||
            den<1 || den>32 || (den & (den-1)) || lsb<0 || lsb>127 || program<0 || program>127 ||
            (msb!=63 && msb!=62 && msb!=126 && msb!=127)) return 0;
        const uint8_t channel=msb==63 ? 8:9;
        int exponent=0;
        while ((1<<exponent)<den) ++exponent;
        const uint32_t bar=uint32_t(num*3840/den);
        const uint32_t tempo=uint32_t(std::llround(60000000/bpm));
        Bytes track;
        meta(track,0,0x58,{uint8_t(num),uint8_t(exponent),24,8});
        meta(track,0,0x51,{uint8_t(tempo>>16),uint8_t(tempo>>8),uint8_t(tempo)});
        meta(track,0,6,ascii("SFF2"));
        meta(track,0,3,ascii("STAGE Rhythm"));
        meta(track,0,6,ascii("SInt"));
        track.insert(track.end(),{0,0xf0,5,0x7e,0x7f,9,1,0xf7});
        meta(track,0,0x59,{0,0});
        const uint32_t reset=std::min<uint32_t>(64,bar/4);
        vlq(track,reset);
        track.insert(track.end(),{0xf0,8,0x43,0x10,0x4c,0,0,0x7e,0,0xf7});
        vlq(track,reset);
        const uint8_t cc=uint8_t(0xb0|channel);
        track.insert(track.end(),{cc,0,uint8_t(msb),0,cc,32,uint8_t(lsb),0,uint8_t(0xc0|channel),
                                  uint8_t(program),0,cc,7,127,0,cc,10,64,0,cc,91,0,0,cc,93,0});
        uint32_t lastTick=reset*2, start=bar;
        size_t cursor=0;
        std::array<bool,15> used{};
        std::string descriptions;
        for (size_t i=0;i<partCount;++i) {
            const STStylePattern &part=parts[i];
            const unsigned id=part.section;
            if (id>=15 || used[id] || part.bars<1 || part.bars>((id>=7 && id<=11)?1u:32u) ||
                !part.note_count || part.note_count>noteCount-cursor) return 0;
            used[id]=true;
            const uint32_t ticks=bar*part.bars;
            if (i) descriptions.push_back(',');
            descriptions+=names[id];
            meta(track,start-lastTick,6,ascii(names[id]));
            lastTick=start;
            if (!rhythmNotes(track,notes+cursor,part.note_count,ticks,channel,lastTick,start)) return 0;
            cursor+=part.note_count;
            start+=ticks;
        }
        if (cursor!=noteCount) return 0;
        meta(track,start-lastTick,0x2f,{});
        Bytes segment=chunk("Sdec",ascii(descriptions));
        append(segment,chunk("Ctb2",rhythmTable(channel)));
        Bytes result=chunk("MThd",{0,0,0,1,3,0xc0});
        append(result,chunk("MTrk",track));
        append(result,chunk("CASM",chunk("CSEG",segment)));
        if (output) {
            if (capacity<result.size()) return 0;
            std::copy(result.begin(),result.end(),output);
        }
        return result.size();
    } catch (...) {return 0;}
}
