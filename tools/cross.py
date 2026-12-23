"""Build both x64 PE files with Debian GCC 14 and GNU binutils (no network)."""
from pathlib import Path
import subprocess as sp,os
root=Path(__file__).resolve().parents[1]
dst=root/'dist'
temp=root/'build'/'cross'
for path in [dst,temp]:path.mkdir(exist_ok=True,parents=True)
os.chdir(temp)
def run(*a,**kw):sp.run(a,check=True,**kw)
imports={
 'kernel32':'MultiByteToWideChar CloseHandle CreateFileW CreateThread EnterCriticalSection ExitProcess GetFileSizeEx GetModuleHandleW InitializeCriticalSection LeaveCriticalSection QueryPerformanceCounter QueryPerformanceFrequency ReadFile Sleep WaitForSingleObject GetFileAttributesW WriteFile MoveFileExW DeleteFileW',
 'user32':'GetClientRect GetDC ReleaseDC EnableWindow SetFocus CreateMenu CreatePopupMenu AppendMenuW SetMenu DrawMenuBar CheckMenuItem ModifyMenuW PostMessageW GetKeyState DestroyWindow CreateWindowExW DefWindowProcW DispatchMessageW DrawTextW FillRect GetMessageW GetWindowTextW LoadCursorW MessageBoxW PostQuitMessage RegisterClassW SendMessageW SetTimer SetWindowTextW InvalidateRect ShowWindow TranslateMessage',
 'gdi32':'CreateFontW CreateSolidBrush DeleteObject SelectObject SetBkMode SetTextColor',
 'shell32':'SHGetFolderPathW',
 'comdlg32':'GetSaveFileNameW GetOpenFileNameW',
 'msvcrt':'ceil exp pow cos log log10 fabs floor sin fmod sqrt free malloc memcpy memmove memset memchr memcmp strlen',
 'winmm':'waveInGetNumDevs waveInGetDevCapsW waveInOpen waveInPrepareHeader waveInUnprepareHeader waveInAddBuffer waveInStart waveInStop waveInReset waveInClose midiOutPrepareHeader midiOutUnprepareHeader midiOutLongMsg midiOutGetNumDevs midiOutGetDevCapsW midiOutOpen midiOutShortMsg midiOutReset midiOutClose midiInClose midiInGetDevCapsW midiInGetNumDevs midiInOpen midiInReset midiInStart waveOutClose waveOutGetDevCapsW waveOutGetNumDevs waveOutOpen waveOutPrepareHeader waveOutReset waveOutUnprepareHeader waveOutWrite'
}
for lib,names in imports.items():
    # Generate import archives only. The temporary export stubs never ship.
    Path('exports.def').write_text('LIBRARY '+lib+'.dll\nEXPORTS\n'+'\n'.join(names.split())+'\n')
    Path('exports.s').write_text('.text\n'+''.join('.globl '+n+'\n'+n+': ret\n' for n in names.split()))
    run('as','exports.s','-o','exports.o')
    run('ld','-mi386pep','-shared','-o','exports.dll','--out-implib',lib+'.a','exports.def','exports.o')
def compile(source,name):
    run('g++','@tools/flags','-c',source,'-o',temp/name,cwd=root)
    out=sp.check_output(['readelf','-rW',name],text=True)
    for line in out.splitlines():
        if 'R_X86_64' in line and line.split()[2] not in ('R_X86_64_PC32','R_X86_64_PLT32'):raise ValueError(line)
def link(entry,path,*objects):
    run('ld','-mi386pep','-e',entry,'--subsystem','windows','--no-insert-timestamp','--stack','4194304,131072','-s','-o',path,*objects,*[s+'.a' for s in imports])
    run('objdump','-p',path,stdout=open(path+'.txt','w'))
    (dst/path).write_bytes(Path(path).read_bytes())
src=(root/'core/StageCore.cpp').read_text()
Path('clock.cpp').write_text(src[:src.index('int st_name_hint(')]+src[src.index('int st_zone_bounds('):])
compile(temp/'clock.cpp','clock.o')
compile('src/runtime.cpp','runtime.o')
modules=['CRC32','KorgImport','KronosPCG','YamahaAUS','YamahaAUSWriter','KorgSample','SoundFont','YamahaSTY','KronosSNG','KeyboardScale','LoopAnalysis','AudioTiming','SliceGrouping','SliceRender']
for name in modules:
    code=(root/('core/'+name+'.cpp')).read_text().replace('try{','if(true){').replace('catch(...)','else')
    code=code.replace("std::string needle=w.name+std::string(1,'\\0');",'std::string needle=w.name;needle.push_back(0);')
    if name=='KronosPCG':
        import re
        code=re.sub(r'for\(auto t:\{([^}]+)\}\)if\(tag\(p,t\)\)return true;return false;',lambda m:'return '+'||'.join('tag(p,'+t+')' for t in m[1].split(','))+';',code)
    code=code.replace('try {','if(true) {').replace('catch (...)','else')
    if name=='YamahaAUSWriter':
        code=code.replace("const char*names[]=", "const char names[][20]=").replace('internal="AST_stage_"+std::to_string(p.id);','internal="AST_stage_";internal+=std::to_string(p.id);')
    if name=='YamahaSTY':
        code=code.replace('std::set<std::string>', 'std::vector<std::string>').replace('names.insert(cur)','names.push_back(cur)').replace('casm.count(sections[i].name)','(std::find(casm.begin(),casm.end(),sections[i].name)!=casm.end())')
    if name=='KronosSNG':
        code=code.replace('out.assign(p,p+n);','out.clear();for(size_t i=0;i<n;++i)out.push_back(p[i]);')
        code=code.replace('title="STAGE Track "+std::to_string(track+1);','title="STAGE Track ";title+=std::to_string(track+1);')
        code=code.replace('prefix=std::string("SONG000\\\\ATRACK")+(number.size()==1?"0":"")+number+"\\\\";', 'prefix="SONG000\\\\ATRACK";if(number.size()==1)prefix+="0";prefix+=number;prefix+="\\\\";')
    path=temp/(name+'.cpp')
    path.write_text(code)
    compile(path,name+'.o')
compile('core/Metronome.cpp','Metronome.o')
compile('src/windows.cpp','windows.o')
link('stageMain','STAGE.exe','windows.o','clock.o','runtime.o','Metronome.o',*[n+'.o' for n in modules])
run('ld','-r','-b','binary','STAGE.exe','-o','payload.o')
run('objcopy','--rename-section','.data=.rdata,alloc,load,readonly,data,contents','payload.o')
compile('src/install.cpp','install.o')
link('stageMain','STAGE-Setup.exe','install.o','payload.o')
