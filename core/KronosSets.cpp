#include "StageCore.h"
#include <cstring>
#include <cstdio>
#include <cctype>
#include <vector>
#include <string>
#include <set>
#include <algorithm>
// Kronos Sets: Set Lists, Combi timbres, Program references and a
// dependency-aware transfer between two PCG files.
// Layout facts (chunk framing, bank IDs, SDB1/SBK1 slot layout, Combi timbre
// block at 4802/188, raw program bank codes, HD-1 zone references) follow the
// reverse-engineered format notes of the DIY KORG KRONOS EDITOR project and
// KORG's own SetList / CombiAndSongTimbreSet tables. Facts only, no code taken;
// see Docs/PCG_ATTRIBUTION.md. Unknown chunks and bytes are preserved.
namespace {
uint32_t be32(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
bool is(const uint8_t*p,const char*t){return std::memcmp(p,t,4)==0;}
bool containerTag(const uint8_t*p){for(auto t:{"PCG1","PRG1","CMB1","DKT1","WSQ1","SLS1","SLD1","STL1","DPI1","DPS1"})if(is(p,t))return true;return false;}
struct Leaf{size_t off,size;};
struct Model{
    const uint8_t*p=nullptr;size_t n=0;
    long prog[20],combi[14];      // leaf chunk offsets, -1 = absent
    long sdb=-1,sbk=-1;
    long kit[8],wseq[8];          // Drum Kit / Wave Sequence banks: 0 = INT, 1+k = USER-A+k
    Model(){for(auto&x:prog)x=-1;for(auto&x:combi)x=-1;for(auto&x:kit)x=-1;for(auto&x:wseq)x=-1;}
};
int programIndexFromID(uint32_t id){
    if(id<=4)return int(id);
    if(id==0x8000)return 5;
    if(id>=0x20000 && id<0x20000+14)return 6+int(id-0x20000);
    return -1;
}
int dwIndexFromID(uint32_t id){
    if(id==0)return 0;
    if(id>=0x20000 && id<0x20000+7)return 1+int(id-0x20000);
    return -1;
}
int combiIndexFromID(uint32_t id){
    if(id<=6)return int(id);
    if(id>=0x20000 && id<0x20000+7)return 7+int(id-0x20000);
    return -1;
}
bool walk(const uint8_t*p,size_t begin,size_t end,int depth,Model&m){
    if(depth>8)return false;
    for(size_t o=begin;o<end;){
        if(end-o<12)return false;
        size_t size=be32(p+o+4);if(size>end-o-12)return false;
        const uint8_t*c=p+o+12;
        if(containerTag(p+o)){if(!walk(p,o+12,o+12+size,depth+1,m))return false;}
        else if(is(p+o,"PBK1")||is(p+o,"MBK1")||is(p+o,"CBK1")||is(p+o,"SDB1")||is(p+o,"SBK1")||is(p+o,"DBK1")||is(p+o,"WBK1")){
            if(size<12)return false;
            uint32_t count=be32(c),each=be32(c+4),id=be32(c+8);
            if(each==0||size_t(count)>(size-12)/each||12+size_t(count)*each!=size)return false;
            if(is(p+o,"DBK1")||is(p+o,"WBK1")){
                int k=dwIndexFromID(id);long*slot=is(p+o,"DBK1")?m.kit:m.wseq;
                if(k>=0 && count>0 && count<=256 && each>=24 && slot[k]<0)slot[k]=long(o);
            }
            else if(is(p+o,"CBK1")){int k=combiIndexFromID(id);if(k>=0 && count==128 && each>=4802+16*188 && m.combi[k]<0)m.combi[k]=long(o);}
            else if(is(p+o,"SDB1")){if(count==128 && each==129*28)m.sdb=long(o);}
            else if(is(p+o,"SBK1")){if(count==128 && each>=24+128*542)m.sbk=long(o);}
            else {int k=programIndexFromID(id);if(k>=0 && count==128 && each>=2600 && m.prog[k]<0)m.prog[k]=long(o);}
        }
        o+=12+size;
    }
    return true;
}
bool load(const uint8_t*p,size_t n,Model&m){
    if(!p||n<28||n>128*1024*1024||!is(p,"KORG")||p[4]!=0x68||!is(p+16,"PCG1")||size_t(be32(p+20))!=n-28)return false;
    m.p=p;m.n=n;return walk(p,16,n,0,m);
}
const uint8_t*content(const Model&m,long leaf){return m.p+leaf+12;}
uint32_t recSize(const Model&m,long leaf){return be32(content(m,leaf)+4);}
const uint8_t*record(const Model&m,long leaf,int r){return content(m,leaf)+12+size_t(r)*recSize(m,leaf);}
void fixsum(uint8_t*p,long leaf){
    if(p[8]==0)return; // no checksums in files without the checksum flag
    size_t size=be32(p+leaf+4);uint8_t s=0;const uint8_t*c=p+leaf+12;
    for(size_t i=0;i<size;++i)s=uint8_t(s+c[i]);
    p[leaf+11]=s;
}
long progLeaf(const Model&m,int bank){return bank>=0&&bank<20?m.prog[bank]:-1;}
long combiLeaf(const Model&m,int bank){return bank>=0&&bank<14?m.combi[bank]:-1;}
long leafOf(const Model&m,int kind,int bank){return kind==0?progLeaf(m,bank):kind==1?combiLeaf(m,bank):-1;}
// Raw program bank code (Combi timbres, Set List slots) <-> stored bank index.
int codeToIndex(int code){if(code>=0&&code<=5)return code;if(code>=17&&code<=30)return code-11;return -1;}
int indexToCode(int index){if(index>=0&&index<=5)return index;if(index>=6&&index<=19)return index+11;return -1;}
std::string nameOf(const uint8_t*r){
    std::string s(reinterpret_cast<const char*>(r),24);
    size_t z=s.find('\0');if(z!=std::string::npos)s.resize(z);
    while(!s.empty()&&s.back()==' ')s.pop_back();
    return s;
}
std::string lower(std::string s){for(auto&c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
bool initName(const std::string&name){
    std::string l=lower(name);
    return l.empty()||l.find("init prog")!=std::string::npos||l.find("init combi")!=std::string::npos||l=="init"||
           l.find("init drum")!=std::string::npos||l.find("init kit")!=std::string::npos||l.find("init wave")!=std::string::npos;
}
void writeName(uint8_t*r,const std::string&name){std::memset(r,0,24);std::memcpy(r,name.data(),name.size()<24?name.size():24);}
// SBK1 slot / SDB1 name addresses.
const size_t kSlotStride=542;
uint8_t*slotPtr(uint8_t*p,const Model&m,int list,int slot){
    return p+m.sbk+12+12+size_t(list)*recSize(m,m.sbk)+24+size_t(slot)*kSlotStride;
}
const uint8_t*slotPtr(const Model&m,int list,int slot){
    return m.p+m.sbk+12+12+size_t(list)*recSize(m,m.sbk)+24+size_t(slot)*kSlotStride;
}
uint8_t*sdbName(uint8_t*p,const Model&m,int list,int record){
    return p+m.sdb+12+12+size_t(list)*recSize(m,m.sdb)+size_t(record)*28;
}
bool slotRef(const uint8_t*q,int&kind,int&bank,int&number){
    int type=q[24]&3;number=q[26];
    if(type==0){kind=1;bank=q[25]&31;return bank<14;}
    if(type==1){kind=0;bank=codeToIndex(q[25]&31);return bank>=0;}
    return false;
}
// Every stored Program/Combi a Combi timbre or Set List slot points at.
void references(const Model&m,std::set<long>&programs,std::set<long>&combis){
    for(int b=0;b<14;++b){long leaf=m.combi[b];if(leaf<0)continue;
        for(int r=0;r<128;++r){const uint8_t*rec=record(m,leaf,r);
            for(int t=0;t<16;++t){const uint8_t*tb=rec+4802+t*188;
                if(tb[0]==0&&tb[1]==0&&(tb[2]>>5)==0)continue;
                int idx=codeToIndex(tb[1]);if(idx>=0&&tb[0]<128)programs.insert(long(idx)*128+tb[0]);
            }
        }
    }
    if(m.sbk<0)return;
    for(int l=0;l<128;++l)for(int s=0;s<128;++s){
        const uint8_t*q=slotPtr(m,l,s);if(q[0]==0)continue;
        int kind,bank,number;if(!slotRef(q,kind,bank,number)||number>127)continue;
        (kind==0?programs:combis).insert(long(bank)*128+number);
    }
}
// Drum Kits / Wave Sequences are numbered absolutely: Drum Kits INT 0-39,
// then 16 per USER bank; Wave Sequences INT 0-149, then 32 per USER bank.
// kind 2 = Drum Kit, 3 = Wave Sequence
const long*dwLeaves(const Model&m,int kind){return kind==2?m.kit:m.wseq;}
int dwBase(int kind,int bank){if(bank==0)return 0;return kind==2?40+16*(bank-1):150+32*(bank-1);}
int dwCapacity(int kind,int bank){return bank==0?(kind==2?40:150):(kind==2?16:32);}
uint32_t recCount(const Model&m,long leaf){return be32(content(m,leaf));}
// Absolute number -> (bank, record). false when the file does not hold it.
bool dwLocate(const Model&m,int kind,int absolute,int&bank,int&rec){
    const long*l=dwLeaves(m,kind);
    for(int b=0;b<8;++b){if(l[b]<0)continue;int base=dwBase(kind,b);
        int count=int(recCount(m,l[b]));if(count>dwCapacity(kind,b))count=dwCapacity(kind,b);
        if(absolute>=base&&absolute<base+count){bank=b;rec=absolute-base;return true;}}
    return false;
}
// HD-1 Program -> Drum Kit / Wave Sequence fields (offsets of the MS Number, LE).
bool hd1(const uint8_t*tag,uint32_t size){return std::memcmp(tag,"PBK1",4)==0&&size>=3240+8*22;}
void dwFields(const uint8_t*r,std::vector<std::pair<int,size_t>>&out){
    out.clear();int mode=r[2558]&7;
    if(mode==2||mode==5){out.push_back({2,2774+18});if(mode==5)out.push_back({2,3240+18});return;}
    int oscs=mode==1?2:1;
    for(int o=0;o<oscs;++o)for(int z=0;z<8;++z){size_t zone=(o?3240:2774)+size_t(z)*22;
        if((r[zone]&3)==2)out.push_back({3,zone+18});}
}
void dwReferences(const Model&m,std::set<long>&kits,std::set<long>&waves){
    std::vector<std::pair<int,size_t>> f;
    for(int b=0;b<20;++b){long leaf=m.prog[b];if(leaf<0||!hd1(m.p+leaf,recSize(m,leaf)))continue;
        for(int r=0;r<128;++r){const uint8_t*rec=record(m,leaf,r);dwFields(rec,f);
            for(auto&x:f)(x.first==2?kits:waves).insert(rec[x.second]|rec[x.second+1]<<8);}}
}
bool sameIgnoringName(const uint8_t*a,const uint8_t*b,size_t size){return std::memcmp(a+24,b+24,size-24)==0;}
bool nameTaken(const Model&m,int kind,const std::string&name){
    for(int b=0;b<(kind==0?20:14);++b){long leaf=leafOf(m,kind,b);if(leaf<0)continue;
        for(int r=0;r<128;++r)if(nameOf(record(m,leaf,r))==name)return true;}
    return false;
}
std::string freeName(const Model&m,int kind,const std::string&base){
    if(!nameTaken(m,kind,base))return base;
    for(int k=2;k<100;++k){
        std::string suffix=" "+std::to_string(k),stem=base.substr(0,24-suffix.size());
        while(!stem.empty()&&stem.back()==' ')stem.pop_back();
        if(!nameTaken(m,kind,stem+suffix))return stem+suffix;
    }
    return base;
}
struct Transfer{
    uint8_t*t;size_t tn;const uint8_t*s;size_t sn;STKxTransfer*out;int preferred;
    int forceKind=-1;long forceAt=-1; // overwrite this target record with the top-level sound
    std::vector<std::pair<long,long>> mapped[2]; // source key -> target key, per run
    bool find(int kind,long key,long&value){for(auto&e:mapped[kind])if(e.first==key){value=e.second;return true;}return false;}
    // Place one record. Returns target key bank*128+number or <0 error.
    long place(int kind,const uint8_t*rec,uint32_t size,const uint8_t*tagOf){
        Model tm;if(!load(t,tn,tm))return -10;
        // 0. the user chose to overwrite an existing sound with the new settings
        if(forceKind==kind&&forceAt>=0){
            long at=forceAt;forceAt=-1;forceKind=-1;
            long leaf=leafOf(tm,kind,int(at/128));
            if(leaf<0||recSize(tm,leaf)!=size||!is(t+leaf,reinterpret_cast<const char*>(tagOf)))return -2;
            uint8_t*dst=t+leaf+12+12+size_t(at%128)*size;
            std::memmove(dst,rec,size);fixsum(t,leaf);
            if(out)out->copied++;
            return at;
        }
        // 1. identical sound already present (name ignored, free slots ignored)
        for(int b=0;b<(kind==0?20:14);++b){long leaf=leafOf(tm,kind,b);
            if(leaf<0||recSize(tm,leaf)!=size||!is(t+leaf,reinterpret_cast<const char*>(tagOf)))continue;
            for(int r=0;r<128;++r){const uint8_t*x=record(tm,leaf,r);
                if(!initName(nameOf(x))&&sameIgnoringName(x,rec,size)){if(out)out->reused++;return long(b)*128+r;}
            }
        }
        // 2. free USER slot, preferred bank first
        std::set<long> usedP,usedC;references(tm,usedP,usedC);
        auto&used=kind==0?usedP:usedC;
        std::vector<int> order;
        int firstUser=kind==0?6:7,banks=kind==0?20:14;
        if(preferred>=0&&preferred<banks)order.push_back(preferred);
        for(int b=firstUser;b<banks;++b)if(b!=preferred)order.push_back(b);
        bool anyBank=false;
        for(int b:order){long leaf=leafOf(tm,kind,b);
            if(leaf<0||recSize(tm,leaf)!=size||!is(t+leaf,reinterpret_cast<const char*>(tagOf)))continue;
            anyBank=true;
            for(int r=0;r<128;++r){
                if(used.count(long(b)*128+r))continue;
                const uint8_t*x=record(tm,leaf,r);if(!initName(nameOf(x)))continue;
                std::string name=nameOf(rec);if(name.empty())name=kind==0?"Program":"Combi";
                std::string unique=freeName(tm,kind,name);
                if(unique!=name&&out)out->renamed++;
                uint8_t*dst=t+leaf+12+12+size_t(r)*size;
                std::memmove(dst,rec,size);writeName(dst,unique);fixsum(t,leaf);
                if(out)out->copied++;
                return long(b)*128+r;
            }
        }
        return anyBank?-1:-2;
    }
    std::vector<std::pair<long,long>> dwMapped[2];
    // Drum Kit / Wave Sequence: keep, reuse, or copy into a free USER slot.
    long dw(int kind,int absolute){
        auto&cache=dwMapped[kind-2];
        for(auto&e:cache)if(e.first==absolute)return e.second;
        Model sm,tm;if(!load(s,sn,sm)||!load(t,tn,tm))return -10;
        int sb,sr;
        if(!dwLocate(sm,kind,absolute,sb,sr)){if(out)out->external++;cache.push_back({absolute,absolute});return absolute;}
        long sl=dwLeaves(sm,kind)[sb];uint32_t size=recSize(sm,sl);const uint8_t*rec=record(sm,sl,sr);
        const long*tl=dwLeaves(tm,kind);
        int tb,tr;
        // same number already holds the same record
        if(dwLocate(tm,kind,absolute,tb,tr)&&recSize(tm,tl[tb])==size&&std::memcmp(record(tm,tl[tb],tr),rec,size)==0){
            if(out)out->reused++;
            cache.push_back({absolute,absolute});
            return absolute;
        }
        // identical content elsewhere
        for(int b=0;b<8;++b){if(tl[b]<0||recSize(tm,tl[b])!=size)continue;
            int count=std::min<int>(int(recCount(tm,tl[b])),dwCapacity(kind,b));
            for(int r=0;r<count;++r){const uint8_t*x=record(tm,tl[b],r);
                if(!initName(nameOf(x))&&sameIgnoringName(x,rec,size)){long v=dwBase(kind,b)+r;if(out)out->reused++;cache.push_back({absolute,v});return v;}}}
        // a free USER slot, not played by any Program of the target
        std::set<long> kits,waves;dwReferences(tm,kits,waves);auto&used=kind==2?kits:waves;
        bool anyBank=false;
        for(int b=1;b<8;++b){if(tl[b]<0||recSize(tm,tl[b])!=size)continue;anyBank=true;
            int count=std::min<int>(int(recCount(tm,tl[b])),dwCapacity(kind,b));
            for(int r=0;r<count;++r){long v=dwBase(kind,b)+r;
                if(used.count(v)||!initName(nameOf(record(tm,tl[b],r))))continue;
                uint8_t*dst=t+tl[b]+24+size_t(r)*size;std::memmove(dst,rec,size);
                std::string name=nameOf(rec);if(name.empty())name=kind==2?"Drum Kit":"Wave Sequence";
                writeName(dst,name);fixsum(t,tl[b]);
                if(out){out->copied++;if(kind==2)out->kits++;else out->wave_sequences++;}
                cache.push_back({absolute,v});return v;}}
        return anyBank?-1:-2;
    }
    long program(int bank,int number){
        long key=long(bank)*128+number,v;
        if(find(0,key,v))return v;
        Model sm;if(!load(s,sn,sm))return -10;
        long leaf=progLeaf(sm,bank);if(leaf<0||number<0||number>127)return -3;
        uint32_t size=recSize(sm,leaf);
        std::vector<uint8_t> rec(record(sm,leaf,number),record(sm,leaf,number)+size);
        if(hd1(s+leaf,size)&&!initName(nameOf(rec.data()))){
            std::vector<std::pair<int,size_t>> f;dwFields(rec.data(),f);
            for(auto&x:f){int absolute=rec[x.second]|rec[x.second+1]<<8;
                long nv=dw(x.first,absolute);if(nv<0)return nv;
                rec[x.second]=uint8_t(nv&255);rec[x.second+1]=uint8_t(nv>>8);}
        }
        long r=place(0,rec.data(),size,s+leaf);
        if(r>=0)mapped[0].push_back({key,r});
        return r;
    }
    long combi(int bank,int number){
        long key=long(bank)*128+number,v;
        if(find(1,key,v))return v;
        Model sm;if(!load(s,sn,sm))return -10;
        long leaf=combiLeaf(sm,bank);if(leaf<0||number<0||number>127)return -3;
        uint32_t size=recSize(sm,leaf);
        std::vector<uint8_t> rec(record(sm,leaf,number),record(sm,leaf,number)+size);
        for(int t16=0;t16<16;++t16){uint8_t*tb=rec.data()+4802+t16*188;
            if(tb[0]==0&&tb[1]==0&&(tb[2]>>5)==0)continue;
            int idx=codeToIndex(tb[1]);
            if(idx<0){continue;}                      // GM / g(n): fixed content of the unit
            if(progLeaf(sm,idx)<0||tb[0]>127){if(out)out->unresolved++;continue;} // points into the unit
            long r=program(idx,tb[0]);
            if(r<0)return r;
            tb[0]=uint8_t(r%128);tb[1]=uint8_t(indexToCode(int(r/128)));
        }
        long r=place(1,rec.data(),size,s+leaf);
        if(r>=0)mapped[1].push_back({key,r});
        return r;
    }
};
bool validName(const char*name,size_t limit){
    if(!name)return false;
    size_t n=0;
    while(n<=limit&&name[n]){if(name[n]<32||name[n]>126)return false;++n;}
    return n<=limit;
}
}

extern "C" int st_kx_bank(const uint8_t*p,size_t n,int kind,int bank){
    Model m;if(!load(p,n,m))return -1;
    long leaf=leafOf(m,kind,bank);if(leaf<0)return 0;
    return is(p+leaf,"PBK1")?1:is(p+leaf,"MBK1")?2:3;
}
extern "C" int st_kx_has_setlists(const uint8_t*p,size_t n){Model m;return load(p,n,m)&&m.sdb>=0&&m.sbk>=0?1:0;}
namespace {
void fillEntry(const Model&m,const uint8_t*p,long leaf,int kind,int bank,int number,const std::set<long>&used,STKxEntry*e){
    const uint8_t*r=record(m,leaf,number);std::memset(e,0,sizeof(*e));
    std::string name=nameOf(r);std::memcpy(e->name,name.data(),name.size());
    size_t catOffset=kind==0?2568:4790;
    if(recSize(m,leaf)>catOffset){e->category=r[catOffset]&31;e->sub_category=(r[catOffset]>>5)&7;}
    else e->category=-1;
    e->engine=is(p+leaf,"PBK1")?1:is(p+leaf,"MBK1")?2:0;
    e->free=initName(name)?1:0;
    e->used=used.count(long(bank)*128+number)?1:0;
    e->drum_kit[0]=-1;e->drum_kit[1]=-1;
    if(kind==1){for(int t=0;t<16;++t){const uint8_t*tb=r+4802+t*188;
        e->timbre_program[t]=tb[0];e->timbre_bank[t]=tb[1];e->timbre_status[t]=(tb[2]>>5)&7;
        e->timbre_channel[t]=tb[2]&31;e->timbre_volume[t]=tb[5];}}
    if(kind==0&&e->engine==1&&recSize(m,leaf)>=3240+8*22){
        int mode=r[2558]&7;e->osc_mode=mode;
        if(mode==2||mode==5){
            e->drum_kit[0]=r[2774+18]|r[2774+19]<<8;
            if(mode==5)e->drum_kit[1]=r[3240+18]|r[3240+19]<<8;
            return;
        }
        int oscs=mode==1?2:1;
        for(int o=0;o<oscs;++o)for(int z=0;z<8;++z){
            const uint8_t*zone=r+(o?3240:2774)+z*22;int type=zone[0]&3;
            if(type==2){if(e->wave_sequences<8)e->wave_sequence[e->wave_sequences++]=zone[18]|zone[19]<<8;continue;}
            if(type!=1)continue;
            const uint8_t*u=zone+1;
            bool legacy=std::memcmp(u,"KORG",4)==0&&u[12]=='M'&&u[13]=='S';
            if(legacy){int b=(u[15]>>1)&127;if(b==1)e->sampling_ram=1;else if(b>1)e->exs=1;continue;}
            uint8_t id[16];std::memcpy(id,u,16);id[15]&=0xfe;
            bool known=false;for(int k=0;k<e->user_banks;++k)if(std::memcmp(e->user_bank[k],id,16)==0)known=true;
            if(!known&&e->user_banks<4){std::memcpy(e->user_bank[e->user_banks],id,16);e->user_banks++;}
        }
    }
}
}
extern "C" int st_kx_entry(const uint8_t*p,size_t n,int kind,int bank,int number,STKxEntry*e){
    Model m;if(!e||!load(p,n,m)||number<0||number>127)return 0;
    long leaf=leafOf(m,kind,bank);if(leaf<0)return 0;
    std::set<long> up,uc;references(m,up,uc);
    fillEntry(m,p,leaf,kind,bank,number,kind==0?up:uc,e);return 1;
}
// All 128 entries of one bank in one pass.
extern "C" int st_kx_list(const uint8_t*p,size_t n,int kind,int bank,STKxEntry*out,size_t capacity){
    Model m;if(!out||capacity<128||!load(p,n,m))return 0;
    long leaf=leafOf(m,kind,bank);if(leaf<0)return 0;
    std::set<long> up,uc;references(m,up,uc);
    for(int r=0;r<128;++r)fillEntry(m,p,leaf,kind,bank,r,kind==0?up:uc,out+r);
    return 128;
}
extern "C" int st_kx_setlist_name(const uint8_t*p,size_t n,int list,char*out,size_t capacity){
    Model m;if(!out||capacity<25||!load(p,n,m)||m.sdb<0||list<0||list>127)return 0;
    std::string name=nameOf(m.p+m.sdb+24+size_t(list)*recSize(m,m.sdb));
    std::memset(out,0,capacity);std::memcpy(out,name.data(),name.size());return 1;
}
extern "C" int st_kx_setlist_rename(uint8_t*p,size_t n,int list,const char*name){
    Model m;if(!validName(name,24)||!name[0]||!load(p,n,m)||m.sdb<0||m.sbk<0||list<0||list>127)return 0;
    std::string s(name);
    writeName(sdbName(p,m,list,0),s);
    writeName(p+m.sbk+24+size_t(list)*recSize(m,m.sbk),s);
    fixsum(p,m.sdb);fixsum(p,m.sbk);return 1;
}
extern "C" int st_kx_slot_get(const uint8_t*p,size_t n,int list,int slot,STKxSlot*out){
    Model m;if(!out||!load(p,n,m)||m.sbk<0||list<0||list>127||slot<0||slot>127)return 0;
    const uint8_t*q=slotPtr(m,list,slot);std::memset(out,0,sizeof(*out));
    std::string name=nameOf(q);std::memcpy(out->name,name.data(),name.size());
    out->type=q[24]&3;out->color=((q[24]>>2)&15)+1;
    out->font=((q[29]>>4)&1)*4+((q[24]>>6)&3);
    out->bank=q[25]&31;out->number=q[26];out->hold=q[27];out->volume=q[28];
    int t=((q[25]>>5)&7)<<3|((q[29]>>5)&7);out->transpose=t>=32?t-64:t;
    out->track=q[29]&15;
    size_t len=0;while(len<512&&q[30+len])++len;std::memcpy(out->comment,q+30,len);
    out->empty=q[0]==0?1:0;
    return 1;
}
namespace {
bool validSlot(const STKxSlot*in){
    if(!in||!validName(in->name,24)||in->type<0||in->type>2||in->color<1||in->color>16||in->font<0||in->font>4||
       in->bank<0||in->bank>30||in->number<0||in->number>127||in->hold<0||in->hold>22||in->volume<0||in->volume>127||
       in->transpose<-24||in->transpose>24||in->track<0||in->track>15)return false;
    for(size_t i=0;i<512&&in->comment[i];++i){unsigned char c=static_cast<unsigned char>(in->comment[i]);if((c<32&&c!='\r'&&c!='\n')||c>126)return false;}
    return true;
}
void writeSlot(uint8_t*p,const Model&m,int list,int slot,const STKxSlot*in){
    uint8_t*q=slotPtr(p,m,list,slot);
    std::string name(in->name);writeName(q,name);
    unsigned t=unsigned(in->transpose&63);
    q[24]=uint8_t((in->type&3)|((in->color-1)&15)<<2|(in->font&3)<<6);
    q[25]=uint8_t((in->bank&31)|((t>>3)&7)<<5);
    q[26]=uint8_t(in->number);q[27]=uint8_t(in->hold);q[28]=uint8_t(in->volume);
    q[29]=uint8_t((in->track&15)|((in->font>>2)&1)<<4|(t&7)<<5);
    std::memset(q+30,0,512);size_t len=0;while(len<512&&in->comment[len])++len;std::memcpy(q+30,in->comment,len);
    writeName(sdbName(p,m,list,slot+1),name);
}
}
extern "C" int st_kx_slot_set(uint8_t*p,size_t n,int list,int slot,const STKxSlot*in){
    Model m;if(!validSlot(in)||!load(p,n,m)||m.sbk<0||m.sdb<0||list<0||list>127||slot<0||slot>127)return 0;
    writeSlot(p,m,list,slot,in);fixsum(p,m.sdb);fixsum(p,m.sbk);return 1;
}
extern "C" int st_kx_slot_move(uint8_t*p,size_t n,int list,int from,int to){
    Model m;if(!load(p,n,m)||m.sbk<0||m.sdb<0||list<0||list>127||from<0||from>127||to<0||to>127)return 0;
    if(from==to)return 1;
    uint8_t*base=slotPtr(p,m,list,0);uint8_t*names=sdbName(p,m,list,1);
    std::vector<uint8_t> slot(base+size_t(from)*kSlotStride,base+size_t(from+1)*kSlotStride);
    std::vector<uint8_t> name(names+size_t(from)*28,names+size_t(from+1)*28);
    if(from<to){
        std::memmove(base+size_t(from)*kSlotStride,base+size_t(from+1)*kSlotStride,size_t(to-from)*kSlotStride);
        std::memmove(names+size_t(from)*28,names+size_t(from+1)*28,size_t(to-from)*28);
    }else{
        std::memmove(base+size_t(to+1)*kSlotStride,base+size_t(to)*kSlotStride,size_t(from-to)*kSlotStride);
        std::memmove(names+size_t(to+1)*28,names+size_t(to)*28,size_t(from-to)*28);
    }
    std::memcpy(base+size_t(to)*kSlotStride,slot.data(),kSlotStride);
    std::memcpy(names+size_t(to)*28,name.data(),28);
    fixsum(p,m.sdb);fixsum(p,m.sbk);return 1;
}
extern "C" int st_kx_slot_clear(uint8_t*p,size_t n,int list,int slot){
    STKxSlot s;std::memset(&s,0,sizeof(s));s.type=1;s.color=1;s.hold=6;s.volume=127;
    return st_kx_slot_set(p,n,list,slot,&s);
}
extern "C" int st_kx_transfer(uint8_t*t,size_t tn,const uint8_t*s,size_t sn,int kind,int bank,int number,int preferred,STKxTransfer*out){
    Model tm,sm;if(!load(t,tn,tm)||!load(s,sn,sm)||(kind!=0&&kind!=1))return -10;
    if(out){std::memset(out,0,sizeof(*out));}
    Transfer tr{t,tn,s,sn,out,preferred,-1,-1,{},{}};
    long r=kind==0?tr.program(bank,number):tr.combi(bank,number);
    if(r<0)return int(r);
    if(out){out->bank=int(r/128);out->number=int(r%128);}
    return 1;
}
extern "C" int st_kx_transfer_slot(uint8_t*t,size_t tn,const uint8_t*s,size_t sn,int list,int slot,int target_list,int target_slot,STKxTransfer*out){
    Model tm,sm;if(!load(t,tn,tm)||!load(s,sn,sm)||sm.sbk<0||tm.sbk<0||tm.sdb<0)return -10;
    if(list<0||list>127||slot<0||slot>127||target_list<0||target_list>127||target_slot<0||target_slot>127)return -10;
    STKxSlot value;if(!st_kx_slot_get(s,sn,list,slot,&value))return -10;
    if(out)std::memset(out,0,sizeof(*out));
    int kind,bank,number;
    const uint8_t*q=slotPtr(sm,list,slot);
    if(!value.empty&&slotRef(q,kind,bank,number)&&leafOf(sm,kind,bank)>=0){
        Transfer tr{t,tn,s,sn,out,-1,-1,-1,{},{}};
        long r=kind==0?tr.program(bank,number):tr.combi(bank,number);
        if(r<0)return int(r);
        value.bank=kind==0?indexToCode(int(r/128)):int(r/128);value.number=int(r%128);
        if(out){out->bank=int(r/128);out->number=int(r%128);}
    } else if(!value.empty&&out) out->unresolved++;
    if(!st_kx_slot_set(t,tn,target_list,target_slot,&value))return -10;
    // keep the bytes this app does not model (nothing beyond 542 per slot)
    return 1;
}
extern "C" int st_kx_blank(uint8_t*p,size_t n,int clear_user){
    Model m;if(!load(p,n,m))return 0;
    if(m.sbk>=0&&m.sdb>=0){
        STKxSlot empty;std::memset(&empty,0,sizeof(empty));empty.type=1;empty.color=1;empty.hold=6;empty.volume=127;
        for(int l=0;l<128;++l){
            char name[25];std::snprintf(name,sizeof(name),"Set List %03d",l);
            writeName(sdbName(p,m,l,0),name);writeName(p+m.sbk+24+size_t(l)*recSize(m,m.sbk),name);
            for(int s=0;s<128;++s)writeSlot(p,m,l,s,&empty);
        }
        fixsum(p,m.sdb);fixsum(p,m.sbk);
    }
    if(!clear_user)return 1;
    for(int kind=0;kind<2;++kind){
        int first=kind==0?6:7,banks=kind==0?20:14;
        for(int b=first;b<banks;++b){long leaf=leafOf(m,kind,b);if(leaf<0)continue;
            uint32_t size=recSize(m,leaf);
            // A real Init record of the same engine and size is used as template when present.
            const uint8_t*tpl=nullptr;
            for(int bb=0;bb<banks&&!tpl;++bb){long l2=leafOf(m,kind,bb);
                if(l2<0||recSize(m,l2)!=size||std::memcmp(p+l2,p+leaf,4)!=0)continue;
                for(int r=0;r<128;++r){std::string nm=lower(nameOf(record(m,l2,r)));
                    if(nm.find("init prog")!=std::string::npos||nm.find("init combi")!=std::string::npos){tpl=record(m,l2,r);break;}}
            }
            std::vector<uint8_t> copy;if(tpl)copy.assign(tpl,tpl+size);
            for(int r=0;r<128;++r){uint8_t*dst=p+leaf+24+size_t(r)*size;
                if(tpl)std::memcpy(dst,copy.data(),size);
                writeName(dst,kind==0?"Init Program":"Init Combi");
                if(kind==1){for(int t=0;t<16;++t){uint8_t*tb=dst+4802+t*188;tb[0]=0;tb[1]=0;tb[2]=uint8_t(tb[2]&31);}}
            }
            fixsum(p,leaf);
        }
    }
    // USER Drum Kits / Wave Sequences no Program plays any more become free.
    std::set<long> kits,waves;dwReferences(m,kits,waves);
    for(int kind=2;kind<4;++kind){const long*l=dwLeaves(m,kind);auto&used=kind==2?kits:waves;
        for(int b=1;b<8;++b){if(l[b]<0)continue;uint32_t size=recSize(m,l[b]);
            int count=std::min<int>(int(recCount(m,l[b])),dwCapacity(kind,b));
            for(int r=0;r<count;++r)if(!used.count(dwBase(kind,b)+r))writeName(p+l[b]+24+size_t(r)*size,kind==2?"Init Drum Kit":"Init Wave Seq");
            fixsum(p,l[b]);}}
    return 1;
}
extern "C" int st_kx_dw_count(const uint8_t*p,size_t n,int kind,int*referenced,int*missing){
    Model m;if((kind!=2&&kind!=3)||!load(p,n,m))return -1;
    int stored=0;const long*l=dwLeaves(m,kind);
    for(int b=0;b<8;++b)if(l[b]>=0)stored+=std::min<int>(int(recCount(m,l[b])),dwCapacity(kind,b));
    std::set<long> kits,waves;dwReferences(m,kits,waves);auto&used=kind==2?kits:waves;
    int miss=0;for(long v:used){int b,r;if(!dwLocate(m,kind,int(v),b,r))++miss;}
    if(referenced)*referenced=int(used.size());
    if(missing)*missing=miss;
    return stored;
}
// Drum Kit / Wave Sequence sample banks are not decoded field by field. A
// loaded KSC's bank UUID is searched in the records the Programs play; the
// stereo flag (lowest bit of the last byte) is ignored.
extern "C" int st_kx_dw_uses(const uint8_t*p,size_t n,int kind,const uint8_t*uuid){
    Model m;if((kind!=2&&kind!=3)||!uuid||!load(p,n,m))return -1;
    bool blank=true;for(int i=0;i<16;++i)if(uuid[i])blank=false;
    if(blank)return 0; // an empty UUID would match any padding
    std::set<long> kits,waves;dwReferences(m,kits,waves);auto&used=kind==2?kits:waves;
    int found=0;
    for(long v:used){int b,r;if(!dwLocate(m,kind,int(v),b,r))continue;
        long leaf=dwLeaves(m,kind)[b];uint32_t size=recSize(m,leaf);const uint8_t*rec=record(m,leaf,r);
        for(uint32_t i=24;i+16<=size;++i)
            if(std::memcmp(rec+i,uuid,15)==0&&((rec[i+15]^uuid[15])&0xfe)==0){++found;break;}
    }
    return found;
}
extern "C" int st_kx_free_count(const uint8_t*p,size_t n,int kind,int bank){
    Model m;if(!load(p,n,m))return -1;long leaf=leafOf(m,kind,bank);if(leaf<0)return -1;
    std::set<long> up,uc;references(m,up,uc);auto&used=kind==0?up:uc;int free=0;
    for(int r=0;r<128;++r)if(initName(nameOf(record(m,leaf,r)))&&!used.count(long(bank)*128+r))++free;
    return free;
}
// Groups of identical sounds (name ignored). Returns number of extra copies.
extern "C" int st_kx_duplicates(const uint8_t*p,size_t n,int kind){
    Model m;if(!load(p,n,m))return -1;int dup=0;
    std::vector<const uint8_t*> seen;std::vector<uint32_t> sizes;
    for(int b=0;b<(kind==0?20:14);++b){long leaf=leafOf(m,kind,b);if(leaf<0)continue;uint32_t size=recSize(m,leaf);
        for(int r=0;r<128;++r){const uint8_t*x=record(m,leaf,r);if(initName(nameOf(x)))continue;
            bool found=false;for(size_t i=0;i<seen.size();++i)if(sizes[i]==size&&sameIgnoringName(seen[i],x,size)){found=true;break;}
            if(found)++dup;else{seen.push_back(x);sizes.push_back(size);}
        }}
    return dup;
}

// ---- Check before a transfer: is the sound (or its sample source) already in the target? ----
namespace {
// HD-1 programs (PBK1 object version 5, 4960 bytes): the oscillator zones at
// 2774 (OSC1) and 3240 (OSC2), 8 zones of 22 bytes: type, 16-byte sample bank
// ID and the multisample number. Equal zones = the same sample source.
bool sourceKey(const Model&m,long leaf,const uint8_t*rec,std::string&key){
    key.clear();
    if(!is(m.p+leaf,"PBK1")||(be32(m.p+leaf+8)>>16)!=5||recSize(m,leaf)!=4960)return false;
    int mode=rec[2558]&7,oscs=(mode==1||mode==5)?2:1;
    key.push_back(char(mode));
    for(int o=0;o<oscs;++o)for(int z=0;z<8;++z){
        const uint8_t*q=rec+(o?3240:2774)+22*z;
        if((q[0]&3)==0)continue;
        key.push_back(char(o*8+z));key.push_back(char(q[0]&3));
        key.append(reinterpret_cast<const char*>(q+1),15);key.push_back(char(q[16]&0xfe));
        key.push_back(char(q[18]));key.push_back(char(q[19]));
    }
    return key.size()>1;
}
}
extern "C" int st_kx_match(const uint8_t*t,size_t tn,const uint8_t*s,size_t sn,int kind,int bank,int number,STKxMatch*out){
    if(!out||(kind!=0&&kind!=1)||number<0||number>127)return 0;
    std::memset(out,0,sizeof(*out));out->bank=-1;out->number=-1;
    Model sm,tm;if(!load(s,sn,sm)||!load(t,tn,tm))return 0;
    long sl=leafOf(sm,kind,bank);if(sl<0)return 0;
    const uint8_t*rec=record(sm,sl,number);uint32_t size=recSize(sm,sl);
    std::string name=lower(nameOf(rec)),key;
    bool hasKey=kind==0&&sourceKey(sm,sl,rec,key);
    int banks=kind==0?20:14;long sameSource=-1,sameName=-1;
    for(int b=0;b<banks;++b){
        long leaf=leafOf(tm,kind,b);
        if(leaf<0||recSize(tm,leaf)!=size||!is(tm.p+leaf,reinterpret_cast<const char*>(sm.p+sl)))continue;
        for(int r=0;r<128;++r){
            const uint8_t*x=record(tm,leaf,r);std::string xn=nameOf(x);
            if(initName(xn))continue;
            if(sameIgnoringName(x,rec,size)){
                out->status=1;out->bank=b;out->number=r;std::snprintf(out->name,sizeof(out->name),"%s",xn.c_str());return 1;
            }
            std::string k;
            bool source=hasKey&&sourceKey(tm,leaf,x,k)&&k==key;
            bool named=lower(xn)==name;
            if(source&&(sameSource<0||named))sameSource=long(b)*128+r;
            if(named&&sameName<0)sameName=long(b)*128+r;
        }
    }
    long hit=sameSource>=0?sameSource:sameName;
    if(hit<0){out->status=0;return 1;}
    out->status=sameSource>=0?2:3;out->bank=int(hit/128);out->number=int(hit%128);
    std::snprintf(out->name,sizeof(out->name),"%s",nameOf(record(tm,leafOf(tm,kind,out->bank),out->number)).c_str());
    return 1;
}
extern "C" int st_kx_transfer_over(uint8_t*t,size_t tn,const uint8_t*s,size_t sn,int kind,int bank,int number,int target_bank,int target_number,STKxTransfer*out){
    Model tm,sm;if(!load(t,tn,tm)||!load(s,sn,sm)||(kind!=0&&kind!=1))return -10;
    if(target_number<0||target_number>127||leafOf(tm,kind,target_bank)<0)return -2;
    if(out){std::memset(out,0,sizeof(*out));}
    Transfer tr{t,tn,s,sn,out,-1,-1,-1,{},{}};
    tr.forceKind=kind;tr.forceAt=long(target_bank)*128+target_number;
    long r=kind==0?tr.program(bank,number):tr.combi(bank,number);
    if(r<0)return int(r);
    if(out){out->bank=int(r/128);out->number=int(r%128);}
    return 1;
}
