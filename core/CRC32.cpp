#include "StageCore.h"
#include <array>
namespace {
constexpr std::array<uint32_t,256> makeTable(){
    std::array<uint32_t,256> table{};
    for(size_t i=0;i<256;++i){uint32_t c=uint32_t(i);for(int bit=0;bit<8;++bit)c=(c>>1)^((c&1)?0xedb88320:0);table[i]=c;}
    return table;
}
constexpr auto table=makeTable();
}
extern "C" uint32_t st_crc32(const uint8_t*p,size_t n,uint32_t seed){
    if(!p&&n)return seed;
    uint32_t c=seed^0xffffffff;
    for(size_t i=0;i<n;++i)c=(c>>8)^table[(c^p[i])&255];
    return c^0xffffffff;
}
