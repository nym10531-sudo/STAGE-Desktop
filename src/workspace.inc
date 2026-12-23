// Desktop commands, invoked from the UI thread only except capture().
// Do not let a modal dialog or render operation stall pattern scheduling.
// Read transport first, release audio lock, then serialize MIDI output.
alignas(16) unsigned char midiGate[64];
struct OutLock{OutLock(){EnterCriticalSection(midiGate);}~OutLock(){LeaveCriticalSection(midiGate);}};
std::atomic<bool> endPattern{false};
H patternWorker;
H rootMenu,midiOut,liveMenu,editMenu,patternMenu,keysMenu,outMenu;
int parts[4]={3,4,5,6};
int rootNote=36,learn=-1,bindings[6]={-1,-1,-1,-1,-1,-1};
int channel=0,program=0,msb=0,lsb=0,transpose=0;
bool held[128]{},patternPlaying=false;
int lastStep=-1;
bool recording=false;
size_t captured=0;
int16_t* take=nullptr;
constexpr size_t maxTake=48000*2*300;
Pattern* sequence;
Track* undoTrack;
int undoSlot=-1;
struct Song{wchar_t file[1024]{};int scene=-1;};
Song setList[200]{};
int titles=0,titleIndex=-1;
H titlesMenu;
int currentOutput=-1;
U ownKeys[13]{};
unsigned loadedSets=0;
double tempo(){Lock l;return deck->bpm;}
void releaseKeys(){
    for(U& msg:ownKeys){if(midiOut&&msg)midiOutShortMsg(midiOut,msg);msg=0;}
}
void releasePattern(){
    OutLock midi;
    if(midiOut&&lastStep>=0)for(int i=0;i<4;i++)midiOutShortMsg(midiOut,0x89|(sequence->notes[i]<<8));
    lastStep=-1;
}
Settings currentSettings(){
    Settings s;
    for(int k=0;k<4;k++){s.parts[k]=parts[k];s.masks[k]=sequence->masks[k];}
    for(int k=0;k<6;k++)s.bindings[k]=bindings[k];
    s.channel=channel;s.msb=msb;s.lsb=lsb;s.program=program;s.root=rootNote;
    return s;
}
void applySettings(const Settings&s){
    OutLock midi;
    releasePattern();releaseKeys();patternPlaying=false;learn=-1;
    for(int k=0;k<4;k++){parts[k]=s.parts[k];sequence->masks[k]=s.masks[k];}
    for(int k=0;k<6;k++)bindings[k]=s.bindings[k];
    channel=s.channel;msb=s.msb;lsb=s.lsb;program=s.program;rootNote=s.root;
    if(patternMenu){
        CheckMenuItem(patternMenu,243,0);
        for(int i=0;i<64;i++)CheckMenuItem(patternMenu,1800+i,s.masks[i/16]&(1<<(i%16))?8:0);
    }
}
void panic(){
    if(!midiOut)return;
    for(int k=0;k<16;k++){
        midiOutShortMsg(midiOut,U(0xb0+k)|(64<<8));
        midiOutShortMsg(midiOut,U(0xb0+k)|(123<<8));
        midiOutShortMsg(midiOut,U(0xb0+k)|(120<<8));
    }
    for(bool&b:held)b=false;
}
bool finishInput();
void emergency(){
    {Lock l;stop();recording=false;}
    {OutLock midi;patternPlaying=false;lastStep=-1;panic();}
    if(patternMenu)CheckMenuItem(patternMenu,243,0);
    if(!finishInput())error(L"Eingang noch aktiv. Mit F9 erneut stoppen.");
}
void capture(const int16_t* pcm,int count){
    if(!recording||!take)return;
    size_t n=std::min(maxTake-captured,size_t(2*count));
    std::memcpy(take+captured,pcm,2*n);captured+=n;
    if(captured==maxTake)recording=false;
}
bool deliver(const Blob& v,S filter,S extension){
    if(v.empty()){error(L"Keine Ausgabe möglich. Bitte Quelle, Taktlänge und Format prüfen.");return false;}
    wchar_t file[1024]{},temp[1060]{};
    Dialog d{};d.size=sizeof d;d.owner=mainWin;d.filter=filter;d.file=file;d.def=extension+1;d.maxFile=1024;d.flags=0x80a;
    if(extension[1]==L's'&&extension[2]==L't'&&extension[3]==L'a')copyText(file,L"STAGE Desktop.stage.zip",1024);
    if(!GetSaveFileNameW(&d))return false;
    if(ext(file,L".stage.zip")&&extension[1]=='z'){error(L"Kein Sample-Paket über einem iPad-Projekt speichern.");return false;}
    if(!ext(file,extension)){error(L"Die Endung muss dem gewählten Format entsprechen.");return false;}
    copyText(temp,file,1060);add(temp,L".part",1060);
    H f=CreateFileW(temp,0x40000000,0,nullptr,1,128,nullptr);
    if(f==H(-1)){error(L"Ziel nicht beschreibbar.");return false;}
    U n=0;bool ok=WriteFile(f,v.data(),U(v.size()),&n,nullptr)&&n==v.size();
    CloseHandle(f);
    if(!ok||!MoveFileExW(temp,file,1)){DeleteFileW(temp);error(L"Sicherung fehlgeschlagen.");return false;}
    return true;
}
Blob choose(S filter){
    wchar_t file[1024]{};Dialog d{};d.size=sizeof d;d.file=file;d.maxFile=1024;d.owner=mainWin;d.filter=filter;d.flags=0x1808;
    if(!GetOpenFileNameW(&d))return {};
    H f=CreateFileW(file,0x80000000,1,nullptr,3,128,nullptr);
    if(f==H(-1)){error(L"Datei nicht lesbar.");return {};}
    int64_t n=0;GetFileSizeEx(f,&n);
    Blob result;
    if(n>0&&n<=268435456){
        result.resize(n);U got=0;
        if(!ReadFile(f,result.data(),U(n),&got,nullptr)||got!=n)result.clear();
    }
    CloseHandle(f);if(result.empty())error(L"Datei leer, zu groß oder nicht lesbar.");return result;
}
// The input device owns the take until reset/unprepare. Never mix live output into it.
Header micBuffer{};
H mic;
bool micPrepared;
bool finishInput(){
    if(!mic)return true;
    waveInStop(mic);
    if(waveInReset(mic))return false;
    if(micPrepared&&waveInUnprepareHeader(mic,&micBuffer,sizeof(Header)))return false;
    micPrepared=false;
    if(waveInClose(mic))return false;
    mic=nullptr;
    Lock l;
    captured=std::min(maxTake,size_t(micBuffer.recorded/4)*2);
    return true;
}
void beginInput(U device){
    bool busy;{Lock l;busy=recording||captured||mic;}
    if(busy){error(L"Bitte zuerst die Aufnahme mit F9 sichern.");return;}
    Format f{1,2,48000,192000,4,16,0};
    H in=nullptr;
    if(waveInOpen(&in,device,&f,W(mainWin),0,0x10000)){
        error(L"Eingang nicht verfügbar. Bitte Windows-Mikrofonfreigabe und 48 kHz Stereo prüfen.");return;
    }
    mic=in;
    if(!take)take=new int16_t[maxTake];
    micBuffer={};micBuffer.data=take;micBuffer.bytes=U(maxTake*2);
    micPrepared=!waveInPrepareHeader(mic,&micBuffer,sizeof(Header));
    if(!micPrepared||waveInAddBuffer(mic,&micBuffer,sizeof(Header))||waveInStart(mic)){
        finishInput();error(L"Eingang konnte nicht gestartet werden.");
    }
}
bool canClose(){
    bool active;{Lock l;active=mic||recording||captured>0;}
    return !active||MessageBoxW(mainWin,L"Aufnahme verwerfen und schließen?",L"STAGE",0x124)==6;
}
void record(){
    if(mic){
        if(!finishInput()){error(L"Eingang blockiert. F9 erneut versuchen.");return;}
        if(!captured){error(L"Keine Audiodaten empfangen.");return;}
    }
    bool active,bad;{Lock l;bad=failed||!output;active=recording||captured>0;if(active)recording=false;}
    if(active){
        if(deliver(wave({take,captured}),L"Aufnahme\0*.wav\0\0",L".wav")||
           MessageBoxW(mainWin,L"Die Aufnahme wirklich verwerfen?",L"STAGE",0x124)==6){
            Lock l;captured=0;
        }
    }else{
        if(bad){error(L"Bitte einen funktionierenden Ausgang wählen.");return;}
        if(!take)take=new int16_t[maxTake];
        Lock l;captured=0;recording=true;
    }
}
void outDevice(int id){
    OutLock midi;
    if(midiOut){releasePattern();releaseKeys();midiOutClose(midiOut);midiOut=nullptr;}
    currentOutput=-1;
    if(id>=0){H out=nullptr;
        if(midiOutOpen(&out,id,0,0,0)){error(L"MIDI-Ausgang nicht verfügbar.");return;}
        midiOut=out;currentOutput=id;
    }
    if(outMenu)for(int j=-1;j<int(midiOutGetNumDevs());j++)CheckMenuItem(outMenu,900+j,j==id?8:0);
}
bool readyOut(){
    if(midiOut)return true;
    error(L"Zuerst unter MIDI einen Ausgang auswählen.");return false;
}
bool sysex(const uint8_t* src,U n){
    static uint8_t buffer[96];
    static MidiHeader h{};
    if(!midiOut||n>sizeof buffer||(h.flags&4))return false;
    std::memcpy(buffer,src,n);h={};h.bytes=buffer;h.length=n;
    if(midiOutPrepareHeader(midiOut,&h,sizeof h))return false;
    U e=midiOutLongMsg(midiOut,&h,sizeof h);
    for(int i=0;!e&&!(h.flags&1)&&i<100;i++)Sleep(1);
    if((h.flags&4)!=0)midiOutReset(midiOut);
    return !midiOutUnprepareHeader(midiOut,&h,sizeof h)&&!e;
}
int16_t cents[12]{};
void sendScale(bool yamaha){
    if(!readyOut())return;
    if(MessageBoxW(mainWin,yamaha?L"Genos2 · Skala an alle sechs Parts senden?":L"Kronos · Stimmung an User Octave Scale 1 senden?",L"Stimmung ändern",0x124)!=6)return;
    uint8_t msg[96]{};bool ok=true;
    if(yamaha){
        ok=st_genos2_scale_change(0,cents,63,msg,sizeof msg)==88&&sysex(msg,22);
        for(int i=0;i<6&&ok;i++)ok=sysex(msg+22+i*11,11);
    }else{
        for(int i=0;i<12&&ok;i++)ok=st_kronos_scale_change(channel,0,i,cents[i],msg,sizeof msg)==14&&sysex(msg,14);
    }
    if(!ok)error(L"Stimmung nicht vollständig gesendet. MIDI-Empfang am Gerät prüfen.");
}
void sendSection(int index){
    if(!readyOut())return;
    static constexpr uint8_t ids[]={0,1,2,8,9,10,11,16,17,18,19,24,32,33,34};
    static uint8_t msg[]={240,67,126,0,0,127,247};
    msg[4]=ids[index];
    if(!sysex(msg,7))error(L"Abschnitt konnte nicht gesendet werden.");
}
void sendProgram(){
    if(!readyOut())return;
    auto s=midiOutShortMsg(midiOut,U(0xb0+channel)|(msb<<16));
    s|=midiOutShortMsg(midiOut,U(0xb0+channel)|(32<<8)|(lsb<<16));
    s|=midiOutShortMsg(midiOut,U(0xc0+channel)|(program<<8));
    if(s)error(L"Programmwechsel fehlgeschlagen.");
}
void receiveShort(U data){
    int status=data&255,type=status&240,key=(data>>8)&127,value=(data>>16)&127;
    if(type==144||type==128)held[key]=type==144&&value>0;
    if(!((type==144&&value)||(type==176&&value>=64)))return;
    int actionCode=status|(key<<8);
    if(learn>=0){for(auto& x:bindings)if(x==actionCode)x=-1;bindings[learn]=actionCode;learn=-1;dirty=true;return;}
    for(int i=0;i<6;i++)if(actionCode==bindings[i]){
        if(i<4){if(deck->tracks[i].frames())launch(i);}
        else if(i==4)emergency();
        else {int pos;{Lock l;pos=deck->current;}
            for(int j=1;j<=4;j++){int k=(pos+j)%4;if(deck->tracks[k].frames()){launch(k);break;}}
        }
    }
}
void patternTick(){
    double q,bar;int active;
    U epoch;
    {
        Lock l;epoch=transportEpoch.load();active=deck->current;bar=deck->bar();
        // The render head is ahead of playback by the queued waveOut blocks.
        int queued=0;
        if(active>=0)for(auto& h:headers)if(h.flags&16)queued++;
        q=deck->quarter-queued*(frames/48000.)*deck->bpm*deck->adjust/60.;
    }
    OutLock midi;
    if(!patternPlaying||!midiOut)return;
    if(active<0||q< -1e-8||epoch!=transportEpoch.load()){releasePattern();return;}
    int step=int(q/bar*16)%16;
    if(step==lastStep)return;
    for(int i=0;i<4;i++){
        auto note=sequence->notes[i];midiOutShortMsg(midiOut,0x89|(note<<8));
        if(sequence->masks[i]&(1<<step))midiOutShortMsg(midiOut,0x99|(note<<8)|(100<<16));
    }
    lastStep=step;
}
U playPattern(H){
    while(!endPattern.load(std::memory_order_relaxed)){
        patternTick();Sleep(2);
    }
    return 0;
}
H sub(H parent,S title){
    H m=CreatePopupMenu();AppendMenuW(parent,16,W(m),title);return m;
}
void item(H menu,int id,S label){AppendMenuW(menu,0,id,label);}
void digits(H menu,int first,int count,int offset=0){
    for(int i=0;i<count;i++){wchar_t s[260]{};number(s,i+offset);item(menu,first+i,s);}
}
void menu(){
    rootMenu=CreateMenu();
    liveMenu=sub(rootMenu,L"Live");
    item(liveMenu,200,L"Bühnensperre umschalten   F8");
    item(liveMenu,201,L"Soundcheck");
    item(liveMenu,202,L"Mix aufnehmen / Aufnahme sichern   F9");
    H sources=sub(liveMenu,L"Eingang aufnehmen · Auswahl startet, F9 sichert");
    item(sources,5000,L"Windows-Standardeingang");
    U inputs=waveInGetNumDevs();
    for(U k=0;k<inputs&&k<128;k++){
        Device d{};if(!waveInGetDevCapsW(k,&d,80))item(sources,5001+k,d.name);
    }
    item(liveMenu,203,L"Notfall · Audio und MIDI stoppen   Esc");
    titlesMenu=sub(liveMenu,L"Setliste dieser Sitzung");
    item(titlesMenu,204,L"Desktop-Set zur Liste hinzufügen …");
    item(titlesMenu,205,L"Nächstes Set laden   F6");
    item(liveMenu,206,L"Mit aktuellem Tempo üben · 75 %");
    item(liveMenu,207,L"Übungstempo zurücksetzen");
    H meter=sub(liveMenu,L"Taktart");
    for(int d=0;d<6;d++){
        wchar_t s[260]=L"Nenner ";number(s,1<<d);
        digits(sub(meter,s),3000+32*d,32,1);
    }
    editMenu=sub(rootMenu,L"Bearbeiten");
    for(int i=0;i<4;i++){wchar_t s[260]=L"Platz ";number(s,i+1);item(editMenu,210+i,s);}
    item(editMenu,214,L"Wellenform und Schnitt …");item(editMenu,215,L"Letzte Bearbeitung zurücknehmen");
    item(editMenu,216,L"Auf ganze Takte abstimmen");item(editMenu,217,L"Normalisieren auf −1 dB");
    item(editMenu,218,L"Time Slice · Ausschnitt wählen …");
    item(editMenu,219,L"Umkehren");item(editMenu,220,L"Verstimmung −10 Cent");item(editMenu,221,L"Verstimmung +10 Cent");
    item(editMenu,222,L"Erkannte Schläge als MIDI exportieren …");
    H midi=sub(rootMenu,L"MIDI");
    outMenu=sub(midi,L"Ausgang");item(outMenu,899,L"Kein Ausgang");
    for(U i=0;i<midiOutGetNumDevs()&&i<100;i++){Device d{};midiOutGetDevCapsW(i,&d,84);item(outMenu,900+i,d.name);}
    H learnMenu=sub(midi,L"Pedal oder Taste anlernen");
    for(int i=0;i<4;i++){wchar_t s[260]=L"Platz ";number(s,i+1);item(learnMenu,230+i,s);}
    item(learnMenu,234,L"Notfall");item(learnMenu,235,L"Nächster Platz");item(learnMenu,236,L"Abbrechen");item(learnMenu,237,L"Zuordnungen löschen");
    digits(sub(midi,L"Kanal"),1100,16,1);
    digits(sub(midi,L"Bank MSB"),1200,128);
    digits(sub(midi,L"Bank LSB"),1400,128);
    digits(sub(midi,L"Programm"),1600,128,1);
    item(midi,238,L"Registrierung senden");
    item(midi,239,L"Akkord der gehaltenen Tasten prüfen");
    item(midi,240,L"Klaviatur · Tasten A W S E D F T G Z H U J K");
    item(midi,241,L"Oktave tiefer");item(midi,242,L"Oktave höher");
    patternMenu=sub(rootMenu,L"Rhythmus");
    item(patternMenu,243,L"Pattern mit Loop über MIDI spielen");
    item(patternMenu,244,L"Alle Schritte löschen");
    for(int k=0;k<4;k++){
        auto row=sub(patternMenu,k==0?L"Kick":k==1?L"Snare":k==2?L"Hi-Hat":L"Tom");
        digits(row,1800+k*16,16,1);
        for(int i=0;i<16;i++)CheckMenuItem(row,1800+k*16+i,(sequence->masks[k]&(1<<i))?8:0);
    }
    item(patternMenu,245,L"Pattern als MIDI …");
    auto scale=sub(midi,L"Vierteltöne · aktuelle Sitzung");
    const wchar_t names[][4]={L"C",L"C♯",L"D",L"E♭",L"E",L"F",L"F♯",L"G",L"A♭",L"A",L"B",L"H"};
    for(int i=0;i<12;i++){
        wchar_t name[260]{};add(name,names[i]);add(name,L"   −50 Cent");item(scale,4500+i,name);
    }
    item(scale,4512,L"Gleichstufig");item(scale,4513,L"An Genos2 senden …");item(scale,4514,L"An Kronos senden …");
    H yamaha=sub(rootMenu,L"Yamaha");
    auto sections=sub(yamaha,L"Abschnitt am Genos2 abrufen");
    H maps[4];for(int i=0;i<4;i++){wchar_t s[260]=L"AUS · Platz ";number(s,i+1);maps[i]=sub(yamaha,s);item(maps[i],2100+i*16+15,L"Auslassen");}
    for(int k=0;k<15;k++){
        wchar_t s[260]{};
        if(k<3){add(s,L"Intro ");number(s,k+1);}
        else if(k<11){add(s,k<7?L"Main ":L"Fill ");wchar_t c[]={wchar_t('A'+(k-3)%4),0};add(s,c);}
        else if(k==11)add(s,L"Break");else {add(s,L"Ending ");number(s,k-11);}
        item(sections,2000+k,s);
        for(int i=0;i<4;i++)item(maps[i],2100+i*16+k,s);
    }
    item(yamaha,246,L"Style prüfen …");item(yamaha,247,L"Audio-Style als AUS …");item(yamaha,248,L"Rhythmus als Main A · STY …");
    H kronos=sub(rootMenu,L"Kronos");
    item(kronos,257,L"Stereo-Sampling · KSC, KMP, KSF …");
    item(kronos,80,L"PCG-Bänke prüfen …");item(kronos,249,L"Sample als KSF …");
    item(kronos,250,L"Pattern mit SNG-Vorlage als Song …");item(kronos,251,L"Pattern als RPPR mit SNG-Vorlage …");
    H expMenu=sub(rootMenu,L"Export");
    item(expMenu,256,L"iPad · neues Vier-Platz-Projekt …");
    item(expMenu,258,L"Sample-Paket · SFZ und DecentSampler …");
    item(expMenu,259,L"Time Slice · WAV, MIDI und SFZ …");
    item(expMenu,252,L"Aktiver Bearbeitungsplatz als WAV …");
    item(expMenu,253,L"Vier Plätze als Drumkit · SoundFont …");item(expMenu,254,L"Vier Plätze als Layer · SoundFont …");
    digits(sub(expMenu,L"Erste Taste / Grundton"),2300,125);
    item(expMenu,255,L"Alle belegten Plätze als WAV nacheinander …");
    SetMenu(mainWin,rootMenu);DrawMenuBar(mainWin);
}
void load(int,S=nullptr,int sceneIndex=-1);
void indexScenes(Bytes data,S path){
    auto raw=Package{data}.find("project.stageproject");
    if(raw.empty())return;
    Json top{{(const char*)raw.data(),raw.size()}};auto arr=top.field("scenes");
    if(!arr.take('['))return;
    int index=0;
    do{
        arr.ws();auto s=arr.s;if(!arr.skip()||titles>=200)return;
        Json scene{s.substr(0,s.size()-arr.s.size())};
        wchar_t label[128]{};scene.field("name").title(label,128);
        if(label[0]){
            bool duplicate=false;for(int k=0;k<titles;k++)if(setList[k].scene==index){
                int j=0;while(path[j]&&path[j]==setList[k].file[j])j++;
                if(!path[j]&&!setList[k].file[j])duplicate=true;
            }
            if(!duplicate){
                auto&e=setList[titles];e.scene=index;copyText(e.file,path,1024);
                item(titlesMenu,4000+titles,label);titles++;
            }
        }
        index++;
    }while(arr.take(','));
}
bool allowReplace();
size_t bounds[2];int peaks[800];bool editing=false,acceptEdit=false;
L editorProc(H win,U message,W wp,L lp){
    if(message==0x111||message==16){
        acceptEdit=message==0x111&&wp==1;editing=false;DestroyWindow(win);return 0;
    }
    if(message==0x201||message==0x204||(message==0x200&&(wp&3))){
        int x=std::clamp(int(short(lp&65535))-16,0,800);
        if((wp&2)||message==0x204)bounds[1]=std::max(bounds[0]+1,size_t(x));
        else bounds[0]=std::min(bounds[1]-1,size_t(x));
        InvalidateRect(win,nullptr,1);return 0;
    }
    if(message==15){
        DefWindowProcW(win,message,wp,lp);
        H dc=GetDC(win),ink=CreateSolidBrush(0xa6c749),grey=CreateSolidBrush(0x58443c);
        for(int i=0;i<800;i++){
            int h=peaks[i];Rect r{i+16,141-h,i+17,142+h};FillRect(dc,&r,(size_t(i)>=bounds[0]&&size_t(i)<bounds[1])?ink:grey);
        }
        DeleteObject(ink);DeleteObject(grey);ReleaseDC(win,dc);return 0;
    }
    return DefWindowProcW(win,message,wp,lp);
}
bool trim(Track&t){
    Class c{3,editorProc,0,0,instance,nullptr,LoadCursorW(nullptr,S(32512)),background,nullptr,L"StageWave"};
    RegisterClassW(&c);
    auto win=CreateWindowExW(0,c.name,L"Ausschnitt   ·   Linksklick setzt Anfang, Rechtsklick setzt Ende",0xca0000,int(0x80000000),0,850,401,mainWin,nullptr,instance,nullptr);
    if(!win)return false;
    for(int i=0;i<800;i++){
        double peak=0;for(size_t j=t.frames()*i/800;j<t.frames()*(i+1)/800;j++)
            peak=std::max(peak,std::abs(double(t.audio[2*j])));
        peaks[i]=1+int(std::min(1.,peak)*118);
    }
    for(int i=0;i<2;i++){
        auto child=CreateWindowExW(0,L"BUTTON",i?L"Abbrechen":L"Ausschnitt übernehmen",0x50010000,160+270*i,280,240,54,win,H(W(i+1)),instance,nullptr);
        SendMessageW(child,0x30,W(font),1);
    }
    editing=true;acceptEdit=false;bounds[0]=0;bounds[1]=800;
    EnableWindow(mainWin,0);ShowWindow(win,5);
    Msg m;while(editing){
        if(GetMessageW(&m,nullptr,0,0)<=0){PostQuitMessage(0);break;}
        if(m.msg==256&&m.wp==27){DestroyWindow(win);editing=false;break;}
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    EnableWindow(mainWin,1);SetFocus(mainWin);
    return acceptEdit&&cut(t,t.frames()*bounds[0]/800,t.frames()*bounds[1]/800);
}
void actions(int id){
    if(id>=5000&&id<5129){beginInput(U(id-5001));return;}
    if(id==244||id==237||(id>=1100&&id<1728)||(id>=1800&&id<1864)||(id>=2100&&id<2164)||(id>=2300&&id<2425))dirty=true;
    if(id>=4500&&id<=4512){
        if(id==4512){for(auto&c:cents)c=0;}else{auto&c=cents[id-4500];c=c?0:-50;}
        for(int i=0;i<12;i++)CheckMenuItem(rootMenu,4500+i,cents[i]?8:0);
        return;
    }
    if(id==4513||id==4514){sendScale(id==4513);return;}
    if(id==200){stageLock=!stageLock;CheckMenuItem(liveMenu,200,stageLock?8:0);return;}
    if(id==201){
        wchar_t s[260]=L"Ausgang   ";{Lock l;
        add(s,output&&!failed?L"geöffnet":L"Fehler");add(s,L"\nClock   ");
        add(s,!input?L"Intern":clockLost?L"Start fehlt":now()-lastPulse<.5?L"empfangen":L"wartet");
        add(s,L"\nPlätze belegt   ");int n=0;for(auto&t:deck->tracks)n+=t.frames()>0;number(s,n);}
        add(s,L" / 4\nMIDI-Ausgang   ");add(s,midiOut?L"geöffnet":L"aus");
        add(s,L"\nBitte Lautstärke und Gleichlauf vor Ort prüfen.");MessageBoxW(mainWin,s,L"Soundcheck",64);return;
    }
    if(id==202){record();return;}
    if(id==203){emergency();return;}
    if(id==204){
        if(titles>=200){error(L"Setliste voll.");return;}
        auto& e=setList[titles];Dialog d{};d.size=sizeof d;d.owner=mainWin;d.file=e.file;d.maxFile=1024;
        d.filter=L"Desktop-Set\0*.stagedesk\0\0";d.flags=0x1808;
        if(GetOpenFileNameW(&d)){item(titlesMenu,4000+titles,baseName(e.file));titles++;}return;
    }
    if(id==205||(id>=4000&&id<4200)){
        if(!titles){error(L"Bitte ein Set zur Setliste hinzufügen.");return;}
        int next=id==205?(titleIndex+1)%titles:id-4000;
        if(next<titles){auto prior=loadedSets;load(-1,setList[next].file,setList[next].scene);if(prior!=loadedSets)titleIndex=next;}return;
    }
    if(id==206||id==207){
        if(input){error(L"Übungstempo ist nur bei interner Clock verfügbar.");return;}
        static double before=0;Lock l;
        if(id==206&&!before){before=deck->bpm;deck->bpm=std::max(20.,before*.75);}
        if(id==207&&before){deck->bpm=before;before=0;}return;
    }
    if(id>=3000&&id<3192){Lock l;deck->num=1+(id-3000)%32;deck->den=1<<((id-3000)/32);deck->next=-1;dirty=true;return;}
    if(id>=210&&id<=213){selected=id-210;return;}
    if(id>=899&&id<1000){outDevice(id-900);return;}
    if(id>=1100&&id<1116){channel=id-1100;return;}
    if(id>=1200&&id<1328){msb=id-1200;return;}
    if(id>=1400&&id<1528){lsb=id-1400;return;}
    if(id>=1600&&id<1728){program=id-1600;return;}
    if(id>=230&&id<=235){if(input)learn=id-230;else error(L"Bitte MIDI-Eingang wählen.");return;}
    if(id==236||id==237){learn=-1;if(id==237)for(auto& x:bindings)x=-1;return;}
    if(id==238){sendProgram();return;}
    if(id==239){
        int notes[128],n=0,r=0,type=0;for(int k=0;k<128;k++)if(held[k])notes[n++]=k;
        if(!st_chord_detect(notes,n,&r,&type)){error(L"Bitte einen Akkord auf dem Keyboard halten.");return;}
        wchar_t s[260]=L"Grundton in Halbtönen ab C   ";number(s,r);add(s,L"\nAkkordtyp   ");number(s,type);
        MessageBoxW(mainWin,s,L"Akkorderkennung",64);return;
    }
    if(id==240){if(readyOut())MessageBoxW(mainWin,L"Im Mischpult A W S E D F T G Z H U J K für eine chromatische Oktave ab C spielen.",L"Klaviatur",64);return;}
    if(id==241||id==242){transpose=std::clamp(transpose+(id==242?12:-12),-48,48);return;}
    if(id==243){if(!readyOut())return;if(!patternWorker){error(L"Pattern-Thread nicht verfügbar.");return;}OutLock midi;releasePattern();patternPlaying=!patternPlaying;
        CheckMenuItem(patternMenu,243,patternPlaying?8:0);return;}
    if(id==244||(id>=1800&&id<1864)){
        OutLock midi;
        if(id==244){for(auto&m:sequence->masks)m=0;}else sequence->masks[(id-1800)/16]^=uint16_t(1<<((id-1800)%16));
        for(int i=0;i<64;i++)CheckMenuItem(patternMenu,1800+i,(sequence->masks[i/16]&(1<<(i%16)))?8:0);
        return;
    }
    if(id>=2000&&id<2015){sendSection(id-2000);return;}
    if(id>=2100&&id<2164){int k=(id-2100)/16;int part=(id-2100)%16;parts[k]=part==15?-1:part;return;}
    if(id>=2300&&id<2425){rootNote=id-2300;return;}
    double speed=tempo();
    if(id==257||id==258){deliver(samplePackage(*deck,rootNote,id==257),L"Sample-Paket\0*.zip\0\0",L".zip");return;}
    if(id==259){deliver(sliceKit(deck->tracks[selected],rootNote,deck->num,deck->den),L"Slice-Paket\0*.zip\0\0",L".zip");return;}
    if(id==256){
        int64_t serial;QueryPerformanceCounter(&serial);
        deliver(ipad(*deck,speed,uint64_t(serial),parts,selected),L"STAGE Projekt für iPad\0*.stage.zip\0\0",L".stage.zip");return;
    }
    if(id==245){deliver(sequence->file(*deck,-1,speed),L"MIDI\0*.mid\0\0",L".mid");return;}
    if(id==246){
        auto v=choose(L"Yamaha Style\0*.sty;*.prs;*.sst;*.aus\0\0");if(v.empty())return;
        STStyInfo info{};STStySection sec[64]{};
        int n=st_yamaha_sty_info(v.data(),v.size(),&info,sec,64,nullptr);
        if(n<0){error(L"Style nicht lesbar.");return;}
        wchar_t s[260]=L"Abschnitte   ";number(s,n);add(s,L"\nBPM   ");number(s,int(info.bpm+.5));
        add(s,L"\nHängende Noten   ");number(s,info.hanging_notes);add(s,L"\nNoten auf fremden Kanälen   ");number(s,info.wrong_channel_notes);
        add(s,L"\nCASM   ");add(s,info.has_casm?L"ja":L"nein");MessageBoxW(mainWin,s,L"Yamaha Style-Prüfung",64);return;
    }
    if(id==247){deliver(audioStyle(*deck,parts,speed),L"Yamaha Audio Style\0*.aus\0\0",L".aus");return;}
    if(id==248){deliver(sequence->file(*deck,3,speed),L"Yamaha Rhythm Style\0*.sty\0\0",L".sty");return;}
    if(id==250||id==251){
        auto v=choose(L"Kronos SNG · erster Song als Vorlage\0*.sng\0\0");if(v.empty())return;
        auto hits=sequence->sequence(deck->bar());STPatternOptions opt{0,37,0,0};
        auto b=encode([&](uint8_t*p,size_t n){return id==250?
            st_kronos_sng_file(v.data(),v.size(),0,hits.data(),hits.size(),speed,deck->num,deck->den,"STAGE",p,n):
            st_kronos_sng_patterns(v.data(),v.size(),0,hits.data(),hits.size(),speed,deck->num,deck->den,"STAGE",&opt,p,n);});
        deliver(b,L"Kronos Song\0*.sng\0\0",L".sng");return;
    }
    if(id==253||id==254){deliver(sf2(*deck,id==253,rootNote),L"SoundFont\0*.sf2\0\0",L".sf2");return;}
    if(id==255){for(auto&t:deck->tracks)if(t.frames()&&!deliver(renderWave(t,speed),L"WAV\0*.wav\0\0",L".wav"))break;return;}
    if(id==215){
        if(undoSlot<0){error(L"Keine Bearbeitung gespeichert.");return;}
        Lock l;deck->detach(undoSlot);std::swap(*undoTrack,deck->tracks[undoSlot]);selected=undoSlot;dirty=true;return;
    }
    auto&t=deck->tracks[selected];
    if(!t.frames()){error(L"Unter Bearbeiten einen belegten Platz auswählen.");return;}
    if(id==249){deliver(ksf(t),L"Korg Sample\0*.ksf\0\0",L".ksf");return;}
    if(id==252){deliver(renderWave(t,speed),L"WAV\0*.wav\0\0",L".wav");return;}
    if(id==222){
        auto v=slices(t);std::vector<STNote> notes;
        for(size_t j=0;j+1<v.size()&&j<128;j++)notes.push_back({double(v[j])/t.hz*t.bpm/60,.06,uint8_t((rootNote+j)%128),100,9});
        auto b=encode([&](uint8_t*p,size_t n){return st_midi_file(notes.data(),notes.size(),t.bpm,deck->num,deck->den,p,n);});
        deliver(b,L"Slice-MIDI\0*.mid\0\0",L".mid");return;
    }
    if(id<214||id>221)return;
    Track result=t;
    if(id==214&&!trim(result))return;
    if(id==216&&!alignBars(result,deck->bar())){error(L"Keine vollständige Taktlänge ermittelt.");return;}
    if(id==217){
        float peak=0;for(float x:result.audio)peak=std::max(peak,std::abs(x));
        if(peak>0)for(float&x:result.audio)x=float(.89125*(x/peak));
    }
    if(id==218){
        auto v=slices(t);bool chosen=false;
        for(size_t i=0;i+1<v.size();i++){
            wchar_t s[260]=L"Slice ";number(s,int(i+1));add(s,L" / ");number(s,int(v.size()-1));
            add(s,L" behalten?\nNein wählt den nächsten Abschnitt.");
            int a=MessageBoxW(mainWin,s,L"Time Slice",0x23);
            if(a==2)return;
            if(a==6){chosen=cut(result,v[i],v[i+1]);break;}
        }
        if(!chosen)return;
    }
    if(id==219)for(size_t j=0;j<t.frames()/2;j++)for(int k=0;k<2;k++)std::swap(result.audio[j*2+k],result.audio[(t.frames()-j-1)*2+k]);
    if(id==220||id==221)result.pitch=std::clamp(t.pitch+(id==221?.1:-.1),-24.,24.);
    {Lock l;deck->detach(selected);if(armed==selected)armed=-1;
        std::swap(*undoTrack,t);undoSlot=selected;std::swap(t,result);dirty=true;}
}
