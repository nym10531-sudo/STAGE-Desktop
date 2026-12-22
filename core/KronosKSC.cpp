#include "StageCore.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

// KRONOS Parameter Guide E11, pp. 1163–1167. The KMP/KSF numbers, not
// lexicographic file order, determine the MS and DS references in the bank.
namespace {
struct Item {
    std::string path;
    std::string label;
};
using Index = std::map<uint32_t, Item>;

uint32_t read32(const uint8_t *p) {
    return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
}
bool stem(const std::string &name) {
    return !name.empty() && name.size() <= 8 &&
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
}
bool pathValid(const std::string &path, bool map) {
    if (path.size() < 5 || path.size() > 21) return false;
    const auto slash = path.find('/');
    const std::string base = path.substr(0, path.size()-4);
    if (map) return stem(base) && path.substr(path.size()-4) == ".KMP";
    return slash != std::string::npos && slash < base.size() &&
        stem(base.substr(0, slash)) && stem(base.substr(slash+1)) &&
        path.substr(path.size()-4) == ".KSF";
}
bool identity(const uint8_t *p, size_t n, const char *tag, uint32_t &number, std::string &name) {
    bool numbered=false;
    for (size_t pos=0; pos<n;) {
        if (n-pos<8) return false;
        size_t length=read32(p+pos+4);
        if (length>n-pos-8) return false;
        const auto *body=p+pos+8;
        if (!std::memcmp(p+pos, tag, 4)) {
            if (length!=4 || numbered) return false;
            number=read32(body);
            numbered=true;
        } else if (!std::memcmp(p+pos,"NAME",4)) {
            if (length!=24 || !name.empty()) return false;
            const auto *end=std::find(body,body+length,0);
            if (end==body || std::any_of(body,end,[](uint8_t c){return c<32 || c>126;})) return false;
            name.assign(reinterpret_cast<const char*>(body),size_t(end-body));
        }
        pos+=8+length;
    }
    return numbered && !name.empty();
}
std::string uuidString(const uint8_t *id) {
    std::string s;
    constexpr char digits[]="0123456789abcdef";
    for (size_t i=0;i<16;++i) {
        if (i==4 || i==6 || i==8 || i==10) s+='-';
        s+=digits[id[i]>>4];
        s+=digits[id[i]&15];
    }
    return s;
}
}
struct STKscBank {
    std::string uuid, name;
    Index maps, samples;
    std::set<std::string> paths, required;
};
extern "C" STKscBank *st_ksc_create(const uint8_t *uuid, const char *name) {
    try {
        if (!uuid || !name || !stem(name) || !std::memcmp(uuid,"KORG",4) ||
            std::all_of(uuid,uuid+16,[](uint8_t v){return v==0;})) return nullptr;
        return new STKscBank{uuidString(uuid), name, {}, {}, {}, {}};
    } catch (...) {return nullptr;}
}
extern "C" void st_ksc_destroy(STKscBank *bank) {delete bank;}
extern "C" int st_ksc_add(STKscBank *bank, const char *filename, const uint8_t *data, size_t size) {
    try {
        if (!bank || !data || !filename || size<8 || size>150000000) return 0;
        const std::string path(filename);
        const bool map=path.find('/')==std::string::npos;
        if (!pathValid(path,map) || bank->paths.count(path)) return 0;
        uint32_t number=0;
        std::string label;
        auto &index=map ? bank->maps : bank->samples;
        if (!identity(data,size,map ? "MNO1":"SNO1",number,label) ||
            number>=(map ? 4000u : 16000u) || index.count(number)) return 0;
        if (map) {
            STKmpImportRegion regions[128]{};
            const size_t count=st_kmp_import(data,size,regions,128);
            if (!count || count>128) return 0;
            const std::string prefix=path.substr(0,path.size()-4)+"/";
            std::set<std::string> links;
            for (size_t i=0;i<count;++i) {
                if (!std::strcmp(regions[i].sample,"SKIPPEDSAMPL")) continue;
                std::string linked=prefix+regions[i].sample;
                if (!pathValid(linked,false)) return 0;
                links.insert(linked);
            }
            if (links.empty()) return 0;
            bank->required.insert(links.begin(),links.end());
        } else {
            STKsfInfo info{};
            if (!st_ksf_info(data,size,&info)) return 0;
        }
        index.emplace(number,Item{path,label});
        bank->paths.insert(path);
        return 1;
    } catch (...) {return 0;}
}
extern "C" size_t st_ksc_script(const STKscBank *bank, int streaming, uint8_t *output, size_t capacity) {
    try {
        if (!bank || (streaming!=0 && streaming!=1) || bank->maps.empty() ||
            bank->samples.empty() || bank->samples.size()!=bank->required.size()) return 0;
        for (const auto &sample:bank->samples)
            if (!bank->required.count(sample.second.path)) return 0;
        // The HD-1 mapping starts at zero and requires consecutive layer pairs.
        if (bank->maps.rbegin()->first+1!=bank->maps.size() ||
            bank->samples.rbegin()->first+1!=bank->samples.size()) return 0;
        std::string script="#Korg Script Version 1.0\r\n#v2\r\n";
        if (!streaming) {
            script+="#uuid:"+bank->uuid+"\r\n";
            for (const auto &item:bank->maps) script+=item.second.path+"\r\n";
            for (const auto &item:bank->maps) script+="#>User.0.0."+item.second.path+"\r\n";
        } else {
            const auto append=[&](const Index &items,const char *type){
                for (const auto &item:items) {
                    script+="#>>uuid:"+bank->uuid+"."+type+std::to_string(item.first)+
                        ".1.0."+item.second.label+"\r\n";
                }
            };
            append(bank->maps,"MS");
            append(bank->samples,"DS");
            script+="#>uuid:"+bank->uuid+"."+std::to_string(bank->maps.size())+"."+
                std::to_string(bank->samples.size())+"."+bank->name+"\r\n";
        }
        if (output) {
            if (capacity<script.size()) return 0;
            std::memcpy(output,script.data(),script.size());
        }
        return script.size();
    } catch (...) {return 0;}
}
