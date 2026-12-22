#undef NDEBUG
#include "project.hpp"
#include <cassert>
using namespace live;
int main(){
    std::vector<uint8_t> v(46);
    auto put=[&](int p,unsigned x){for(int i=0;i<4;i++)v[p+i]=uint8_t(x>>(8*i));};
    put(0,0x46464952);put(4,38);put(8,0x45564157);put(12,0x20746d66);put(16,16);
    put(20,65537);put(24,48000);put(28,96000);put(32,16*65536+2);put(36,0x61746164);put(40,2);v[45]=64;
    Mixer m;m.tracks[0]=wav(v);v[45]=192;m.tracks[1]=wav(v);
    m.play(0);m.play(1);m.master=4;
    int16_t s[2];for(int i=0;i<115200;i++){m.render(s,1);assert(s[0]==32767&&s[1]==s[0]);}
    m.render(s,1);assert(s[0]==-32767&&m.current==1);
    m.mode=2;m.play(0);m.render(s,1);assert(m.current==0);
    m.stop();m.render(s,1);assert(!s[0]);v.pop_back();
    assert(!wav(v).frames());
    auto backup=saveSet(m);Mixer restored;
    assert(restoreSet(backup,restored)&&restored.master==4&&restored.tracks[0].audio==m.tracks[0].audio);
    backup[78]^=1;assert(!restoreSet(backup,restored));
    v.push_back(64);
    std::vector<uint8_t> zip;
    auto entry=[&](std::string name,Bytes data){
        auto put=[&](size_t x,int n){for(int i=0;i<n;i++)zip.push_back(uint8_t(x>>(8*i)));};
        put(0x04034b50,4);put(20,2);put(0x800,2);put(0,6);put(st_crc32(data.data(),data.size(),0),4);
        put(data.size(),4);put(data.size(),4);put(name.size(),2);put(0,2);
        zip.insert(zip.end(),name.begin(),name.end());zip.insert(zip.end(),data.begin(),data.end());
    };
    std::string json=R"({"name":"Set A","master":0.8,"beatsPerBar":7,"beatUnit":8,"clips":[{},{"asset":"abc.wav","analysis":{"bpm":117},"volume":0.7,"loop":false},{},{}]})";
    entry("project.stageproject",{(const uint8_t*)json.data(),json.size()});entry("Assets/abc.wav",v);
    assert(loadProject(zip,restored));auto&t=restored.tracks[1];
    assert(restored.master==.8&&restored.bar()==3.5&&t.bpm==117&&std::abs(t.gain-.7)<1e-8&&!t.loop&&t.frames()==1);
    restored.master=1.5;zip.back()^=1;
    assert(!loadProject(zip,restored)&&restored.master==1.5);
    for(size_t n=0;n<zip.size();n++)assert(!loadProject(Bytes(zip).first(n),restored));
    m.stop();m.quarter=1;m.next=1;m.due=4;
    for(int i=0;i<86400;i++){m.render(s,1);assert(s[0]==0);}
    m.render(s,1);assert(m.current==1&&s[0]<0);
    Mixer tones;
    auto& tone=tones.tracks[0];tone.audio.resize(96000);
    for(int i=0;i<48000;i++)tone.audio[2*i]=tone.audio[2*i+1]=float(.5*std::sin(6.283185307*440*i/48000.));
    tones.bpm=120;tones.play(0);
    for(int shift:{0,12,-12}){
        tone.pitch=shift;tones.stop();tones.play(0);
        int changes=0,prev=0;
        for(int i=0;i<48000;++i){
            tones.render(s,1);if(prev<=0&&s[0]>0)changes++;prev=s[0];
        }
        assert(std::abs(changes-440*std::pow(2.,shift/12.))<8);
        assert(std::abs(tones.quarter-2)<1e-8);
    }
}
