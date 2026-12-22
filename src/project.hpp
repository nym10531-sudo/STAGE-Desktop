#pragma once
#include "live.hpp"
#include <string_view>

namespace live {
// Read only the original StoredZIP local entries. Nothing is extracted to disk.
struct Package {
    Bytes file;
    Bytes find(std::string_view key)const{
        for(size_t p=0;p+30<=file.size()&&word(file,p)==0x04034b50;){
            auto len=word(file,p+18),names=word(file,p+26,2),extra=word(file,p+28,2);
            if(word(file,p+8,2)||word(file,p+6,2)&9||len!=word(file,p+22))return {};
            size_t start=p+30+names+extra;
            if(start+len>file.size())return {};
            if(std::string_view((const char*)file.data()+p+30,names)==key){
                auto data=file.subspan(start,len);
                return st_crc32(data.data(),len,0)==word(file,p+14)?data:Bytes{};
            }
            p=start+len;
        }
        return {};
    }
};
// Bounded scanner for the Apple project's known numeric, boolean and file fields.
struct Json {
    std::string_view s;
    char peek()const{return s.empty()?0:s.front();}
    void ws(){while(peek()&&peek()<=' ')s.remove_prefix(1);}
    bool take(char c){ws();if(peek()!=c||s.empty())return false;s.remove_prefix(1);return true;}
    bool skip(int depth=0){
        ws();if(depth>48||s.empty())return false;
        if(take('"')){
            while(!s.empty()){
                char c=peek();s.remove_prefix(1);
                if(c=='"')return true;
                if(c=='\\'){if(s.empty())return false;s.remove_prefix(1);}
            }
            return false;
        }
        bool obj=peek()=='{';
        if(obj||peek()=='['){
            s.remove_prefix(1);char end=obj?'}':']';
            if(take(end))return true;
            do{
                if(obj&&(!skip(depth+1)||!take(':')))return false;
                if(!skip(depth+1))return false;
            }while(take(','));
            return take(end);
        }
        auto n=s.size();
        while(peek()>' '&&peek()!=','&&peek()!=']'&&peek()!='}')s.remove_prefix(1);
        return n!=s.size();
    }
    Json field(std::string_view key)const{
        auto q=*this;if(!q.take('{'))return {};
        do{
            q.ws();auto k=q.s;if(q.peek()!='"'||!q.skip())return {};
            size_t len=k.size()-q.s.size()-2;
            if(!q.take(':'))return {};
            q.ws();auto v=q.s;if(!q.skip())return {};
            if(k.substr(1,len)==key)return {v.substr(0,v.size()-q.s.size())};
        }while(q.take(','));
        return {};
    }
    double get(std::string_view key,double def,double max)const{
        auto v=field(key);if(!v.peek())return def;
        bool neg=v.take('-');if(neg&&key!="semitones"&&key!="cents")return def;
        double x=0,scale=0;
        for(char c:v.s){
            if(c=='.'&&!scale){scale=.1;continue;}
            if(c<'0'||c>'9')return def;
            if(scale){x+=(c-'0')*scale;scale*=.1;}else x=x*10+(c-'0');
            if(x>max)return def;
        }
        return neg?-x:x;
    }
};
inline bool loadProject(Bytes zip,Mixer& target){
    Package pack{zip};auto raw=pack.find("project.stageproject");
    if(raw.empty()||raw.size()>16000000)return false;
    Json top{{(const char*)raw.data(),raw.size()}};
    auto slots=top.field("clips");if(!slots.take('['))return false;
    Mixer m;
    m.bpm=std::max(20.,top.get("manualBPM",100,400));
    m.num=std::max(1,int(top.get("beatsPerBar",4,32)));
    m.den=std::max(1,int(top.get("beatUnit",4,32)));
    m.master=top.get("master",1,4);
    m.mode=top.field("quantized").s=="false"?0:top.field("switchAtEnd").s=="true"?2:1;
    int loaded=0;size_t total=0;
    for(int i=0;i<4;i++){
        if(i&&!slots.take(','))return false;
        slots.ws();auto start=slots.s;if(!slots.skip())return false;
        Json c{start.substr(0,start.size()-slots.s.size())};
        auto asset=c.field("asset").s;
        if(asset.empty()||asset=="null")continue;
        if(asset.size()<3||asset.size()>200||asset.front()!='"'||asset.back()!='"')return false;
        char key[220]="Assets/";
        std::memcpy(key+7,asset.data()+1,asset.size()-2);
        auto data=pack.find(key);
        if(data.empty()||(total+=data.size())>536870912)return false;
        auto& t=m.tracks[i];t=wav(data);if(!t.frames())return false;
        auto name=c.field("name").s;
        if(name.size()<=2)name=asset;
        for(size_t j=1;j+1<name.size()&&j<64;j++)t.name[j-1]=(uint8_t)name[j]<128?name[j]:L'?';
        t.pitch=std::clamp(c.get("semitones",0,24)+c.get("cents",0,100)/100.,-24.,24.);
        t.gain=c.get("volume",1,2);
        t.loop=c.field("loop").s!="false";
        t.bpm=c.field("analysis").get("bpm",m.bpm,400);if(t.bpm<20)t.bpm=m.bpm;
        size_t a=size_t(c.get("trimStart",0,86400)*t.hz);
        size_t b=size_t(c.get("trimEnd",0,86400)*t.hz);
        if(!b||b>t.frames())b=t.frames();
        if(a>=b)return false;
        t.audio.resize(2*b);t.audio.erase(t.audio.begin(),t.audio.begin()+2*a);loaded++;
    }
    if(!slots.take(']')||!loaded)return false;
    target=std::move(m);return true;
}
}
namespace live {
// Windows-only snapshots contain decoded audio so original files can move.
inline std::vector<uint8_t> saveSet(const Mixer& m){
    std::vector<uint8_t> out;
    size_t size=64+4*1024;
    for(auto&t:m.tracks)size+=t.audio.size()*sizeof(float);
    if(size>1073741824)return {};
    out.reserve(size);
    auto bytes=[&](const void* data,size_t n){
        if(!n)return;
        auto p=(const uint8_t*)data;out.insert(out.end(),p,p+n);
    };
    auto put=[&](uint32_t x){bytes(&x,4);};
    put(0x31445453);put(m.num);put(m.den);put(m.mode);put(uint32_t(m.bpm*1000+.5));put(uint32_t(m.master*1000+.5));
    for(auto&t:m.tracks){
        put(t.hz);put(uint32_t(t.bpm*1000+.5));put(uint32_t(t.gain*1000+.5));put((t.loop?1:0)+2*uint32_t(2400.5+t.pitch*100));
        for(int i=0;i<64;i++)put(t.name[i]);
        put(uint32_t(t.frames()));bytes(t.audio.data(),t.audio.size()*sizeof(float));
    }
    put(st_crc32(out.data(),out.size(),0));return out;
}
inline bool restoreSet(Bytes data,Mixer& target){
    if(data.size()<32||data.size()>1073741824||word(data,data.size()-4)!=st_crc32(data.data(),data.size()-4,0))return false;
    size_t p=0;auto get=[&](){auto x=word(data,p);p+=4;return x;};
    if(get()!=0x31445453)return false;
    Mixer m;m.num=get();m.den=get();m.mode=get();m.bpm=get()/1000.;m.master=get()/1000.;
    if(m.num<1||m.num>32||m.den<1||m.den>32||m.mode<0||m.mode>2||m.bpm<20||m.bpm>400||m.master>4)return false;
    for(auto&t:m.tracks){
        t.hz=get();t.bpm=get()/1000.;t.gain=get()/1000.;auto flags=get();t.loop=(flags&1)!=0;t.pitch=(int(flags>>1)-2400)/100.;if(std::abs(t.pitch)>24)return false;
        if(t.hz<8000||t.hz>192000||t.bpm<20||t.bpm>600||t.gain>2)return false;
        for(int i=0;i<64;i++)t.name[i]=wchar_t(get()&0xffff);
        size_t n=get();
        if(p+8*n>data.size()-4)return false;
        if(n){
            t.audio.resize(n*2);std::memcpy(t.audio.data(),data.data()+p,8*n);p+=8*n;
            for(float x:t.audio)if(!std::isfinite(x))return false;
        }
    }
    if(p+4!=data.size())return false;
    target=std::move(m);return true;
}
}
