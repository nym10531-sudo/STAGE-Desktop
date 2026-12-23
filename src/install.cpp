#include "api.hpp"
extern "C" const unsigned char _binary_STAGE_exe_start[],_binary_STAGE_exe_end[];
// Single-user portable installation in the user's Programs menu.
extern "C" void stageMain(){
    wchar_t file[320]{};
    S title=L"STAGE Desktop · Vorschau 0.2";
    if(SHGetFolderPathW(nullptr,0x8002,nullptr,0,file)!=0){
        MessageBoxW(nullptr,L"Das persönliche Startmenü ist nicht verfügbar.",title,16);ExitProcess(1);
    }
    add(file,L"\\STAGE Desktop Preview.exe",320);
    bool exists=GetFileAttributesW(file)!=0xffffffff;
    int answer=MessageBoxW(nullptr,exists?
        L"STAGE Desktop ist vorhanden.\n\nJa – Vorschau aktualisieren\nNein – Vorschau entfernen\nAbbrechen – unverändert lassen":
        L"STAGE Desktop für diesen Benutzer direkt im Startmenü installieren?\n\nDiese Vorschau enthält den Live-Mixer. Keine Freigabe für Bühnenbetrieb.",title,exists?0x223:0x21);
    if(answer==0||answer==2)ExitProcess(0);
    if(answer==7){
        if(MessageBoxW(nullptr,L"STAGE Desktop Preview wirklich entfernen? Musikdateien bleiben erhalten.",title,0x124)!=6)ExitProcess(0);
        if(DeleteFileW(file)){MessageBoxW(nullptr,L"Vorschau entfernt.",title,64);ExitProcess(0);}
    }else{
        wchar_t temp[330]{};copyText(temp,file,330);add(temp,L".partial",330);
        H f=CreateFileW(temp,0x40000000,0,nullptr,1,128,nullptr);
        if(f!=H(-1)){
            U n=U(_binary_STAGE_exe_end-_binary_STAGE_exe_start),got=0;
            bool ok=WriteFile(f,_binary_STAGE_exe_start,n,&got,nullptr)&&n==got;
            CloseHandle(f);
            if(ok&&MoveFileExW(temp,file,exists?1:0)){
                MessageBoxW(nullptr,L"Im Startmenü unter „STAGE Desktop Preview“ öffnen. Zum Entfernen dieses Setup erneut starten.",title,64);
                ExitProcess(0);
            }
            DeleteFileW(temp);
        }
    }
    MessageBoxW(nullptr,L"Änderung fehlgeschlagen. STAGE schließen und Schreibrechte prüfen.",title,16);ExitProcess(1);
}
