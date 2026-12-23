#pragma once
#include <cstdint>
using H=void*;
using U=unsigned;
using I=int;
using L=intptr_t;
using W=uintptr_t;
using S=const wchar_t*;
using Callback=L(*)(H,U,W,L);
struct Rect{I l,t,r,b;};
struct Msg{H win;U msg;W wp;L lp;U time;I x,y;U extra;};
struct Class{U style;Callback proc;I ce,we;H instance,icon,cursor,background;S menu,name;};
struct Dialog{U size;H owner,instance;S filter;wchar_t* custom;U maxCustom,index;wchar_t* file;U maxFile;wchar_t* titleFile;U maxTitle;S dir,title;U flags;unsigned short offset,ext;S def;L data;H hook;S templ;H reserved;U r,ex;};
struct Draw{U type,id,item,action,state;H win,dc;Rect rect;W data;};
#pragma pack(push,1)
struct Format{unsigned short fmt,ch;U hz,bytes;unsigned short align,bits,extra;};
#pragma pack(pop)
struct Header{int16_t* data;U bytes,recorded;W user;U flags,loops;H next;W reserved;};
struct Device{unsigned short mid,pid;U version;wchar_t name[32];U extra[8];};
static_assert(sizeof(Dialog)==152&&sizeof(Msg)==48&&sizeof(Class)==72&&sizeof(Header)==48);
extern "C" {
H GetModuleHandleW(S); U GetModuleFileNameW(H,wchar_t*,U); void ExitProcess(U);
I MoveFileExW(S,S,U);
I CreateDirectoryW(S,H);I CopyFileW(S,S,I);I DeleteFileW(S);U GetFileAttributesW(S);
I SHGetFolderPathW(H,I,H,U,wchar_t*);
H CreateFileW(S,U,U,H,U,U,H);I GetFileSizeEx(H,int64_t*);I ReadFile(H,H,U,U*,H);I CloseHandle(H);
I WriteFile(H,const void*,U,U*,H);
H CreateThread(H,W,U(*)(H),H,U,U*);U WaitForSingleObject(H,U);void Sleep(U);
void InitializeCriticalSection(H);void EnterCriticalSection(H);void LeaveCriticalSection(H);
I QueryPerformanceCounter(int64_t*);I QueryPerformanceFrequency(int64_t*);
unsigned short RegisterClassW(const Class*);H CreateWindowExW(U,S,S,U,I,I,I,I,H,H,H,H);
H LoadCursorW(H,S);I GetMessageW(Msg*,H,U,U);I TranslateMessage(Msg*);L DispatchMessageW(Msg*);
L DefWindowProcW(H,U,W,L);void PostQuitMessage(I);I MessageBoxW(H,S,S,U);I ShowWindow(H,I);
I SetWindowTextW(H,S);I GetWindowTextW(H,wchar_t*,I);L SendMessageW(H,U,W,L);
I GetSaveFileNameW(Dialog*);
I InvalidateRect(H,Rect*,I);W SetTimer(H,W,U,H);I GetOpenFileNameW(Dialog*);
I SetBkMode(H,I);U SetTextColor(H,U);I FillRect(H,const Rect*,H);H CreateSolidBrush(U);
I DeleteObject(H);H SelectObject(H,H);I DrawTextW(H,S,I,Rect*,U);
H CreateFontW(I,I,I,I,I,U,U,U,U,U,U,U,U,S);
U waveOutGetNumDevs();U waveOutGetDevCapsW(W,Device*,U);U waveOutOpen(H*,U,const Format*,W,W,U);
U waveOutPrepareHeader(H,Header*,U);U waveOutUnprepareHeader(H,Header*,U);U waveOutWrite(H,Header*,U);
U waveOutReset(H);U waveOutClose(H);
U midiInGetNumDevs();U midiInGetDevCapsW(W,Device*,U);U midiInOpen(H*,U,W,W,U);
U midiInStart(H);U midiInReset(H);U midiInClose(H);
}
inline void copyText(wchar_t* to,S from,int cap=260){
    int i=0;while(i<cap-1&&from[i]){to[i]=from[i];i++;}to[i]=0;
}
inline void add(wchar_t* to,S from,int cap=260){
    int i=0;while(i<cap&&to[i])i++;if(i<cap)copyText(to+i,from,cap-i);
}
inline S baseName(S path){S base=path;while(*path){if(*path==L'\\')base=path+1;path++;}return base;}
extern "C" {
H CreateMenu();H CreatePopupMenu();I AppendMenuW(H,U,W,S);I SetMenu(H,H);I DrawMenuBar(H);
U CheckMenuItem(H,U,U);I ModifyMenuW(H,U,U,W,S);I PostMessageW(H,U,W,L);
short GetKeyState(I);I DestroyWindow(H);
U midiOutGetNumDevs();U midiOutGetDevCapsW(W,Device*,U);U midiOutOpen(H*,U,W,W,U);
U midiOutShortMsg(H,U);U midiOutReset(H);U midiOutClose(H);
}
#pragma pack(push,1)
struct MidiHeader{uint8_t* bytes;U length,recorded;W user;volatile U flags;H next;W reserved;U offset;W extra[8];};
#pragma pack(pop)
static_assert(sizeof(MidiHeader)==112);
extern "C" {
U midiOutPrepareHeader(H,MidiHeader*,U);U midiOutUnprepareHeader(H,MidiHeader*,U);U midiOutLongMsg(H,MidiHeader*,U);
I GetClientRect(H,Rect*);H GetDC(H);I ReleaseDC(H,H);I EnableWindow(H,I);H SetFocus(H);
I MultiByteToWideChar(U,U,const char*,I,wchar_t*,I);
}
extern "C" {
U waveInGetNumDevs();U waveInGetDevCapsW(W,Device*,U);U waveInOpen(H*,U,Format*,W,W,U);
U waveInPrepareHeader(H,Header*,U);U waveInUnprepareHeader(H,Header*,U);
U waveInAddBuffer(H,Header*,U);U waveInStart(H);U waveInStop(H);U waveInReset(H);U waveInClose(H);
}
