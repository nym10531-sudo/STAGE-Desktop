"""Non-executing PE sanity checks for both Windows Preview binaries."""
import struct,hashlib
from pathlib import Path
dist=Path(__file__).resolve().parents[1]/'dist'
app=(dist/'STAGE.exe').read_bytes()
for name in ['STAGE.exe','STAGE-Setup.exe']:
    b=(dist/name).read_bytes()
    def read(o,fmt='<I'):return struct.unpack_from(fmt,b,o)[0]
    h=read(0x3c)
    assert b[:2]==b'MZ' and b[h:h+4]==b'PE\0\0'
    assert read(h+4,'<H')==0x8664 and read(h+24,'<H')==0x20b and read(h+92,'<H')==2
    table=h+24+read(h+20,'<H')
    sections=[]
    for i in range(read(h+6,'<H')):
        p=table+i*40
        size,addr,raw,off=struct.unpack_from('<4I',b,p+8)
        flags=read(p+36)
        assert not(flags&0x20000000 and flags&0x80000000)
        assert off+raw<=len(b) and addr+size<=read(h+80)
        sections.append((addr,raw,off,flags))
    def offset(rva,mask=0):
        for addr,raw,off,flags in sections:
            if addr<=rva<addr+raw and flags&mask==mask:return rva-addr+off
        raise AssertionError(hex(rva))
    offset(read(h+40),0x20000000)
    def text(off):return b[off:b.index(0,off)].decode('ascii')
    p=offset(read(h+144));imports=set()
    while read(p+12):
        dll=text(offset(read(p+12)))
        assert dll in {'msvcrt.dll','kernel32.dll','winmm.dll','user32.dll','gdi32.dll','shell32.dll','comdlg32.dll'}
        th=offset(read(p));iat=offset(read(p+16))
        while read(th,'<Q'):
            assert read(th,'<Q')==read(iat,'<Q')
            imports.add(text(offset(read(th,'<Q'))+2));th+=8;iat+=8
        p+=20
    if name=='STAGE.exe':
        assert {'waveInStart','waveInReset','waveOutWrite','GetOpenFileNameW','midiInStart','CreateWindowExW'}<=imports
    else:
        assert b.count(app)==1 and 'WriteFile' in imports
    print(name,len(imports),'imports',hashlib.sha256(b).hexdigest())
for part in ['Sample\0*.wav;*.aus;*.ksf\0\0','PCG\0*.stagedesk;*.zip;*.pcg\0\0','Set\0*.stagedesk\0\0']:
    assert part.encode('utf-16le') in app,part
print('UTF-16 file filters OK')
