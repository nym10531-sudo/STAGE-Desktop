#undef NDEBUG
#include <cassert>
#include "../src/windows.cpp"
// Exercise the actual command dispatcher without opening a device.
extern "C" void EnterCriticalSection(H){}
extern "C" void LeaveCriticalSection(H){}
extern "C" int MessageBoxW(H,S,S,U){return 6;}
extern "C" int GetWindowTextW(H,wchar_t* p,I){*p=0;return 0;}
extern "C" int SetWindowTextW(H,S){return 1;}
extern "C" int InvalidateRect(H,Rect*,int){return 1;}
int64_t elapsed;
extern "C" int QueryPerformanceCounter(int64_t*p){*p=elapsed;return 1;}
extern "C" void simulate(){
    frequency=1000000;deck=new Mixer;clockIn=st_clock_create();output=H(1);
    command(82,0);
    for(auto&t:deck->tracks)assert(t.frames()==115200);
    command(100,0);assert(deck->current==0);command(110,0);assert(deck->next==1);
    int16_t block[480];int count=0;
    for(int i=0;i<480;i++){
        deck->render(block,240);
        for(auto x:block)if(x)count++;
    }
    assert(count>50000);deck->render(block,240);assert(deck->current==1);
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
    midiData(2,0xfc);assert(deck->current==-1);
    command(73,0);assert(deck->num==3);
    command(74,0);assert(deck->mode==2);
    command(106,0);assert(!deck->tracks[0].loop);
    command(104,0);assert(deck->tracks[0].gain<1);
    command(102,0);assert(deck->tracks[0].bpm==99);
    st_clock_destroy(clockIn);delete deck;
}
