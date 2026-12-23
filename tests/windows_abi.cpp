#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#include <commdlg.h>
// Keep the x64 ABI in src/api.hpp checked against the Windows SDK.
static_assert(sizeof(MIDIHDR)==112);
static_assert(sizeof(OPENFILENAMEW)==152);
static_assert(sizeof(WAVEHDR)==48);
static_assert(sizeof(WAVEFORMATEX)==18);
static_assert(sizeof(WNDCLASSW)==72);
static_assert(sizeof(MSG)==48);
static_assert(sizeof(WAVEOUTCAPSW)==84);
static_assert(sizeof(WAVEINCAPSW)==80);
static_assert(sizeof(MIDIINCAPSW)==76);
#endif
int main(){return 0;}
