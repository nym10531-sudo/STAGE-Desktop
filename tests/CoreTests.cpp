#undef NDEBUG
#include <filesystem>
#include <cstring>
#include "StageCore.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <zlib.h>
namespace stemtest {
// Minimal TensorFlow tensor-bundle writer (LevelDB table, uncompressed).
void put_varint(std::string &o, uint64_t v){while(v>=0x80){o+=char((v&0x7f)|0x80);v>>=7;}o+=char(v);}
struct Tensor{std::string name;std::vector<int64_t> shape;std::vector<float> data;};
std::string entry(const Tensor&t,uint64_t offset){
    std::string e;e+=char(0x08);put_varint(e,1);
    std::string shape;for(auto d:t.shape){std::string dim;dim+=char(0x08);put_varint(dim,uint64_t(d));shape+=char(0x12);put_varint(shape,dim.size());shape+=dim;}
    e+=char(0x12);put_varint(e,shape.size());e+=shape;
    e+=char(0x20);put_varint(e,offset);e+=char(0x28);put_varint(e,t.data.size()*4);return e;
}
std::string block(const std::vector<std::pair<std::string,std::string>>&kv){
    std::string b;for(auto&p:kv){put_varint(b,0);put_varint(b,p.first.size());put_varint(b,p.second.size());b+=p.first;b+=p.second;}
    uint32_t zero=0,one=1;b.append(reinterpret_cast<char*>(&zero),4);b.append(reinterpret_cast<char*>(&one),4);return b;
}
void write_bundle(const std::string&index,const std::string&data,const std::vector<Tensor>&ts){
    std::vector<std::pair<std::string,std::string>> kv{{"",""}};std::string raw;
    for(auto&t:ts){kv.push_back({t.name,entry(t,raw.size())});raw.append(reinterpret_cast<const char*>(t.data.data()),t.data.size()*4);}
    std::string file;const std::string trailer(5,'\0');
    std::string d=block(kv);uint64_t doff=file.size(),dsz=d.size();file+=d+trailer;
    std::string m=block({});uint64_t moff=file.size(),msz=m.size();file+=m+trailer;
    std::string h;put_varint(h,doff);put_varint(h,dsz);
    std::string ib=block({{kv.back().first,h}});uint64_t ioff=file.size(),isz=ib.size();file+=ib+trailer;
    std::string foot;put_varint(foot,moff);put_varint(foot,msz);put_varint(foot,ioff);put_varint(foot,isz);foot.resize(40,'\0');
    uint64_t magic=0xdb4775248b80fb57ULL;foot.append(reinterpret_cast<char*>(&magic),8);file+=foot;
    FILE*f=std::fopen(index.c_str(),"wb");std::fwrite(file.data(),1,file.size(),f);std::fclose(f);
    f=std::fopen(data.c_str(),"wb");std::fwrite(raw.data(),1,raw.size(),f);std::fclose(f);
}
std::string idx(const char*b,int i){return i==0?std::string(b):std::string(b)+"_"+std::to_string(i);}
std::vector<Tensor> tiny_model(unsigned seed,bool broken){
    std::vector<Tensor> ts;unsigned state=seed;
    auto rnd=[&](size_t n,float scale){std::vector<float> v(n);for(auto&x:v){state=state*1103515245u+12345u;x=(float((state>>8)&0xffff)/65535.0f-0.5f)*scale;}return v;};
    auto add=[&](std::string n,std::vector<int64_t> s,float scale,float base=0){size_t c=1;for(auto d:s)c*=size_t(d);auto v=rnd(c,scale);for(auto&x:v)x+=base;ts.push_back({n,s,v});};
    const int f[6]={2,3,2,3,2,2};
    for(int st=0;st<4;++st){
        int cin=2;
        for(int i=0;i<6;++i){add(idx("conv2d",st*7+i)+"/kernel",{5,5,cin,f[i]},0.3f);add(idx("conv2d",st*7+i)+"/bias",{f[i]},0.1f);cin=f[i];}
        add(idx("conv2d",st*7+6)+"/kernel",{4,4,1,(broken&&st==3)?3:2},0.5f);add(idx("conv2d",st*7+6)+"/bias",{2},0.5f);
        const int outs[6]={f[4],f[3],f[2],f[1],f[0],1};int in=f[5];
        for(int i=0;i<6;++i){add(idx("conv2d_transpose",st*6+i)+"/kernel",{5,5,outs[i],in},0.3f);add(idx("conv2d_transpose",st*6+i)+"/bias",{outs[i]},0.1f);in=outs[i]*2;}
        const int ch[12]={f[0],f[1],f[2],f[3],f[4],f[5],f[4],f[3],f[2],f[1],f[0],1};
        for(int i=0;i<12;++i){std::string n=idx("batch_normalization",st*12+i);
            add(n+"/gamma",{ch[i]},0.2f,1);add(n+"/beta",{ch[i]},0.2f);add(n+"/moving_mean",{ch[i]},0.2f);add(n+"/moving_variance",{ch[i]},0.2f,1);}
    }
    return ts;
}
void tar_add(gzFile gz,const std::string&name,const std::string&content){
    char h[512]={0};std::snprintf(h,100,"%s",name.c_str());std::snprintf(h+100,8,"0000644");
    std::snprintf(h+124,12,"%011llo",(unsigned long long)content.size());h[156]='0';std::memcpy(h+257,"ustar",5);
    std::memset(h+148,' ',8);unsigned sum=0;for(int i=0;i<512;++i)sum+=(unsigned char)h[i];std::snprintf(h+148,8,"%06o",sum);
    gzwrite(gz,h,512);gzwrite(gz,content.data(),unsigned(content.size()));
    std::string pad((512-content.size()%512)%512,'\0');if(!pad.empty())gzwrite(gz,pad.data(),unsigned(pad.size()));
}
std::string slurp(const std::string&p){std::string s;FILE*f=std::fopen(p.c_str(),"rb");if(!f)return s;char b[4096];size_t n;while((n=std::fread(b,1,sizeof b,f))>0)s.append(b,n);std::fclose(f);return s;}
void run(){
    const std::string dir=std::filesystem::temp_directory_path().string()+"/stage-stems-test";
    std::remove((dir+"/model.index").c_str());std::remove((dir+"/model.data-00000-of-00001").c_str());
    std::filesystem::create_directories(dir+"/src");std::filesystem::create_directories(dir+"/out");
    write_bundle(dir+"/src/model.index",dir+"/src/model.data-00000-of-00001",tiny_model(7,false));
    // install from a gzip tar that also holds AppleDouble and unrelated files
    gzFile gz=gzopen((dir+"/4stems.tar.gz").c_str(),"wb");
    tar_add(gz,"./._model.index","junk");tar_add(gz,"./checkpoint","model_checkpoint_path: \"model\"");
    tar_add(gz,"./model.index",slurp(dir+"/src/model.index"));tar_add(gz,"./model.data-00000-of-00001",slurp(dir+"/src/model.data-00000-of-00001"));
    char end[1024]={0};gzwrite(gz,end,1024);gzclose(gz);
    assert(st_stems_install((dir+"/4stems.tar.gz").c_str(),(dir+"/out").c_str())==1);
    assert(slurp(dir+"/out/model.index")==slurp(dir+"/src/model.index"));
    assert(slurp(dir+"/out/model.data-00000-of-00001")==slurp(dir+"/src/model.data-00000-of-00001"));
    assert(st_stems_install((dir+"/src/model.index").c_str(),(dir+"/out").c_str())==0);
    StageStems*s=st_stems_open((dir+"/out/model.index").c_str(),(dir+"/out/model.data-00000-of-00001").c_str());
    assert(s);
    // sum of the four stems must give back the mix in mode 1
    const uint64_t frames=40000;std::vector<float> L(frames),R(frames);
    for(uint64_t i=0;i<frames;++i){L[i]=float(0.4*std::sin(i*0.031)+0.2*std::sin(i*0.37));R[i]=float(0.3*std::sin(i*0.05)+((i/700)%2?0.1:-0.1));}
    for(int mode:{1,0}){
        const int segs=st_stems_begin(s,frames,256,64,64,mode);
        assert(segs==int(((frames+256+63)/64+63)/64));
        const uint64_t cap=st_stems_output_capacity(s);
        std::vector<std::vector<float>> o(8,std::vector<float>(cap));float*op[8];for(int k=0;k<8;++k)op[k]=o[k].data();
        std::vector<double> sum(2*frames,0);uint64_t written=0;
        assert(st_stems_process(s,1,L.data(),R.data(),op,cap,&written)==-1);
        for(int k=0;k<segs;++k){
            int64_t start;uint64_t count;st_stems_input_window(s,k,&start,&count);
            std::vector<float> a(count,0),b(count,0);
            for(uint64_t i=0;i<count;++i){int64_t p=start+int64_t(i);if(p>=0&&uint64_t(p)<frames){a[i]=L[size_t(p)];b[i]=R[size_t(p)];}}
            uint64_t at=0;const int64_t n=st_stems_process(s,k,a.data(),b.data(),op,cap,&at);
            assert(n>=0&&at==written);
            for(int q=0;q<8;++q)for(int64_t i=0;i<n;++i){assert(std::isfinite(o[q][size_t(i)]));sum[size_t(q%2)*frames+at+uint64_t(i)]+=o[q][size_t(i)];}
            written+=uint64_t(n);
        }
        assert(written==frames);
        double err=0,ref=0;
        for(uint64_t i=0;i<frames;++i){err+=std::pow(sum[i]-L[i],2)+std::pow(sum[frames+i]-R[i],2);ref+=double(L[i])*L[i]+double(R[i])*R[i];}
        if(mode==1)assert(err/ref<1e-8);else assert(err/ref<0.5);
    }
    assert(st_stems_begin(s,frames,250,64,64,1)==0&&st_stems_begin(s,frames,256,64,192,1)==0&&st_stems_begin(s,0,256,64,64,1)==0);
    st_stems_close(s);
    write_bundle(dir+"/src/model.index",dir+"/src/model.data-00000-of-00001",tiny_model(7,true));
    assert(!st_stems_open((dir+"/src/model.index").c_str(),(dir+"/src/model.data-00000-of-00001").c_str()));
    assert(!st_stems_open((dir+"/src/model.data-00000-of-00001").c_str(),(dir+"/src/model.index").c_str()));
}
}
int main(){
    // Full matrix from the iPad grid editor, including dotted subdivisions
    // that do not evenly divide the final bar of an odd meter.
    for(int num=1;num<=16;++num)for(int den:{1,2,4,8,16,32}){
        const double bar=4.0*num/den;
        int bars=std::max(1,int(std::nearbyint(16.0/bar)));
        if(bar*bars*100!=std::floor(bar*bars*100))++bars;
        const double beats=bar*bars;
        std::vector<float> envelope(size_t(beats*100),0);
        for(size_t k=0;k<envelope.size();k+=100)envelope[k]=1;
        std::vector<double> steps{0.0,bar};
        for(int d:{1,2,4,8,16,32,64})for(double factor:{1.,2./3.,1.5})
            steps.push_back(4.*factor/d);
        for(auto step:steps){
            STLiveGrid grid{};
            STWarpPoint points[513]{};
            const auto count=st_live_grid(envelope.data(),envelope.size(),.005,beats*.5,120,
                num,den,step,bars,1,points,513,&grid);
            assert(count>=2 && grid.bars==bars && std::abs(grid.bpm-120)<.00001);
            assert(points[0].seconds==0 && std::abs(points[count-1].quarter-beats)<.00001);
            for(size_t k=1;k<count;k++){
                assert(points[k].seconds>points[k-1].seconds);
                assert(points[k].quarter>points[k-1].quarter);
            }
        }
    }
    const uint8_t crcText[]={'1','2','3','4','5','6','7','8','9'};
    assert(st_crc32(crcText,9,0)==0xcbf43926);
    assert(st_crc32(crcText+4,5,st_crc32(crcText,4,0))==0xcbf43926);
    assert(st_crc32(nullptr,0,123)==123);
    int root=0,velocity=0;
    assert(st_name_hint("Piano_C4_v100.wav",&root,&velocity)==3 && root==60 && velocity==100);
    assert(st_name_hint("Bass_F#2_vel64.wav",&root,&velocity)==3 && root==42 && velocity==64);
    assert(st_name_hint("Trumpet_Bb3_v127.wav",&root,&velocity)==3 && root==58 && velocity==127);
    assert(st_name_hint("pad_note127_v1.wav",&root,&velocity)==3 && root==127 && velocity==1);
    assert(st_name_hint("voice_C-1.wav",&root,&velocity)==1 && root==0);
    assert(st_name_hint("pad_note999_v999.wav",&root,&velocity)==0);
    assert(st_name_hint("ordinary-sample.wav",&root,&velocity)==0);
    int anchors[]={36,60,84};int lo=0,hi=0;
    assert(st_zone_bounds(anchors,3,36,0,127,&lo,&hi)&&lo==0&&hi==48);
    assert(st_zone_bounds(anchors,3,60,0,127,&lo,&hi)&&lo==49&&hi==72);
    assert(st_zone_bounds(anchors,3,84,0,127,&lo,&hi)&&lo==73&&hi==127);
    int duplicates[]={60,60};assert(!st_zone_bounds(duplicates,2,60,0,127,&lo,&hi));
    assert(!st_zone_bounds(anchors,3,50,0,127,&lo,&hi));
    int velocities[]={64,100,127},plannedNotes[128]={},plannedVel[128]={};
    assert(st_sample_plan(48,72,12,velocities,3,plannedNotes,plannedVel,128)==9);
    assert(plannedNotes[0]==48&&plannedNotes[2]==72&&plannedVel[0]==64&&plannedVel[8]==127);
    assert(!st_sample_plan(0,127,1,velocities,3,nullptr,nullptr,0));
    assert(!st_sample_plan(48,72,0,velocities,3,nullptr,nullptr,0));
    assert(!st_sample_plan(72,48,1,velocities,3,nullptr,nullptr,0));
    int16_t korgPCM[4]={-32768,0,32767,1024};
    const auto ksfSize=st_korg_ksf(korgPCM,4,44100,"Test",1,1,1,3,nullptr,0);
    assert(ksfSize>80);
    std::vector<uint8_t> ksf(ksfSize);
    assert(st_korg_ksf(korgPCM,4,44100,"Test",1,1,1,3,ksf.data(),ksf.size())==ksfSize);
    assert(ksf[0]=='S'&&ksf[3]=='1'&&ksf[7]==32&&ksf[36]==0&&ksf[39]==3);
    assert(!st_korg_ksf(korgPCM,4,44100,"Test",1,1,1,4,nullptr,0));
    STKorgRegion korgRegion{};korgRegion.root=60;korgRegion.top=127;
    std::memcpy(korgRegion.sample,"SAMPLE.KSF",10);
    const auto kmpSize=st_korg_kmp(&korgRegion,1,"Map",1,nullptr,0);
    assert(kmpSize>40);
    korgRegion.top=126;assert(!st_korg_kmp(&korgRegion,1,"Map",1,nullptr,0));
    {
        STSfzRegion parsed[2]{};double pans[2]={17,19};char error[256]{};
        assert(st_sfz_parse_pan("<region> sample=a.wav pan=-50 ampeg_attack=0.25 <region> sample=b.wav pan=75 ampeg_attack=0.125",parsed,pans,2,error,sizeof(error))==2);
        assert(pans[0]==-0.5&&pans[1]==0.75&&parsed[0].attack==0.25&&parsed[1].attack==0.125);
        pans[0]=17;pans[1]=19;
        assert(st_sfz_parse_pan("<region> sample=a.wav pan=101",parsed,pans,2,error,sizeof(error))==0);
        assert(pans[0]==17&&pans[1]==19);
        assert(st_sfz_parse_pan("<region> sample=a.wav pan=0 <region> sample=b.wav pan=100",parsed,pans,1,error,sizeof(error))==0);
        assert(pans[0]==17&&pans[1]==19);
    }
    STSfzRegion regions[3];char sfzError[256];
    const char*sfz="// sample instrument\n<global> ampeg_release=0.4 <group> lovel=1 hivel=80 <region> sample=\"Piano C4.wav\" key=C4 <region> sample=Piano_G4.wav lokey=65 hikey=127 pitch_keycenter=G4 tune=-12";
    assert(st_sfz_parse(sfz,regions,3,sfzError,256)==2);
    assert(regions[0].root==60&&regions[0].low==60&&regions[0].high==60&&regions[0].velocity_high==80&&std::abs(regions[0].release-.4)<1e-8);
    assert(regions[1].root==67&&regions[1].low==65&&regions[1].high==127&&regions[1].tune==-12);
    assert(!st_sfz_parse("<region> sample=a.wav loop_mode=loop_sustain",regions,3,sfzError,256));
    assert(st_sfz_parse("<group> loop_mode=loop_continuous loop_start=2205 loop_end=44099 <region> sample=a.wav",regions,3,sfzError,256)==1);
    assert(regions[0].continuous_loop==1&&regions[0].loop_start==2205&&regions[0].loop_end==44099);
    for(const char*bad:{"loop_mode=loop_continuous", "loop_mode=loop_continuous loop_start=0 loop_end=0", "loop_mode=loop_continuous loop_start=-1 loop_end=22050", "loop_mode=loop_continuous loop_start=0.5 loop_end=22050", "loop_mode=loop_continuous loop_start=0 loop_end=4294967296", "loop_start=0 loop_end=22050"}){
        auto text=std::string("<region> sample=a.wav ")+bad;
        assert(!st_sfz_parse(text.c_str(),regions,3,sfzError,256));
    }
    assert(!st_sfz_parse("<region> sample=a.wav lokey=80 hikey=20",regions,3,sfzError,256));
    assert(!st_sfz_parse("<region> sample=a.wav unknown=5",regions,3,sfzError,256));
    assert(!st_sfz_parse("<region> sample=\"bad path",regions,3,sfzError,256));
    assert(st_sfz_parse("<group> transpose=12 <region> sample=a.wav tune=-25",regions,3,sfzError,256)==1 && regions[0].tune==1175);
    assert(st_sfz_parse("<group> transpose=12 <region> sample=a.wav transpose=-12 tune=25",regions,3,sfzError,256)==1 && regions[0].tune==-1175);
    assert(!st_sfz_parse("<region> sample=a.wav transpose=1.5",regions,3,sfzError,256));
    assert(!st_sfz_parse("<region> sample=a.wav transpose=128",regions,3,sfzError,256));
    assert(!st_sfz_parse("<region> sample=a.wav transpose=24 tune=1",regions,3,sfzError,256));
    std::vector<int16_t> sfPCM(128+46,0);sfPCM[10]=1234;
    STSoundFontSample sfSample{};sfSample.end=128;sfSample.rate=44100;sfSample.root=60;sfSample.type=1;
    STSoundFontZone sfZone{};sfZone.low=36;sfZone.high=84;sfZone.velocity_low=1;sfZone.velocity_high=127;
    sfZone.root=60;sfZone.level=1;sfZone.sustain=1;sfZone.cutoff=18000;
    auto sfSize=st_sf2_file(sfPCM.data(),sfPCM.size(),&sfSample,1,&sfZone,1,"STAGE",nullptr,0);
    assert(sfSize>sfPCM.size()*2);
    std::vector<uint8_t> sfData(sfSize);
    assert(st_sf2_file(sfPCM.data(),sfPCM.size(),&sfSample,1,&sfZone,1,"STAGE",sfData.data(),sfData.size())==sfSize);
    assert(sfData[0]=='R'&&sfData[8]=='s'&&sfData[11]=='k');
    uint8_t shortSF[2]={17,19};
    assert(st_sf2_file(sfPCM.data(),sfPCM.size(),&sfSample,1,&sfZone,1,"STAGE",shortSF,2)==sfSize && shortSF[0]==17 && shortSF[1]==19);
    sfPCM[128]=1;assert(!st_sf2_file(sfPCM.data(),sfPCM.size(),&sfSample,1,&sfZone,1,"STAGE",nullptr,0));sfPCM[128]=0;
    sfZone.tune_cents=std::numeric_limits<double>::quiet_NaN();
    assert(!st_sf2_file(sfPCM.data(),sfPCM.size(),&sfSample,1,&sfZone,1,"STAGE",nullptr,0));
    STAnalysis a{};
    std::vector<float> silence(2000,0);
    assert(!st_analyze(silence.data(),silence.size(),.005,&a));
    assert(!st_analyze(nullptr,2000,.005,&a));
    assert(!st_analyze(silence.data(),silence.size(),0,&a));
    assert(a.bpm==0);
    std::vector<float>steady(3200,.5f),oneHit(3200,0);
    oneHit[0]=1;
    assert(!st_analyze(steady.data(),steady.size(),.005,&a) && a.bpm==0);
    assert(!st_analyze(oneHit.data(),oneHit.size(),.005,&a) && a.bpm==0);
    // Repeated busy motifs are not evidence that the whole phrase is one beat.
    // All individual intervals are shorter than the supported beat range.
    std::vector<float> phrase(1600,0);
    for(size_t bar=0;bar<4;++bar)for(size_t offset:{0,17,40,59,86,118,147,178,209,234,258,283,310,337,362,384})
        phrase[bar*400+offset]=1;
    assert(!st_analyze(phrase.data(),phrase.size(),.005,&a) && a.bpm==0);
    // Repeated accented notes, with weak attacks between them. The full
    // phrase is a poor tempo, but one subdivision has direct support.
    for (double bpm:{75.,90.,96.,100.,120.,125.,144.,150.,180.}) {
        const double pulse=12000./bpm;
        std::vector<float> riff(size_t(std::llround(16*pulse)),0);
        for(int bar=0;bar<4;++bar) for(double beat:{0.,1.5,2.25,3.25}) {
            const auto idx=size_t(std::llround((bar*4+beat)*pulse));
            riff[idx]=1;riff[idx+14]=.33f;
        }
        assert(st_analyze(riff.data(),riff.size(),.005,&a));
        assert(std::abs(a.bpm-bpm)<.3 && a.ambiguous && a.confidence<.5);
    }
    for (double duration:{2.,2.5,4.,8.,16.}) {
        for(double bpm:{50.,59.,72.,90.,120.,150.,174.,210.,240.,300.}) {
            std::vector<float>x(size_t(std::llround(duration/.005)),0);
            int attacks=0;
            for(double t=.25;t<duration;t+=60/bpm) {
                auto index=size_t(std::llround(t/.005));
                if(index<x.size()){x[index]=1;++attacks;}
            }
            auto valid=st_analyze(x.data(),x.size(),.005,&a);
            if(attacks>=3) {
                if(!valid || std::abs(a.bpm-bpm)>=1.2) {
                    std::cerr<<"Tempo regression: "<<bpm<<" BPM, "<<duration<<" seconds -> "<<a.bpm<<"\n";
                    assert(false);
                }
            } else assert(!valid && a.bpm==0);
        }
    }
    assert(std::abs(st_bar_count(12,120,3,4)-8)<1e-8);
    assert(std::abs(st_bar_count(12,120,4,4)-6)<1e-8);
    assert(std::abs(st_bar_count(12,120,6,8)-8)<1e-8);
    assert(st_bar_count(12,0,4,4)<0);
    assert(st_bar_count(-1,120,4,4)<0);
    assert(st_bar_count(12,120,4,3)<0);
    double invalidSlice[2]={-1,-1};
    std::vector<float> invalidEnvelope(100,0);invalidEnvelope[1]=std::numeric_limits<float>::quiet_NaN();
    assert(!st_slices(invalidEnvelope.data(),invalidEnvelope.size(),.005,.5,invalidSlice,2));
    assert(invalidSlice[0]==-1 && invalidSlice[1]==-1);
    std::vector<float> fastHits(200,0);
    for(size_t i=10;i<190;i+=5)fastHits[i]=1;
    double fastMarkers[64];
    assert(st_slices(fastHits.data(),fastHits.size(),.005,1,fastMarkers,64)>30);
    for(double bpm:{72.,90.,120.,150.,174.}){
        std::vector<float>x(12000,0);
        double period=60/bpm;
        for(double t=.25;t<60;t+=period)x[size_t(std::llround(t/.005))]=1;
        assert(st_analyze(x.data(),x.size(),.005,&a));
        assert(std::abs(a.bpm-bpm)<1.2);
        assert(std::abs(a.bpm-bpm)<.02); // long-window tempo refinement
        assert(std::abs(a.first_beat_seconds-.25)<.011);
        double markers[256];auto n=st_slices(x.data(),x.size(),.005,.5,markers,256);
        assert(n>50 && n<200);
        assert(std::abs(markers[0]-.25)<.01);
        for(size_t i=1;i<n;++i)assert(markers[i]>markers[i-1]);
        double bounded[2]={-9,-9};
        assert(st_slices(x.data(),x.size(),.005,.5,bounded,1)==1);
        assert(bounded[1]==-9);
    }
    for(double skew:{-0.0002,0.0002}){
        double actual=0;
        for(int i=1;i<=72000;++i){
            double expected=(i-1)*.05;
            const double rate=st_sync_rate(1,expected,actual);
            assert(rate>=.99&&rate<=1.01);
            actual+=.05*rate*(1+skew);
        }
        assert(std::abs(actual-3600)<.003);
    }
    assert(st_sync_rate(1,1,1)==1);
    assert(st_sync_rate(1,2,1)==0);
    assert(st_sync_rate(0,0,0)==0);
    // The limit is in wall time. It must still stop real jumps in either direction.
    for (double base : {0.5, 1., 2.}) {
        assert(st_sync_rate(base,base*.250,0)>0);
        assert(st_sync_rate(base,0,base*.250)>0);
        assert(st_sync_rate(base,base*.251,0)==0);
        assert(st_sync_rate(base,0,base*.251)==0);
    }
    // A Start resets the tempo estimate. A tap during clock acquisition must
    // never schedule the first downbeat from the previous style's tempo.
    for (double oldBPM : {90.,120.,160.}) for (double newBPM : {60.,120.,180.}) {
        auto clock=st_clock_create();
        st_clock_byte(clock,0xFA,1);
        for(int i=0;i<80;i++)st_clock_byte(clock,0xF8,1+i*2.5/oldBPM);
        assert(std::abs(st_clock_bpm(clock)-oldBPM)<1e-8);
        st_clock_byte(clock,0xFC,8);
        st_clock_byte(clock,0xFA,10);
        // Six intervals give a first tempo (Build 62, was twelve).
        for(int i=0;i<6;i++){
            const double now=10+i*2.5/newBPM;
            st_clock_byte(clock,0xF8,now);
            assert(!st_clock_fresh(clock,now));
            assert(st_clock_next_bar(clock,now,4)<0);
            assert(st_clock_ticks(clock)==i);
        }
        const double ready=10+6*2.5/newBPM;
        assert(std::abs(st_clock_start_host(clock)-10)<1e-12); // beat 1 = first pulse after Start
        st_clock_byte(clock,0xF8,ready);
        assert(st_clock_fresh(clock,ready));
        assert(std::abs(st_clock_bpm(clock)-newBPM)<1e-8);
        const double launch=st_clock_next_bar(clock,ready,4);
        assert(std::abs(launch-(10+4*60/newBPM))<1e-8);
        const double anchor=st_clock_quarter_position(clock,ready)+(launch-ready)*newBPM/60;
        for(int i=7;i<=98;i++)st_clock_byte(clock,0xF8,10+i*2.5/newBPM);
        const double at=10+98*2.5/newBPM,base=newBPM/120;
        const double elapsed=(st_clock_quarter_position(clock,at)-anchor)*60/120;
        assert(std::abs(st_sync_rate(base,elapsed,(at-launch)*base)-base)<1e-8);
        st_clock_destroy(clock);
    }
    {
        // Malformed files (Build 66): a Kronos PCG with short HD-1 records must
        // not be read past its records; deeply nested CSEG in a style must not
        // exhaust the stack.
        auto put=[](uint8_t*q,uint32_t v){q[0]=uint8_t(v>>24);q[1]=uint8_t(v>>16);q[2]=uint8_t(v>>8);q[3]=uint8_t(v);};
        const uint32_t each=2600,count=128;
        const size_t content=12+size_t(count)*each,n=16+12+12+content;
        std::vector<uint8_t> pcg(n,0);
        std::memcpy(pcg.data(),"KORG",4);pcg[4]=0x68;
        std::memcpy(pcg.data()+16,"PCG1",4);put(pcg.data()+20,uint32_t(n-28));
        std::memcpy(pcg.data()+28,"PBK1",4);put(pcg.data()+32,uint32_t(content));
        uint8_t*c=pcg.data()+40;put(c,count);put(c+4,each);put(c+8,0);
        for(size_t r=0;r<count;++r){std::memcpy(c+12+r*each,"Prog",4);c[12+r*each+2558]=0;}
        std::vector<STKxEntry> entries(128);
        assert(st_kx_list(pcg.data(),pcg.size(),0,0,entries.data(),entries.size())==128);
        const int depth=100000;
        std::vector<uint8_t> sty={'M','T','h','d',0,0,0,6,0,0,0,1,1,0xe0,'M','T','r','k',0,0,0,4,0,0xff,0x2f,0};
        const size_t at=sty.size(),total=8+size_t(depth)*8;
        sty.resize(at+total);
        uint8_t*q=sty.data()+at;std::memcpy(q,"CASM",4);put(q+4,uint32_t(total-8));
        for(int d=0;d<depth;++d){uint8_t*e=q+8+size_t(d)*8;std::memcpy(e,"CSEG",4);put(e+4,uint32_t(total-16-size_t(d)*8));}
        STStyInfo styInfo{};
        (void)st_yamaha_sty_info(sty.data(),sty.size(),&styInfo,nullptr,0,nullptr);
    }
    {
        // Heavy USB jitter (2 ms, delays only) must not fake tempo steps (Build 66):
        // before, short windows produced spikes of 9-17 BPM.
        auto c=st_clock_create();st_clock_byte(c,0xFA,1);
        uint64_t seed=12345;
        auto gauss=[&]{
            auto u=[&]{seed=seed*6364136223846793005ULL+1442695040888963407ULL;return (double((seed>>11)&((1ULL<<53)-1))+.5)/double(1ULL<<53);};
            const double u1=u(),u2=u();return std::sqrt(-2*std::log(u1))*std::cos(6.283185307179586*u2);
        };
        double last=0,worst=0;
        for(int i=0;i<2400;++i){
            double when=1+i*2.5/105+std::abs(gauss())*.002;
            when=std::max(when,last);last=when;
            st_clock_byte(c,0xF8,when);
            if(i>200)worst=std::max(worst,std::abs(st_clock_bpm(c)-105));
        }
        assert(worst<1.0);
        st_clock_destroy(c);
        // The spread is learned from the first beats on, also with bundled
        // pulses: a step test that fires early on must not leave a short window.
        for(double bpm:{90.,105.,128.})for(uint64_t start:{7ULL,99ULL,2024ULL,31337ULL}){
            seed=start;
            std::vector<double> when(1200);
            for(size_t i=0;i<when.size();++i)when[i]=1+double(i)*2.5/bpm+std::abs(gauss())*.002;
            for(size_t i=5;i+1<when.size();i+=17)when[i]=when[i+1];
            for(size_t i=1;i<when.size();++i)when[i]=std::max(when[i],when[i-1]);
            auto k=st_clock_create();st_clock_byte(k,0xFA,.99);
            double bad=0;
            for(size_t i=0;i<when.size();++i){
                st_clock_byte(k,0xF8,when[i]);
                if(i>50)bad=std::max(bad,std::abs(st_clock_bpm(k)-bpm));
            }
            assert(bad<1.0);
            st_clock_destroy(k);
        }
    }
    {
        // Beat 1 is marked only for a start from the top (Build 66): Stop clears it,
        // Continue from a song position never claims beat 1, position 0 does.
        auto c=st_clock_create();
        st_clock_byte(c,0xFA,1);st_clock_byte(c,0xF8,1.0);st_clock_byte(c,0xF8,1.02);
        assert(std::abs(st_clock_start_host(c)-1.0)<1e-12);
        st_clock_byte(c,0xFC,2);assert(st_clock_start_host(c)<0);
        st_clock_byte(c,0xFB,3);st_clock_byte(c,0xF8,3.0);assert(st_clock_start_host(c)<0);
        st_clock_byte(c,0xFC,4);
        st_clock_byte(c,0xF2,4);st_clock_byte(c,0x10,4);st_clock_byte(c,0x00,4); // 16 sixteenths
        st_clock_byte(c,0xFB,5);st_clock_byte(c,0xF8,5.0);st_clock_byte(c,0xF8,5.02);
        assert(st_clock_start_host(c)<0);
        st_clock_byte(c,0xFC,6);
        st_clock_byte(c,0xF2,6);st_clock_byte(c,0x00,6);st_clock_byte(c,0x00,6);
        st_clock_byte(c,0xFB,7);st_clock_byte(c,0xF8,7.0);
        assert(std::abs(st_clock_start_host(c)-7.0)<1e-12);
        st_clock_destroy(c);
    }
    {
        // Build 69: a long clock gap forgets beat 1 of the old Start (no launch in a stale phase);
        // a short dropout keeps it, and a new Start sets it again.
        auto c=st_clock_create();
        st_clock_byte(c,0xFA,1);for(int i=0;i<24;++i)st_clock_byte(c,0xF8,1.0+i*0.02);
        assert(std::abs(st_clock_start_host(c)-1.0)<1e-12);
        st_clock_byte(c,0xF8,1.46+0.3);assert(std::abs(st_clock_start_host(c)-1.0)<1e-12); // short dropout
        st_clock_byte(c,0xF8,1.76+2.0);                                                       // long gap
        assert(st_clock_start_host(c)<0);assert(st_clock_position_known(c)==0);
        for(int i=1;i<24;++i)st_clock_byte(c,0xF8,3.76+i*0.02);
        assert(st_clock_start_host(c)<0);
        st_clock_byte(c,0xFA,5);st_clock_byte(c,0xF8,5.0);
        assert(std::abs(st_clock_start_host(c)-5.0)<1e-12);assert(st_clock_position_known(c)==1);
        st_clock_destroy(c);
    }
    {
        // USB packets can carry two clock pulses with one timestamp: both count.
        auto bundled=st_clock_create();st_clock_byte(bundled,0xFA,1.0);
        const double pulse=2.5/105;
        for(int i=0;i<1200;++i){
            const double when=1.0+(i%20==18 ? (i+1):i)*pulse;
            st_clock_byte(bundled,0xF8,when);
        }
        assert(std::abs(st_clock_bpm(bundled)-105)<.02);
        st_clock_destroy(bundled);
    }
    {
        // Time-Slice placement: clicks played unevenly land exactly on the 1/16 grid.
        const double rate=44100,bpm=100,step=60/bpm/4;
        const double played[]={0.0,0.158,0.297,0.461,0.596,0.762,0.893,1.061};
        std::vector<float> in(size_t(rate*1.4),0.f);
        for(double t:played){const size_t at=size_t(std::lround(t*rate));for(size_t k=0;k<200;++k)in[at+k]+=float(std::exp(-double(k)/40.)*((k%2)?1:-1));}
        double onsets[8];for(int i=0;i<8;++i)onsets[i]=played[i]+.004;
        assert(st_refine_onsets(in.data(),in.size(),rate,onsets,8,.010)==8);
        for(int i=0;i<8;++i)assert(std::abs(onsets[i]-played[i])<.0006);
        const STWarpPoint map[2]={{0,0},{1.2,2}}; // played at about 100 BPM
        double src[16],dst[16];
        const size_t n=st_slice_targets(map,2,onsets+1,7,.25,.05,bpm,src,dst,16);
        assert(n==8);
        for(size_t i=0;i<n;++i)assert(std::abs(dst[i]-double(i)*step)<1e-9);
        std::vector<float> out(size_t(rate*1.2),0.f);
        assert(st_slice_place(in.data(),in.size(),rate,src,dst,n,1.2,1.2,out.data(),out.size())==0);
        for(size_t i=1;i<n;++i){
            const size_t at=size_t(std::lround(dst[i]*rate));
            float peak=0;for(size_t k=at-15;k<=at+15;++k)peak=std::max(peak,std::abs(out[k]));
            assert(peak>.9f);                              // attack untouched, on the grid (±0.35 ms)
            assert(std::abs(out[at-60])<.02f);             // nothing early
        }
    }
    auto c=st_clock_create();
    for(int i=0;i<80;i++)st_clock_byte(c,0xF8,i/48.0);
    assert(std::abs(st_clock_bpm(c)-120)<.001);
    assert(!st_clock_position_known(c));
    assert(st_clock_next_bar(c,1.66,4)<0);
    st_clock_byte(c,0xFA,2);
    for(int i=0;i<24;i++)st_clock_byte(c,0xF8,2+i/48.0);
    assert(std::abs(st_clock_quarter_position(c,2+23/48.0)-23/24.0)<1e-8);
    const auto epoch=st_clock_epoch(c);
    assert(st_clock_ticks(c)==23); // First clock following Start is position zero.
    assert(st_clock_running(c));
    assert(st_clock_position_known(c));
    assert(st_clock_next_bar(c,2.49,4)>2.49);
    assert(std::abs(st_clock_next_bar(c,2.49,4)-4)<.001);
    assert(std::abs(st_clock_next_bar_signature(c,2.49,6,8)-3.5)<.001);
    assert(st_clock_next_bar_signature(c,2.49,4,3)<0);
    // Meter change mid-run: bars count from the switch point, not from Start.
    st_clock_set_bar_origin(c,12);assert(st_clock_bar_origin(c)==12);
    assert(std::abs(st_clock_next_bar(c,2.49,4)-4.25)<.001);
    st_clock_set_bar_origin(c,-5);assert(st_clock_bar_origin(c)==12);
    assert(!st_clock_fresh(c,9));
    st_clock_byte(c,0xFC,2.6);assert(!st_clock_running(c));
    st_clock_byte(c,0xF2,3);st_clock_byte(c,5,3);
    st_clock_byte(c,0xF8,3.01);st_clock_byte(c,1,3.02);
    assert(st_clock_ticks(c)==(128+5)*6);
    assert(st_clock_bar_origin(c)==0); // SPP is an absolute song position
    st_clock_byte(c,0xFB,3.03);assert(st_clock_running(c));
    assert(st_clock_epoch(c)>epoch);
    st_clock_reset(c);assert(!st_clock_position_known(c));assert(!st_clock_fresh(c,10));
    st_clock_destroy(c);
    STNote notes[]={{0,1,60,100,0},{1,.5,60,80,0},{2,2,36,110,9}};
    auto size=st_midi_file(notes,3,120,4,4,nullptr,0);assert(size>40);
    std::vector<uint8_t>data(size);assert(st_midi_file(notes,3,120,4,4,data.data(),data.size())==size);
    assert(data[0]=='M' && data[3]=='d' && data[14]=='M' && data[17]=='k');
    assert(data[size-3]==0xFF && data[size-2]==0x2F);
    uint32_t length=(data[18]<<24)|(data[19]<<16)|(data[20]<<8)|data[21];
    assert(length==size-22);
    // Independent SMF event decoding checks tempo/signature, note-off ordering,
    // variable-length deltas and final musical position (4 quarter notes).
    size_t cursor=22;uint32_t tick=0;int noteEvents=0;bool sawTempo=false,sawSignature=false;
    auto readVLQ=[&](){uint32_t value=0;int bytes=0;uint8_t b=0;do{
        assert(cursor<data.size() && ++bytes<=4);b=data[cursor++];value=(value<<7)|(b&127);
    }while(b&128);return value;};
    while(cursor<data.size()){
        tick+=readVLQ();uint8_t status=data[cursor++];
        if(status==0xFF){uint8_t type=data[cursor++];auto bytes=readVLQ();
            assert(cursor+bytes<=data.size());
            if(type==0x51){assert(bytes==3 && data[cursor]==7 && data[cursor+1]==0xA1 && data[cursor+2]==0x20);sawTempo=true;}
            if(type==0x58){assert(bytes==4 && data[cursor]==4 && data[cursor+1]==2);sawSignature=true;}
            cursor+=bytes;
        }else{
            assert((status&0xF0)==0x80 || (status&0xF0)==0x90);assert(cursor+2<=data.size());
            if(noteEvents==1)assert(tick==480 && status==0x80 && data[cursor]==60);
            if(noteEvents==2)assert(tick==480 && status==0x90 && data[cursor]==60);
            ++noteEvents;cursor+=2;
        }
    }
    assert(noteEvents==6 && tick==1920 && sawTempo && sawSignature);
    assert(!st_midi_file(notes,3,120,4,3,nullptr,0));
    assert(st_midi_file(notes,3,600,6,8,nullptr,0)>0);
    assert(!st_midi_file(notes,3,601,6,8,nullptr,0));
    STNote tiny[]={{0,0.000001,60,100,0}};
    auto tinySize=st_midi_file(tiny,1,120,4,4,nullptr,0);
    std::vector<uint8_t> tinyData(tinySize);
    st_midi_file(tiny,1,120,4,4,tinyData.data(),tinyData.size());
    // Tempo/signature metadata occupy 15 bytes after the track header.
    // The tiny positive duration must still produce a one-tick note-off.
    assert(tinyData[37]==0 && tinyData[38]==0x90);
    assert(tinyData[41]==1 && tinyData[42]==0x80);
    notes[0].length=-1;assert(!st_midi_file(notes,3,120,4,4,nullptr,0));
    notes[0].length=1;notes[0].beat=std::numeric_limits<double>::quiet_NaN();
    assert(!st_midi_file(notes,3,120,4,4,nullptr,0));
    uint8_t sentinel[2]={17,19};notes[0].beat=0;
    st_midi_file(notes,3,120,4,4,sentinel,2);assert(sentinel[0]==17 && sentinel[1]==19);
    {
        int root=-1,type=-1;
        const int cmaj[]={48,52,55};assert(st_chord_detect(cmaj,3,&root,&type)&&root==0&&type==0);
        const int am[]={45,48,52};assert(st_chord_detect(am,3,&root,&type)&&root==9&&type==1);
        const int g7[]={43,47,50,53};assert(st_chord_detect(g7,4,&root,&type)&&root==7&&type==2);
        const int c6inv[]={52,55,60};assert(st_chord_detect(c6inv,3,&root,&type)&&root==0&&type==0);
        const int fsingle[]={53};assert(st_chord_detect(fsingle,1,&root,&type)&&root==5&&type==9);
        const int dm7[]={50,53,57,60};assert(st_chord_detect(dm7,4,&root,&type)&&root==2&&type==4);
        const int bad[]={130};assert(!st_chord_detect(bad,1,&root,&type));
        assert(!st_chord_detect(cmaj,0,&root,&type));
        const uint8_t fsharp[]={0xF0,0x43,0x7E,0x02,0x44,0x00,0x44,0x00,0xF7};
        assert(st_yamaha_chord_sysex(fsharp,9,&root,&type)&&root==6&&type==0);
        const uint8_t bflat[]={0xF0,0x43,0x7E,0x02,0x27,0x01,0x27,0x01,0xF7};
        assert(st_yamaha_chord_sysex(bflat,9,&root,&type)&&root==10&&type==1);
        const uint8_t nochord[]={0xF0,0x43,0x7E,0x02,0x7F,0x7F,0x7F,0x7F,0xF7};
        assert(!st_yamaha_chord_sysex(nochord,9,&root,&type));
        int semis=99;
        const uint8_t xg[]={0xF0,0x43,0x10,0x4C,0x00,0x00,0x06,0x3E,0xF7};
        assert(st_master_transpose_sysex(xg,9,&semis)&&semis==-2);
        const uint8_t gm2[]={0xF0,0x7F,0x7F,0x04,0x04,0x00,0x43,0xF7};
        assert(st_master_transpose_sysex(gm2,8,&semis)&&semis==3);
        const uint8_t other[]={0xF0,0x43,0x10,0x4C,0x00,0x00,0x07,0x40,0xF7};
        assert(!st_master_transpose_sysex(other,9,&semis));
        assert(st_chord_shift(0,7)==-5&&st_chord_shift(0,6)==6&&st_chord_shift(9,0)==3&&st_chord_shift(4,4)==0);
    }
    {   // Kronos: match before transfer (identical / same sample source / same name) and overwrite.
        auto put32=[](std::vector<uint8_t>&v,size_t o,uint32_t x){v[o]=uint8_t(x>>24);v[o+1]=uint8_t(x>>16);v[o+2]=uint8_t(x>>8);v[o+3]=uint8_t(x);};
        const size_t each=4960,leafSize=12+128*each,pcgSize=12+leafSize,n=16+12+leafSize+12;
        auto make=[&](){
            std::vector<uint8_t> f(16+12+pcgSize,0);
            std::memcpy(f.data(),"KORG",4);f[4]=0x68;
            std::memcpy(f.data()+16,"PCG1",4);put32(f,20,uint32_t(f.size()-28));
            size_t leaf=28;std::memcpy(f.data()+leaf,"PBK1",4);put32(f,leaf+4,uint32_t(leafSize));put32(f,leaf+8,5u<<16);
            put32(f,leaf+12,128);put32(f,leaf+16,uint32_t(each));put32(f,leaf+20,0x20000);
            for(int r=0;r<128;++r)std::memcpy(f.data()+leaf+24+size_t(r)*each,"Init Program",12);
            return f;
        };
        (void)n;
        auto rec=[&](std::vector<uint8_t>&f,int r){return f.data()+28+24+size_t(r)*each;};
        auto sound=[&](std::vector<uint8_t>&f,int r,const char*name,uint8_t sample,uint8_t level){
            uint8_t*q=rec(f,r);std::memset(q,0,each);std::memcpy(q,name,std::strlen(name));
            q[2774]=1;for(int i=0;i<16;++i)q[2775+i]=uint8_t(0x40+i);q[2774+18]=sample;q[3141]=level;
        };
        std::vector<uint8_t> target=make(),source=make();
        sound(target,0,"Zurna",7,100);
        sound(source,0,"Zurna Hall",7,90);   // same samples, other settings
        sound(source,1,"Zurna Copy",7,100);  // identical except the name
        sound(source,2,"zurna",9,100);       // same name, other samples
        sound(source,3,"Ney",11,100);        // new
        STKxMatch m;
        assert(st_kx_match(target.data(),target.size(),source.data(),source.size(),0,6,0,&m)==1&&m.status==2&&m.bank==6&&m.number==0&&std::string(m.name)=="Zurna");
        assert(st_kx_match(target.data(),target.size(),source.data(),source.size(),0,6,1,&m)==1&&m.status==1&&m.number==0);
        assert(st_kx_match(target.data(),target.size(),source.data(),source.size(),0,6,2,&m)==1&&m.status==3&&m.number==0);
        assert(st_kx_match(target.data(),target.size(),source.data(),source.size(),0,6,3,&m)==1&&m.status==0);
        STKxTransfer tr;
        assert(st_kx_transfer_over(target.data(),target.size(),source.data(),source.size(),0,6,0,6,0,&tr)==1&&tr.bank==6&&tr.number==0&&tr.copied==1);
        assert(std::memcmp(rec(target,0),rec(source,0),each)==0);
        assert(st_kx_match(target.data(),target.size(),source.data(),source.size(),0,6,0,&m)==1&&m.status==1);
        // normal transfer of a new sound lands in a free slot, nothing overwritten
        assert(st_kx_transfer(target.data(),target.size(),source.data(),source.size(),0,6,3,-1,&tr)==1&&tr.number==1);
        assert(std::memcmp(rec(target,0),rec(source,0),each)==0);
    }
    {   // Build 69: PCG edits write chunk checksums only when header byte 8 says the file has
        // them (same rule as the Sets editor), and a Set List name needs 1-24 characters.
        auto put32=[](std::vector<uint8_t>&v,size_t o,uint32_t x){v[o]=uint8_t(x>>24);v[o+1]=uint8_t(x>>16);v[o+2]=uint8_t(x>>8);v[o+3]=uint8_t(x);};
        const size_t each=4960,leafSize=12+128*each;
        std::vector<uint8_t> f(16+12+12+leafSize,0);
        std::memcpy(f.data(),"KORG",4);f[4]=0x68;
        std::memcpy(f.data()+16,"PCG1",4);put32(f,20,uint32_t(f.size()-28));
        const size_t leaf=28;std::memcpy(f.data()+leaf,"PBK1",4);put32(f,leaf+4,uint32_t(leafSize));put32(f,leaf+8,5u<<16);
        put32(f,leaf+12,128);put32(f,leaf+16,uint32_t(each));put32(f,leaf+20,0x20000);
        f[leaf+11]=0x5A;
        assert(st_pcg_validate(f.data(),f.size())==1);
        assert(st_pcg_rename(f.data(),f.size(),0,0,"Neu")==1&&f[leaf+11]==0x5A);   // no checksum flag: byte untouched
        assert(st_pcg_copy_entry(f.data(),f.size(),0,0,1)==1&&f[leaf+11]==0x5A);
        auto sum=[&]{uint8_t v=0;for(size_t i=0;i<leafSize;++i)v=uint8_t(v+f[leaf+12+i]);return v;};
        f[8]=1;f[leaf+11]=sum();
        assert(st_pcg_validate(f.data(),f.size())==1);
        assert(st_pcg_rename(f.data(),f.size(),0,2,"Zweiter")==1&&f[leaf+11]==sum()&&st_pcg_validate(f.data(),f.size())==1);

        const size_t sdbEach=129*28,sbkEach=24+128*542;
        const size_t sdbSize=12+128*sdbEach,sbkSize=12+128*sbkEach;
        std::vector<uint8_t> s(16+12+12+sdbSize+12+sbkSize,0);
        std::memcpy(s.data(),"KORG",4);s[4]=0x68;
        std::memcpy(s.data()+16,"PCG1",4);put32(s,20,uint32_t(s.size()-28));
        size_t o=28;std::memcpy(s.data()+o,"SDB1",4);put32(s,o+4,uint32_t(sdbSize));put32(s,o+12,128);put32(s,o+16,uint32_t(sdbEach));
        o+=12+sdbSize;std::memcpy(s.data()+o,"SBK1",4);put32(s,o+4,uint32_t(sbkSize));put32(s,o+12,128);put32(s,o+16,uint32_t(sbkEach));
        assert(st_kx_has_setlists(s.data(),s.size())==1);
        assert(st_kx_setlist_rename(s.data(),s.size(),3,"")==0);
        assert(st_kx_setlist_rename(s.data(),s.size(),3,"Gala 2026")==1);
        char listName[25];
        assert(st_kx_setlist_name(s.data(),s.size(),3,listName,sizeof listName)==1&&std::string(listName)=="Gala 2026");
    }
    {   // Yamaha style (.sty) inspection
        auto build=[](const char*name,bool audio,uint8_t audioByte=4){
            std::vector<uint8_t> t;
            auto delta=[&](uint32_t d){uint8_t b[4];int n=0;b[n++]=d&127;while(d>>=7)b[n++]=uint8_t((d&127)|128);while(n)t.push_back(b[--n]);};
            auto meta=[&](uint32_t d,uint8_t k,const std::string&x){delta(d);t.push_back(0xff);t.push_back(k);t.push_back(uint8_t(x.size()));t.insert(t.end(),x.begin(),x.end());};
            auto ev=[&](uint32_t d,uint8_t a,uint8_t b,int c=-1){delta(d);t.push_back(a);t.push_back(b);if(c>=0)t.push_back(uint8_t(c));};
            meta(0,0x03,name);
            delta(0);t.insert(t.end(),{0xff,0x51,3,0x07,0xa1,0x20});      // 120 BPM
            delta(0);t.insert(t.end(),{0xff,0x58,4,4,2,24,8});            // 4/4
            meta(0,0x06,"SFF2");meta(0,0x06,"SInt");
            ev(0,0xb8,0,8);ev(0,0xb8,32,0);ev(0,0xc8,5);                  // channel 9 voice
            meta(1920,0x06,"Main A");
            ev(0,0x98,36,100);ev(480,0x88,36,0);                          // rhythm note
            ev(0,0x90,60,100);ev(10,0x80,60,0);                           // wrong channel 1
            ev(1300,0x99,40,90);                                          // rings into Fill
            meta(130,0x06,"Fill In AA");
            ev(100,0x89,40,0);
            ev(0,0x9a,50,90);                                             // never released
            meta(1820,0x2f,"");
            std::vector<uint8_t> f={'M','T','h','d',0,0,0,6,0,0,0,1,1,0xe0};
            auto chunk=[&](const char*id,const std::vector<uint8_t>&d){f.insert(f.end(),id,id+4);uint32_t n=uint32_t(d.size());f.push_back(uint8_t(n>>24));f.push_back(uint8_t(n>>16));f.push_back(uint8_t(n>>8));f.push_back(uint8_t(n));f.insert(f.end(),d.begin(),d.end());};
            chunk("MTrk",t);
            std::vector<uint8_t> sdec={'S','d','e','c',0,0,0,6,'M','a','i','n',' ','A'};
            std::vector<uint8_t> ctb={'C','t','b','2',0,0,0,2,9,0};
            std::vector<uint8_t> cseg={'C','S','E','G',0,0,0,uint8_t(sdec.size()+ctb.size())};
            cseg.insert(cseg.end(),sdec.begin(),sdec.end());cseg.insert(cseg.end(),ctb.begin(),ctb.end());
            chunk("CASM",cseg);
            if(audio){chunk("AASM",{1,2,3,audioByte});chunk("AFil",{'A','N','d','c',0,0,0,8,'B','e','a','t','.','w','a','v'});}
            return f;
        };
        auto a=build("Test Style",false),b=build("Umbenannt",true);
        STStyInfo info;STStySection sec[8];STStyVoice v[8];
        assert(st_yamaha_sty_info(a.data(),a.size(),&info,sec,8,v)==3);
        assert(std::string(info.name)=="Test Style"&&info.format==2&&std::abs(info.bpm-120)<1e-9&&info.numerator==4&&info.denominator==4);
        assert(std::string(sec[1].name)=="Main A"&&sec[1].notes[0]==1&&sec[1].notes[1]==1&&std::abs(sec[1].bars-1)<1e-9&&sec[1].in_casm==1);
        assert(std::string(sec[2].name)=="Fill In AA"&&sec[2].in_casm==0&&sec[2].notes[2]==1);
        assert(info.wrong_channel_notes==1&&info.crossing_notes==1&&info.hanging_notes==1&&info.has_casm==1);
        assert(v[0].used&&v[0].msb==8&&v[0].lsb==0&&v[0].program==5&&!v[1].used);
        assert(!info.has_audio_assembly&&!info.has_audio_data);
        uint64_t fp=info.fingerprint;
        assert(st_yamaha_sty_info(b.data(),b.size(),&info,sec,8,v)==3);
        assert(info.fingerprint!=fp&&info.has_audio_assembly==1&&info.has_audio_data==0&&std::string(info.audio_name)=="Beat.wav");
        const uint64_t audioFp=info.fingerprint;
        auto renamed=build("Anderer Name",false);
        assert(st_yamaha_sty_info(renamed.data(),renamed.size(),&info,sec,8,v)==3&&info.fingerprint==fp); // only the name differs
        auto otherAudio=build("Umbenannt",true,9);
        assert(st_yamaha_sty_info(otherAudio.data(),otherAudio.size(),&info,sec,8,v)==3&&info.fingerprint!=audioFp); // same notes, other audio
        std::vector<uint8_t> broken(a.begin(),a.begin()+30);
        assert(st_yamaha_sty_info(broken.data(),broken.size(),&info,sec,8,v)==-1);
    }
    stemtest::run();
    std::cout<<"PASS: stem separation install/checkpoint/reconstruction; filename/zone mapping; autosampling plans; strict SFZ parsing; tempo/offset/slices; MIDI clock/SPP; SMF round trip\n";
}
