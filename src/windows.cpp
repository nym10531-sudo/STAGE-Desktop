#include "api.hpp"
#include "project.hpp"
using namespace live;
namespace {
H mainWin,instance,font,heading,background,devices,midiList,label,masterLabel,tempoLabel;
H play[4],gain[4],loopBtn[4],bpmLabel[4],modeBtn,meterBtn;
H output,input,thread;
alignas(16) unsigned char mutex[64];
struct Lock{Lock(){EnterCriticalSection(mutex);}~Lock(){LeaveCriticalSection(mutex);}};
STClock* clockIn;
STClick* metronome;
H clickBtn,pitchBtn[4];
bool clicking=false;
Mixer* deck;
bool quit=false,broken=false;
int armed=-1;
double lastPulse=-1,clockStart=0;
int64_t frequency;
double now(){int64_t t;QueryPerformanceCounter(&t);return double(t)/frequency;}
void number(wchar_t* out,int n){
    wchar_t d[18]{};int p=17;do{d[--p]=wchar_t(L'0'+n%10);n/=10;}while(n>0);add(out,d+p);
}
void set(H h,S s){
    wchar_t before[260]{};GetWindowTextW(h,before,260);
    int i=0;while(before[i]&&before[i]==s[i])++i;
    if(before[i]!=s[i]){SetWindowTextW(h,s);InvalidateRect(h,nullptr,1);}
}
void error(S s){MessageBoxW(mainWin,s,L"STAGE Desktop",48);}
void stop(){deck->stop();armed=-1;}
constexpr int frames=240,buffers=5;
Header headers[buffers];
int16_t samples[buffers][frames*2];
U pump(H){
    int i=0;
    while(true){
        {
            Lock lock;
            if(quit)return 0;
            auto &h=headers[i];
            if(!(h.flags&16)){
                double t=now();
                if(input&&lastPulse>=0&&t-lastPulse>.5&&deck->current>=0){
                    if(t-lastPulse>120*deck->bar()/deck->bpm){stop();broken=true;}
                }
                float click[frames]{};
                st_click_set(metronome,clicking&&deck->current>=0,0,deck->quarter,deck->bpm*deck->adjust,deck->num,deck->den,.13,0,1);
                st_click_render(metronome,0,48000,click,frames);
                deck->render(samples[i],frames,click);
                if(waveOutWrite(output,&h,sizeof h)){broken=true;stop();return 1;}
                i=(i+1)%buffers;continue;
            }
        }
        Sleep(1);
    }
}
void closeOutput(){
    {Lock lock;quit=true;stop();}
    if(thread){WaitForSingleObject(thread,0xffffffff);CloseHandle(thread);thread=nullptr;}
    if(output){
        waveOutReset(output);
        for(auto &h:headers)if(h.flags&2)waveOutUnprepareHeader(output,&h,sizeof h);
        waveOutClose(output);output=nullptr;
    }
}
void openOutput(){
    closeOutput();
    U id=U(SendMessageW(devices,0x147,0,0)-1);
    Format f{1,2,48000,192000,4,16,0};
    if(waveOutOpen(&output,id,&f,0,0,0)){output=nullptr;error(L"Audioausgang nicht verfügbar. Anderen Ausgang wählen.");return;}
    for(int i=0;i<buffers;i++){
        headers[i]={samples[i],frames*4};
        if(waveOutPrepareHeader(output,&headers[i],sizeof(Header))){closeOutput();error(L"Audiopuffer nicht verfügbar.");return;}
    }
    {Lock l;quit=false;broken=false;}
    thread=CreateThread(nullptr,0,pump,nullptr,0,nullptr);
    if(!thread){closeOutput();error(L"Audio konnte nicht gestartet werden.");}
}
void midiData(W src,L data){
    if(H(src)!=input)return;
    Lock lock;
    auto b=uint8_t(data);
    auto t=now();
    if(b==0xfa){if(deck->current>=0)armed=deck->current;deck->stop();clockStart=t;}
    if(b==0xfc)stop();
    st_clock_byte(clockIn,b,t);
    if(b==0xf2){st_clock_byte(clockIn,uint8_t(data>>8),t);st_clock_byte(clockIn,uint8_t(data>>16),t);}
    if(b!=0xf8)return;
    lastPulse=t;
    double rate=st_clock_bpm(clockIn);
    if(rate>=20&&rate<=400)deck->bpm=int(rate+.5);
    if(!st_clock_running(clockIn)||!st_clock_position_known(clockIn))return;
    if(armed>=0){deck->play(armed);armed=-1;broken=false;}
    if(deck->current>=0||deck->next>=0){
        double q=st_clock_ticks(clockIn)/24.;
        double diff=q-deck->quarter;
        deck->adjust=1+std::clamp(diff*.05,-.015,.015);
    }
}
void openMidi(){
    if(input){midiInReset(input);midiInClose(input);input=nullptr;}
    {Lock l;stop();lastPulse=-1;st_clock_reset(clockIn);}
    int id=int(SendMessageW(midiList,0x147,0,0))-1;
    if(id<0)return;
    if(midiInOpen(&input,id,W(mainWin),0,0x10000)||midiInStart(input)){
        if(input)midiInClose(input);
        input=nullptr;SendMessageW(midiList,0x14e,0,0);error(L"MIDI-Eingang konnte nicht geöffnet werden.");
    }
}
void launch(int i){
    if(!output){error(L"Bitte Audioausgang wählen.");return;}
    Lock l;
    if(!deck->tracks[i].frames())return;
    if(input&&deck->current<0){
        if(!st_clock_running(clockIn)||now()-lastPulse>.5){armed=armed==i?-1:i;return;}
        double q=st_clock_ticks(clockIn)/24.;
        deck->quarter=q;
        if(deck->mode!=0){
            deck->next=i;deck->due=(std::floor(q/deck->bar())+1)*deck->bar();return;
        }
        deck->play(i);deck->quarter=q;
        auto& t=deck->tracks[i];
        if(t.loop)deck->pos=std::fmod(q*60/t.bpm*t.hz,double(t.frames()));
    }else deck->play(i);
}
void save(){
    wchar_t path[1024]{};
    Dialog d{};d.size=sizeof d;d.owner=mainWin;d.filter=L"STAGE Desktop Set\0*.stagedesk\0\0";d.file=path;d.def=L"stagedesk";d.maxFile=1024;d.flags=0x80a;
    if(!GetSaveFileNameW(&d))return;
    wchar_t temp[1060]{};
    copyText(temp,path,1060);add(temp,L".part",1060);
    auto data=saveSet(*deck);
    if(data.empty()){error(L"Das Set ist größer als 1 GiB.");return;}
    H f=CreateFileW(temp,0x40000000,0,nullptr,1,128,nullptr);
    if(f==H(-1)){error(L"Bitte einen anderen Speicherort wählen.");return;}
    U n=0;bool ok=WriteFile(f,data.data(),U(data.size()),&n,nullptr)&&n==data.size();
    CloseHandle(f);
    if(!ok||!MoveFileExW(temp,path,1)){DeleteFileW(temp);error(L"Set konnte nicht gesichert werden.");return;}
    MessageBoxW(mainWin,L"Set mit vier Plätzen gespeichert.",L"STAGE Desktop",64);
}
void demo(){
    if(MessageBoxW(mainWin,L"Vier Testloops mit 100 BPM laden? Das aktuelle Set wird ersetzt.",L"Soundcheck",0x124)!=6)return;
    Mixer m;m.master=.65;
    for(int k=0;k<4;k++){
        auto&t=m.tracks[k];copyText(t.name,k==0?L"Puls":k==1?L"Groove":k==2?L"Offbeat":L"Fill");
        t.audio.resize(115200*2);
        unsigned seed=42;
        for(int i=0;i<115200;i++){
            int beat=i/28800;double time=(i%28800)/48000.;
            double value=0;
            if(time<.18){
                double a=1-time/.18;
                value=.45*a*a*std::sin(6.283185*(94*time-140*time*time));
            }
            int step=k==3?7200:14400;int part=i/step;
            if(k&&(i%step)<2000){
                seed=1664525*seed+1013904223;double a=1-(i%step)/2000.;
                value+=((int(seed>>16)-32768)/32768.)*a*a*(beat%2==1&&time<.1?.45:.16);
            }
            if(k>=2&&part%2==1){
                double u=(i%step)/double(step);
                value+=.17*(1-u)*(1-u)*std::sin(6.283185*(k==2?42:24+part)*u);
            }
            t.audio[2*i]=t.audio[2*i+1]=float(value);
        }
    }
    Lock l;stop();std::swap(*deck,m);set(meterBtn,L"4/4");set(modeBtn,L"Nächster Takt");
}

void load(int i){
    wchar_t path[1024]{};
    Dialog d{};d.size=sizeof d;d.owner=mainWin;d.filter=i<0?L"STAGE Set, iPad-Projekt oder Kronos PCG\\0*.stagedesk;*.zip;*.pcg\\0\\0":L"WAV, Yamaha Audio-Style, Kronos Sample\\0*.wav;*.aus;*.ksf\\0\\0";d.file=path;d.maxFile=1024;d.flags=0x1808;
    if(!GetOpenFileNameW(&d))return;
    H file=CreateFileW(path,0x80000000,1,nullptr,3,128,nullptr);
    if(file==H(-1)){error(L"Datei nicht lesbar.");return;}
    int64_t n=0;GetFileSizeEx(file,&n);
    if(n<44||n>(i<0?1073741824:268435456)){CloseHandle(file);error(L"Größe prüfen. Bis zu 256 MiB pro WAV oder 1 GiB pro Set.");return;}
    std::vector<uint8_t> data(n);U got=0;
    I ok=ReadFile(file,data.data(),U(n),&got,nullptr);CloseHandle(file);
    if(!ok||got!=n){error(L"WAV unvollständig.");return;}
    if(i<0){
        bool isDesktop=word(data,0)==0x31445453;
        if(!isDesktop&&word(data,0)!=0x04034b50){
            if(!st_pcg_validate(data.data(),data.size())){error(L"Keine unterstützte PCG oder STAGE-Datei.");return;}
            wchar_t report[260]=L"PCG-Struktur erkannt. Anzahl der Bänke  ";
            number(report,int(st_pcg_banks(data.data(),data.size(),nullptr,0)));
            MessageBoxW(mainWin,report,L"KRONOS",64);return;
        }
        Mixer imported;
        if(!(isDesktop?restoreSet(data,imported):loadProject(data,imported))){error(L"Kein lesbares STAGE-Paket mit WAV-Plätzen. Das Set bleibt erhalten.");return;}
        if(MessageBoxW(mainWin,isDesktop?L"Aktuelles Set ersetzen?":L"Vier WAV-Plätze und Mixer ersetzen? Weitere iPad-Einstellungen und Setlisten werden nicht geladen.",L"STAGE · Projekt öffnen",0x124)!=6)return;
        Lock l;stop();std::swap(*deck,imported);
        wchar_t meter[260]{};number(meter,deck->num);add(meter,L"/");number(meter,deck->den);set(meterBtn,meter);
        set(modeBtn,deck->mode==0?L"Sofort":deck->mode==1?L"Nächster Takt":L"Am Loop-Ende");
        return;
    }
    auto t=wav(data);
    double source=0;
    if(!t.frames()){
        STAusInfo info{};
        if(st_yamaha_aus_info(data.data(),data.size(),&info)){
            STAusSection parts[16]{};
            size_t nParts=st_yamaha_aus_sections(data.data(),data.size(),parts,16);
            for(size_t j=0;j<nParts&&j<16;j++){
                wchar_t prompt[260]=L"Abschnitt laden?   ";
                for(int k=0;k<24&&parts[j].name[k];k++){wchar_t a[2]={wchar_t(parts[j].name[k]),0};add(prompt,a);}
                add(prompt,L"\nNein wählt den nächsten Abschnitt.");
                int choice=MessageBoxW(mainWin,prompt,L"Yamaha Audio-Style",0x23);
                if(choice==2)return;
                if(choice!=6)continue;
                auto bytes=st_yamaha_aus_wav(data.data(),data.size(),j,nullptr,0);
                if(bytes>0&&bytes<268435456){
                    std::vector<uint8_t> v(bytes);
                    if(st_yamaha_aus_wav(data.data(),data.size(),j,v.data(),bytes)==bytes)t=wav(v);
                }
                source=info.bpm;break;
            }
        }else{
            auto bytes=st_ksf_wav(data.data(),data.size(),nullptr,0);
            if(bytes&&bytes<268435456){
                std::vector<uint8_t> v(bytes);
                if(st_ksf_wav(data.data(),data.size(),v.data(),bytes)==bytes)t=wav(v);
            }
        }
    }
    if(!t.frames()){error(L"Bitte WAV mit 16, 24 oder 32 Bit in Mono oder Stereo wählen.");return;}
    if(!source&&t.frames()>t.hz*2){
        int hop=t.hz/200;std::vector<float> envelope;
        for(size_t j=0;j+hop<=t.frames()&&envelope.size()<24000;j+=hop){
            double e=0;
            for(int k=0;k<hop;k++)for(int ch=0;ch<2;ch++){
                double v=t.audio[2*(j+k)+ch];e+=v*v;
            }
            envelope.push_back(float(std::sqrt(e/(2*hop))));
        }
        STAnalysis a{};
        if(st_analyze(envelope.data(),envelope.size(),double(hop)/t.hz,&a)&&a.bpm>0){
            double target;{Lock l;target=deck->bpm;}
            double b=a.bpm;
            if(std::abs(b*.5-target)<2)b*=.5;
            if(std::abs(b*2-target)<2)b*=2;
            if(std::abs(b-target)>0.5){
                wchar_t prompt[260]=L"Quelltempo ";number(prompt,int(b+.5));
                add(prompt,a.ambiguous?L" BPM (unsicher) übernehmen?":L" BPM übernehmen?");
                add(prompt,L"\nNein behält das aktuelle Tempo.");
                if(MessageBoxW(mainWin,prompt,L"Tempo prüfen",0x124)==6)source=int(b+.5);
            }
        }
    }
    copyText(t.name,baseName(path),65);
    Lock l;
    if(deck->current==i||deck->next==i||armed==i)stop();
    t.bpm=source>0?source:deck->bpm;std::swap(t,deck->tracks[i]);
}
H control(int id,S caption,int x,int y,int w,int h,int kind=0){
    U flags=0x50000000|(kind==1?0:kind==2?0x210003:0x1000b);
    H v=CreateWindowExW(0,kind==1?L"STATIC":kind==2?L"COMBOBOX":L"BUTTON",caption,flags,x,y,w,h,mainWin,H(W(id)),instance,nullptr);
    SendMessageW(v,0x30,W(font),1);return v;
}
void layout(){
    auto title=control(0,L"S T A G E",26,16,172,46,1);SendMessageW(title,0x30,W(heading),1);
    label=control(0,L"",204,29,324,32,1);
    control(80,L"Öffnen / PCG",540,17,180,46);
    control(70,L"■   STOPP   Esc",739,17,185,46);
    control(0,L"AUDIOAUSGANG",26,78,415,22,1);
    control(0,L"MIDI-EINGANG   /   CLOCK",479,78,440,22,1);
    devices=control(60,L"",26,105,433,320,2);midiList=control(61,L"",479,105,445,320,2);
    SendMessageW(devices,0x143,0,L(L"Windows-Standard"));
    SendMessageW(midiList,0x143,0,L(L"Intern · ohne Keyboard"));
    for(U i=0;i<waveOutGetNumDevs();++i){Device d{};waveOutGetDevCapsW(i,&d,84);SendMessageW(devices,0x143,0,L(d.name));}
    for(U i=0;i<midiInGetNumDevs();++i){Device d{};midiInGetDevCapsW(i,&d,76);SendMessageW(midiList,0x143,0,L(d.name));}
    for(H h:{devices,midiList})SendMessageW(h,0x14e,0,0);
    control(71,L"−",26,155,48,42);tempoLabel=control(0,L"",90,164,108,30,1);
    control(72,L"+",202,155,48,42);meterBtn=control(73,L"4/4",267,155,94,42);
    modeBtn=control(74,L"Nächster Takt",378,155,208,42);
    control(0,L"GESAMT",615,165,89,27,1);control(75,L"−",706,155,48,42);
    masterLabel=control(0,L"",772,165,72,28,1);control(76,L"+",876,155,48,42);
    control(0,L"PLATZ    /    DATEI",26,222,280,24,1);control(0,L"QUELLTEMPO",329,222,147,24,1);
    control(0,L"PEGEL",490,222,94,24,1);control(0,L"PITCH",673,222,90,24,1);control(0,L"MODUS",835,222,88,24,1);
    for(int i=0;i<4;i++){
        int y=256+i*77,k=100+i*10;
        play[i]=control(k,L"",26,y,214,62);control(k+1,L"Laden",245,y,70,62);
        control(k+2,L"−",327,y,44,62);bpmLabel[i]=control(0,L"",377,y+18,46,28,1);control(k+3,L"+",429,y,44,62);
        control(k+4,L"−",486,y,44,62);gain[i]=control(0,L"",536,y+18,68,28,1);control(k+5,L"+",610,y,44,62);
        control(k+7,L"−",667,y,44,62);pitchBtn[i]=control(k+9,L"0",715,y,56,62);control(k+8,L"+",775,y,44,62);
        loopBtn[i]=control(k+6,L"Loop",830,y,94,62);
    }
    control(0,L"1 – 4   Start    ·    Esc   Stopp    ·    WAV / AUS / KSF",26,583,439,32,1);
    clickBtn=control(83,L"Klick aus",469,570,112,47);
    control(82,L"Test-Set",590,570,152,47);control(81,L"Set sichern",758,570,166,47);
}
void percent(H h,double v){wchar_t s[260]{};number(s,int(v*100+.5));add(s,L" %");set(h,s);}
void refresh(){
    Lock l;
    wchar_t s[260]{};number(s,int(deck->bpm));add(s,L" BPM");set(tempoLabel,s);
    percent(masterLabel,deck->master);
    set(label,!output||broken?L"Audio oder MIDI prüfen":armed>=0?L"BEREIT   ·   Warte auf MIDI-Start":input?(now()-lastPulse<.5?L"USB MIDI   ·   Clock empfangen":L"MIDI   ·   Warte auf Clock"):deck->current>=0?L"LIVE   ·   Interner Takt":L"DESKTOP   /   LIVE MIXER");
    for(int i=0;i<4;i++){
        auto &t=deck->tracks[i];s[0]=0;number(s,i+1);
        add(s,deck->current==i?L"   LIVE   ":deck->next==i?L"   NÄCHSTER   ":armed==i?L"   BEREIT   ":L"    ");
        add(s,t.frames()?t.name:L"WAV laden");set(play[i],s);
        percent(gain[i],t.gain);s[0]=0;number(s,int(t.bpm));set(bpmLabel[i],s);
        s[0]=0;if(t.pitch<0)add(s,L"−");else if(t.pitch>0)add(s,L"+");
        number(s,int(std::abs(t.pitch)+.5));set(pitchBtn[i],s);
        set(loopBtn[i],t.loop?L"Loop":L"Einmal");
    }
}
void command(int id,int event){
    if(id==81){save();return;}
    if(id==82){demo();return;}
    if(id==80){load(-1);return;}
    if(id==60||id==61){if(event==1){if(id==60)openOutput();else openMidi();}return;}
    if(id>=100&&id<140){
        int i=(id-100)/10,k=id%10;auto& t=deck->tracks[i];
        if(k==1||(!k&&!t.frames())){load(i);return;}
        if(!k){launch(i);return;}
        Lock l;
        if(k==2||k==3)t.bpm=std::clamp(t.bpm+(k==3?1:-1),20.,400.);
        if(k==4||k==5)t.gain=std::clamp(t.gain+(k==5?.05:-.05),0.,2.);
        if(k==6)t.loop=!t.loop;
        if(k==7||k==8)t.pitch=std::clamp(t.pitch+(k==8?1:-1),-24.,24.);
        if(k==9)t.pitch=0;
        return;
    }
    Lock l;
    if(id==83){clicking=!clicking;set(clickBtn,clicking?L"Klick an":L"Klick aus");}
    if(id==70)stop();
    if((id==71||id==72)&&!input)deck->bpm=std::clamp(deck->bpm+(id==72?1:-1),20.,400.);
    if(id==73){
        constexpr int meters[]={44,34,24,68,78,98,108,128};
        static unsigned k=0;auto m=meters[++k%8];deck->num=m/10;deck->den=m%10;
        wchar_t s[260]{};number(s,deck->num);add(s,L"/");number(s,deck->den);set(meterBtn,s);deck->next=-1;
    }
    if(id==74){deck->mode=(deck->mode+1)%3;deck->next=-1;set(modeBtn,deck->mode==0?L"Sofort":deck->mode==1?L"Nächster Takt":L"Am Loop-Ende");}
    if(id==75||id==76)deck->master=std::clamp(deck->master+(id==76?.05:-.05),0.,4.);
}
L procedure(H w,U msg,W wp,L lp){
    switch(msg){
    case 0x3c3:midiData(wp,lp);return 0;
    case 0x111:command(wp&65535,int(wp>>16));refresh();return 0;
    case 0x113:refresh();return 0;
    case 0x138:SetBkMode(H(wp),1);SetTextColor(H(wp),0xf0f0ec);return L(background);
    case 0x2b:{
        auto &d=*reinterpret_cast<Draw*>(lp);int i=int(d.id)/10-10;
        U c=d.id==70?0x3934ae:0x43332a;
        if(i>=0&&i<4&&d.id%10==0){
            Lock l;c=deck->current==i?0x685d05:deck->next==i||armed==i?0x105799:0x5c4232;
        }
        H brush=CreateSolidBrush(d.state&1?0x80634b:c);FillRect(d.dc,&d.rect,brush);DeleteObject(brush);
        auto old=SelectObject(d.dc,font);SetBkMode(d.dc,1);SetTextColor(d.dc,0xffffff);
        wchar_t s[260];GetWindowTextW(d.win,s,260);auto r=d.rect;r.l+=5;r.r-=5;
        DrawTextW(d.dc,s,-1,&r,0x8825);SelectObject(d.dc,old);return 1;
    }
    case 2:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
int run(){
    InitializeCriticalSection(mutex);QueryPerformanceFrequency(&frequency);
    deck=new Mixer;clockIn=st_clock_create();metronome=st_click_create();instance=GetModuleHandleW(nullptr);background=CreateSolidBrush(0x211810);
    font=CreateFontW(-19,0,0,0,550,0,0,0,1,0,0,5,0,L"Segoe UI");
    heading=CreateFontW(-35,0,0,0,750,0,0,0,1,0,0,5,0,L"Segoe UI");
    Class c{3,procedure,0,0,instance,nullptr,LoadCursorW(nullptr,S(32512)),background,nullptr,L"StageDesktopWnd"};
    if(!RegisterClassW(&c))return 1;
    mainWin=CreateWindowExW(0,c.name,L"STAGE Desktop   ·   0.1 Preview",0x00ca0000,int(0x80000000),0,970,675,nullptr,nullptr,instance,nullptr);
    if(!mainWin)return 2;
    layout();refresh();ShowWindow(mainWin,5);openOutput();SetTimer(mainWin,1,100,nullptr);
    Msg m;
    while(GetMessageW(&m,nullptr,0,0)>0){
        if(m.msg==256&&(m.wp==27||(m.wp>=49&&m.wp<=52))){
            if(!(m.lp&(1<<30)))command(m.wp==27?70:100+int(m.wp-49)*10,0);
            continue;
        }
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    closeOutput();if(input){midiInReset(input);midiInClose(input);}
    st_click_destroy(metronome);st_clock_destroy(clockIn);delete deck;return 0;
}
}
#ifdef _MSC_VER
int __stdcall wWinMain(H,H,wchar_t*,int){return run();}
#else
extern "C" void stageMain(){ExitProcess(run());}
#endif
