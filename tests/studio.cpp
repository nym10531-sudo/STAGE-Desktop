#undef NDEBUG
#include "exchange.hpp"
#include <cassert>
#include <cstdio>
using namespace live;
int main(){
    Mixer m;auto&t=m.tracks[0];t.audio.resize(2*115200);
    for(int i=0;i<115200;i++)t.audio[2*i]=t.audio[2*i+1]=float(std::sin(i*.1)*.35);
    auto a=renderWave(t,100);assert(wav(a).frames()==115200);
    assert(ext(L"X.STAGEDESK",L".stagedesk")&&!ext(L"x.wav",L".stagedesk"));
    auto k=ksf(t);assert(st_ksf_wav(k.data(),k.size(),nullptr,0)==44+2*115200);
    auto ks=samplePackage(m,36,true);assert(!Package{ks}.find("STAGE.KSC").empty()&&!Package{ks}.find("STAGE_L/S000.KSF").empty());
    auto sfz=samplePackage(m,36,false);assert(!Package{sfz}.find("STAGE.sfz").empty()&&!Package{sfz}.find("Samples/Slot1.wav").empty());
    auto sf=sf2(m,true,36);assert(sf.size()>230400);
    char err[256]{};assert(st_sf2_presets(sf.data(),sf.size(),nullptr,0,err,sizeof err)==1);
    Pattern p;auto mid=p.file(m,-1);assert(mid.size()>40);
    auto sty=p.file(m,3);STStyInfo si{};
    STStySection sections[16]{};int n=st_yamaha_sty_info(sty.data(),sty.size(),&si,sections,16,nullptr);assert(n>0&&n<=16&&!std::strcmp(sections[n-1].name,"Main A")&&std::abs(sections[n-1].bars-1)<.01);
    int parts[]={3,4,5,6};auto aus=audioStyle(m,parts);
    assert(st_yamaha_aus_sections(aus.data(),aus.size(),nullptr,0)==1);
    std::memcpy(t.name,L"Loop",sizeof(L"Loop"));
    auto archive=ipad(m,100,1234,parts,0);Mixer copy;
    assert(loadProject(archive,copy)&&copy.tracks[0].frames()==115200);
    if(auto f=std::fopen("exchange-test.stage.zip","wb")){fwrite(archive.data(),1,archive.size(),f);fclose(f);}
    assert(slices(t).size()>=2);assert(cut(t,0,115195));assert(alignBars(t,4));
    assert(std::abs(t.bpm-100)<.01);
    puts("AUS, STY, WAV, MIDI, KSF, SF2, slicing, alignment and extensions passed");
}
