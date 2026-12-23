#pragma once
#include "studio.hpp"
namespace live {
// Build 69's StoredZIP reader accepts only uncompressed entries.
struct Archive {
    Blob data,central;int entries=0;
    void file(const char* name,Bytes bytes){
        auto start=data.size(),len=std::strlen(name);
        auto crc=st_crc32(bytes.data(),bytes.size(),0);
        put(data,0x04034b50);put(central,0x02014b50);put(central,20,2);
        for(Blob* v:{&data,&central}){
            put(*v,20,2);put(*v,0x800,2);put(*v,0,2);put(*v,0,2);put(*v,33,2);
            put(*v,crc);put(*v,bytes.size());put(*v,bytes.size());put(*v,len,2);put(*v,0,2);
        }
        put(central,0,2);put(central,0,4);put(central,0,4);put(central,start);
        for(Blob* v:{&data,&central})v->insert(v->end(),name,name+len);
        data.insert(data.end(),bytes.begin(),bytes.end());entries++;
    }
    Blob finish(){
        auto off=data.size();data.insert(data.end(),central.begin(),central.end());
        put(data,0x06054b50);put(data,0);put(data,entries,2);put(data,entries,2);
        put(data,central.size());put(data,off);put(data,0,2);return std::move(data);
    }
};
struct Text{
    Blob b;
    void str(const char*s){while(*s)b.push_back(uint8_t(*s++));}
    void digits(uint64_t n){if(n>=10)digits(n/10);b.push_back('0'+n%10);}
    void num(double n){
        if(n<0){n=-n;str("-");}
        uint64_t x=uint64_t(n*1000000+.5);digits(x/1000000);
        if(x%1000000){str(".");for(int k=100000;k;k/=10)b.push_back('0'+(x/k)%10);}
    }
    void uuid(uint64_t seed,int id){
        str("\"A38E0");digits(id);str("C1-CA31-4254-8E");
        for(int i=13;i>=0;i--){if(i==11)str("-");b.push_back("0123456789ABCDEF"[(seed>>(4*i))&15]);}
        str("\"");
    }
    void title(const wchar_t* name){
        str("\"");
        for(int i=0;name[i]&&i<64;i++){
            unsigned c=unsigned(name[i]);if(c<32)continue;
            if(c==34||c==92)str("\\");
            if(c<128)b.push_back(c);
            else {str("\\u");for(int k=3;k>=0;k--)b.push_back("0123456789abcdef"[(c>>(4*k))&15]);}
        }
        str("\"");
    }
};
inline Blob ipad(const Mixer&m,double speed,uint64_t serial,const int *parts,int selected){
    if(speed<30||speed>300||m.num>16)return {};
    Archive z;Text j;
    j.str(R"json({"schema":3,"name":"STAGE Desktop","modified":0,"profile":"Genos2","kronosModel":"Kronos (Original)","firmware":"","id":)json");
    j.uuid(serial,0);
    j.str(R"(,"instrument":{"name":"STAGE","zones":[],"mode":"Poly","octave":0,"attack":0.01,"decay":0.2,"sustain":0.8,"release":0.3,"cutoff":18000,"portamento":0,"engine":"HD-1 / Samples"},"scale":{"name":"Gleichstufig","cents":[0,0,0,0,0,0,0,0,0,0,0,0],"id":)");
    j.uuid(serial,5);
    j.str(R"(},"media":[],"scenes":[],"registrations":[],"notes":[],"scales":[],"midiBindings":[],"channel":0,"stageLock":false,"followClock":true,"selected":)");
    j.num(selected);j.str(",\"manualBPM\":");j.num(speed);j.str(",\"master\":");j.num(m.master);
    j.str(",\"beatsPerBar\":");j.num(m.num);j.str(",\"beatUnit\":");j.num(m.den);
    j.str(",\"quantized\":");j.str(m.mode?"true":"false");j.str(",\"switchAtEnd\":");j.str(m.mode==2?"true":"false");
    j.str(",\"clips\":[");int count=0;
    for(int i=0;i<4;i++){
        auto&t=m.tracks[i];double dur=double(t.frames())/t.hz;
        if(dur>1800||z.data.size()+4*t.frames()>540000000)return {};
        if(i)j.str(",");
        j.str("{\"id\":");j.uuid(serial,i+1);j.str(",\"name\":");j.title(t.frames()?t.name:L"Platz");
        if(t.frames()){
            char path[]="Assets/Slot1.wav";path[11]=char('1'+i);
            std::vector<int16_t> pcm(t.audio.size());
            for(size_t k=0;k<pcm.size();k++)pcm[k]=int16_t(32767*std::clamp(t.audio[k],-1.f,1.f));
            z.file(path,wave(pcm,t.hz));j.str(",\"asset\":\"");j.str(path+7);j.str("\"");count++;
        }
        j.str(",\"duration\":");j.num(dur);j.str(",\"analysis\":{\"bpm\":");j.num(t.frames()?t.bpm:0);
        j.str(R"(,"firstBeat":0,"confidence":0,"ambiguous":true,"envelope":[],"hop":0.01,"waveform":[)");
        for(size_t x=0;t.frames()&&x<256;x++){
            if(x)j.str(",");float peak=0;
            for(size_t k=x*t.frames()/256;k<(x+1)*t.frames()/256;k++)peak=std::max(peak,std::abs(t.audio[k*2]));
            j.num(std::min(1.f,peak));
        }
        j.str(R"(]},"markers":[],"rootNote":60,"sliceBaseNote":36,"bars":0,"trimStart":0,"trimEnd":0,"tempoConfirmed":true,"semitones":)");
        j.num(int(t.pitch));j.str(",\"cents\":");j.num(100*(t.pitch-int(t.pitch)));
        j.str(",\"volume\":");j.num(t.gain);j.str(",\"loop\":");j.str(t.loop?"true}":"false}");
    }
    if(!count)return {};
    j.str("],\"parts\":[");
    const char names[][10]={"Intro 1","Intro 2","Intro 3","Main A","Main B","Main C","Main D","Fill A","Fill B","Fill C","Fill D","Break","Ending 1","Ending 2","Ending 3"};
    for(int i=0;i<15;i++){
        if(i)j.str(",");
        j.str("{\"name\":\"");j.str(names[i]);j.str("\",\"bars\":");
        int bars=i>=7&&i<=11?1:4,slot=-1;
        for(int k=0;k<4;k++)if(parts[k]==i&&m.tracks[k].frames()){slot=k;break;}
        if(slot>=0){
            auto&t=m.tracks[slot];
            bars=std::clamp(int(st_bar_count(double(t.frames())/t.hz,t.bpm,m.num,m.den)+.5),1,i>=7&&i<=11?1:32);
        }
        j.num(bars);if(slot>=0){j.str(",\"clipID\":");j.uuid(serial,slot+1);}j.str("}");
    }
    j.str("]}");z.file("project.stageproject",j.b);return z.finish();
}
}
namespace live {
// Build standalone sample packages. The KMP reader expects a matching base
// folder for each map. Keep both stereo channels in that arrangement.
inline Blob samplePackage(const Mixer&m,int root,bool korg){
    Archive z;Text sfz,ds;int used=0;uint64_t size=0;
    ds.str("<DecentSampler><groups><group>\n");
    for(auto&t:m.tracks)size+=4*t.frames();
    if(!size||size>450000000)return {};
    STKorgRegion zones[4]{};
    for(int i=0;i<4;i++){
        auto&t=m.tracks[i];if(!t.frames())continue;
        int key=root+i;if(key>127)return {};
        if(korg){
            if(t.frames()<2||t.frames()>64000000)return {};
            auto&r=zones[used];r.top=r.root=uint8_t(key);
            char path[]="STAGE_L/S000.KSF";path[11]=char('0'+i);
            std::memcpy(r.sample,path+8,8);
            for(int ch=0;ch<2;ch++){
                std::vector<int16_t> pcm(t.frames());
                for(size_t j=0;j<t.frames();j++)pcm[j]=int16_t(32767*std::clamp(t.audio[2*j+ch],-1.f,1.f));
                path[6]=ch?'R':'L';
                auto k=encode([&](uint8_t*p,size_t n){return st_korg_ksf(pcm.data(),pcm.size(),t.hz,"STAGE",i,t.loop,0,pcm.size()-1,p,n);});
                if(k.empty())return {};z.file(path,k);
            }
        }else{
            char path[]="Samples/Slot1.wav";path[12]=char('1'+i);
            std::vector<int16_t> pcm(t.audio.size());
            for(size_t j=0;j<pcm.size();j++)pcm[j]=int16_t(32767*std::clamp(t.audio[j],-1.f,1.f));
            z.file(path,wave(pcm,t.hz));
            sfz.str("<region> key=");sfz.num(key);sfz.str(" sample=");sfz.str(path);sfz.str("\n");
            ds.str("<sample rootNote=\"");ds.num(key);ds.str("\" loNote=\"");ds.num(key);ds.str("\" hiNote=\"");ds.num(key);
            ds.str("\" path=\"");ds.str(path);ds.str("\"/>\n");
        }
        used++;
    }
    if(!used)return {};
    if(korg){
        zones[used-1].top=127;
        for(int ch=0;ch<2;ch++){
            auto map=encode([&](uint8_t*p,size_t n){return st_korg_kmp(zones,used,ch?"STAGE-R":"STAGE-L",ch,p,n);});
            if(map.empty())return {};z.file(ch?"STAGE_R.KMP":"STAGE_L.KMP",map);
        }
        Text script;script.str("#Korg Script Version 1.0\r\nSTAGE_L.KMP\r\nSTAGE_R.KMP\r\n");z.file("STAGE.KSC",script.b);
    }else{
        ds.str("</group></groups></DecentSampler>");
        z.file("STAGE.sfz",sfz.b);z.file("STAGE.dspreset",ds.b);
    }
    return z.finish();
}
inline Blob sliceKit(const Track&t,int base,int num,int den){
    if(!t.frames()||t.frames()>64000000)return {};
    auto points=slices(t);
    if(points.size()<3||points.size()-1>size_t(128-base))return {};
    Text map;std::vector<STNote> notes;Archive zip;
    for(size_t i=0;i+1<points.size();i++){
        auto n=points[i+1]-points[i];
        if(!n)return {};
        std::vector<int16_t> pcm(n*2);
        for(size_t j=0;j<n*2;j++)pcm[j]=int16_t(32767*std::clamp(t.audio[points[i]*2+j],-1.f,1.f));
        char path[]="Slices/S000.wav";path[8]=char('0'+i/100);path[9]=char('0'+i/10%10);path[10]=char('0'+i%10);
        zip.file(path,wave(pcm,t.hz));
        map.str("<region> key=");map.num(base+i);map.str(" loop_mode=one_shot sample=");map.str(path);map.str("\n");
        notes.push_back({points[i]*t.bpm/t.hz/60.,n*t.bpm/t.hz/60.,uint8_t(base+i),100,9});
    }
    auto midi=encode([&](uint8_t*p,size_t n){return st_midi_file(notes.data(),notes.size(),t.bpm,num,den,p,n);});
    if(midi.empty())return {};
    zip.file("STAGE.mid",midi);zip.file("STAGE.sfz",map.b);return zip.finish();
}
}
