#undef NDEBUG
#include <cassert>
#include "../src/windows.cpp"
// Exercise the actual command dispatcher without opening a device.
extern "C" void EnterCriticalSection(H){}
extern "C" void LeaveCriticalSection(H){}
unsigned messages=0;
extern "C" U midiOutShortMsg(H,U){messages++;return 0;}
extern "C" int PostMessageW(H,U,W,L){return 1;}
extern "C" int MessageBoxW(H,S,S,U){return 6;}
extern "C" unsigned CheckMenuItem(H,unsigned,unsigned){return 0;}
extern "C" int GetWindowTextW(H,wchar_t* p,I){*p=0;return 0;}
extern "C" int SetWindowTextW(H,S){return 1;}
extern "C" int InvalidateRect(H,Rect*,int){return 1;}
int64_t elapsed;
extern "C" int QueryPerformanceCounter(int64_t*p){*p=elapsed;return 1;}
bool startFails=false,resetFails=false;
extern "C" U waveInOpen(H* h,U,Format* f,W,W,U){assert(f->hz==48000&&f->align==4);*h=H(33);return 0;}
extern "C" U waveInStart(H){return startFails;}
extern "C" U waveInStop(H){return 0;}
extern "C" U waveInReset(H){return resetFails;}
extern "C" U waveInClose(H){return 0;}
extern "C" U waveInPrepareHeader(H,Header*,U){return 0;}
extern "C" U waveInUnprepareHeader(H,Header*,U){return 0;}
extern "C" U waveInAddBuffer(H,Header*b,U){assert(b->bytes==57600000);return 0;}
extern "C" void simulate(){
    sequence=new Pattern;undoTrack=new Track;frequency=1000000;deck=new Mixer;clockIn=st_clock_create();output=H(1);
    startFails=true;command(5000,0);assert(!mic&&!micPrepared);
    startFails=false;command(5001,0);assert(mic&&micPrepared&&!recording);
    micBuffer.recorded=192003;resetFails=true;
    assert(!finishInput()&&mic&&micPrepared&&captured==0);
    resetFails=false;assert(finishInput()&&!mic&&!micPrepared&&captured==96000);
    captured=0;command(5000,0);micBuffer.recorded=400;
    command(203,0);assert(!mic&&captured==200);
    captured=0;recording=true;command(203,0);assert(!recording);
    delete[] take;take=nullptr;
    command(82,0);
    for(auto&t:deck->tracks)assert(t.frames()==115200);
    command(100,0);assert(deck->current==0);command(110,0);assert(deck->next==1);
    int16_t block[480];int count=0;
    for(int i=0;i<480;i++){
        deck->render(block,240);
        for(auto x:block)if(x)count++;
    }
    assert(count>50000);deck->render(block,240);assert(deck->current==1);
    midiOut=H(3);patternPlaying=true;
    headers[0].flags=16;deck->quarter=0;patternTick();assert(messages==0);
    deck->quarter=.252;patternTick();assert(lastStep==0&&messages>=4);
    headers[0].flags=0;patternTick();assert(lastStep==1);
    int before=messages;releasePattern();assert(messages==before+4);
    midiOut=nullptr;patternPlaying=false;
    command(76,0);assert(deck->master>.69);
    command(70,0);assert(deck->current<0);
    input=H(2);command(120,0);assert(armed==2);
    midiData(2,0xfa);
    for(int i=0;i<=192;i++){
        elapsed=i*25000;
        if(i!=109)midiData(2,0xf8);
        for(int k=0;k<5;k++)deck->render(block,240);
    }
    assert(st_clock_ticks(clockIn)==192&&deck->current==2&&deck->bpm==100);
    elapsed+=700000;midiData(2,0xf8);assert(clockLost);
    midiData(2,0xfa);midiData(2,0xf8);assert(!clockLost);
    deck->play(1);deck->detach(1);assert(deck->current==2&&deck->next<0);
    midiData(2,0xfc);assert(deck->current==-1);
    command(73,0);assert(deck->num==3);
    command(74,0);assert(deck->mode==2);
    command(106,0);assert(!deck->tracks[0].loop);
    command(200,0);command(106,0);assert(!deck->tracks[0].loop);command(200,0);
    command(104,0);assert(deck->tracks[0].gain<1);
    command(102,0);assert(deck->tracks[0].bpm==99);
    st_clock_destroy(clockIn);delete deck;delete sequence;delete undoTrack;
}
