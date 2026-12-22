#include "StageCore.h"
#include <algorithm>

extern "C" size_t st_kronos_scale_change(int channel,int slot,int note,int cents,uint8_t*out,size_t cap){
 if(channel<0||channel>15||slot<0||slot>15||note<0||note>11||cents<-99||cents>99)return 0;
 constexpr size_t size=14;
 if(!out||cap<size)return size;
 const uint32_t value=uint32_t(cents)&0x1fffffU;
 const uint8_t message[size]={0xf0,0x42,uint8_t(0x30|channel),0x68,0x43,15,0,uint8_t(slot),38,uint8_t(note),
                            uint8_t((value>>14)&127),uint8_t((value>>7)&127),uint8_t(value&127),0xf7};
 std::copy(message,message+size,out);return size;
}

namespace {
bool yamahaCents(const int16_t*cents){
 if(!cents)return false;
 for(int i=0;i<12;++i)if(cents[i]<-64||cents[i]>63)return false;
 return true;
}
}
extern "C" size_t st_genos2_scale_change(int type,const int16_t*cents,uint8_t parts,uint8_t*out,size_t cap){
 if(type<0||type>1||parts>63||!yamahaCents(cents))return 0;
 constexpr size_t size=22+6*11;
 if(!out||cap<size)return size;
 uint8_t message[size]={0xf0,0x43,0x73,0x01,0x52,0x2f,0x02,uint8_t(type),0x40};
 for(size_t i=0;i<12;++i)message[9+i]=uint8_t(cents[i]+64);
 message[21]=0xf7;
 for(size_t i=0;i<6;++i){const uint8_t part[11]={0xf0,0x43,0x73,0x01,0x52,0x2f,0x02,uint8_t(type),uint8_t(0x4f+i),uint8_t(parts&(1U<<i)?0x7f:0),0xf7};std::copy(part,part+11,message+22+i*11);}
 std::copy(message,message+size,out);return size;
}
extern "C" size_t st_yamaha_song_scale(int device,int part,const int16_t*cents,uint8_t*out,size_t cap){
 if(device<0||device>15||part<0||part>15||!yamahaCents(cents))return 0;
 constexpr size_t size=12*9;
 if(!out||cap<size)return size;
 for(size_t i=0;i<12;++i){const uint8_t message[9]={0xf0,0x43,uint8_t(0x10|device),0x4c,0x08,uint8_t(part),uint8_t(0x41+i),uint8_t(cents[i]+64),0xf7};std::copy(message,message+9,out+i*9);}
 return size;
}
