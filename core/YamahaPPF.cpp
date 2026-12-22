#include "StageCore.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include <utility>
#include <array>
#include <fstream>
#include <filesystem>

namespace {
constexpr size_t limit=0xfffffff0ULL;
uint32_t read32(const uint8_t*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
void be32(uint8_t*p,uint32_t v){p[0]=uint8_t(v>>24);p[1]=uint8_t(v>>16);p[2]=uint8_t(v>>8);p[3]=uint8_t(v);}
void be16(uint8_t*p,uint16_t v){p[0]=uint8_t(v>>8);p[1]=uint8_t(v);}
size_t padded(size_t n){return (n+3)&~size_t(3);}
bool stringOK(const char*p,size_t max){if(!p)return false;size_t n=0;while(n<=max&&p[n]){if(uint8_t(p[n])<32)return false;++n;}return n>0&&n<=max;}
bool uidOK(const std::string&s){
 if(s.size()==40)return std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
 if(s.size()!=38||s.front()!='{'||s.back()!='}')return false;
 for(size_t i=1;i<37;++i){const bool dash=i==9||i==14||i==19||i==24;
  if(dash?s[i]!='-':!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')||(s[i]>='A'&&s[i]<='F')))return false;}
 return true;
}
struct Part{std::string tag;size_t first,last;};
bool parts(const uint8_t*p,size_t a,size_t z,std::vector<Part>&out){
 while(a<z){
  if(z-a<8||out.size()>=8192)return false;
  const size_t n=read32(p+a+4);
  if(n>z-a-8)return false;
  const size_t end=a+8+n;
  out.push_back({std::string(reinterpret_cast<const char*>(p+a),4),a+8,end});
  if(end==z){a=end;break;}
  const size_t next=a+8+padded(n);if(next>z)return false;
  for(size_t i=end;i<next;++i)if(p[i])return false;
  a=next;
 }
 return a==z;
}
const Part*one(const std::vector<Part>&v,const char*t){const Part*out=nullptr;for(const auto&x:v)if(x.tag==t){if(out)return nullptr;out=&x;}return out;}
std::string text(const uint8_t*p,const Part&v){return std::string(reinterpret_cast<const char*>(p+v.first),v.last-v.first);}
bool safeText(const std::string&s,size_t max){return !s.empty()&&s.size()<=max&&std::none_of(s.begin(),s.end(),[](char c){return uint8_t(c)<32;});}
size_t chunkSize(size_t n){return 8+padded(n);}
void chunk(uint8_t*p,size_t&o,const char*t,const uint8_t*data,size_t n,bool pad=true){
 std::memcpy(p+o,t,4);be32(p+o+4,uint32_t(n));if(n)std::memcpy(p+o+8,data,n);
 const size_t next=o+8+(pad?padded(n):n);std::fill(p+o+8+n,p+next,0);o=next;
}
void chunkText(uint8_t*p,size_t&o,const char*t,const std::string&s){chunk(p,o,t,reinterpret_cast<const uint8_t*>(s.data()),s.size());}
struct Blob{std::string uid,name,ext,icon,path;std::vector<uint8_t>data;size_t dataSize=0;
 size_t size()const{return chunkSize(uid.size())+chunkSize(name.size())+chunkSize(ext.size())+(icon.empty()?0:chunkSize(icon.size()))+8+dataSize;}
};
}
struct STPpfWriter{std::string name,uid;std::vector<uint8_t>png;std::vector<Blob>blobs;size_t bytes=0;};
extern "C" int st_yamaha_ppf_info(const uint8_t*p,size_t n,STPpfInfo*out){
 try{
  if(!p||!out||n<32||n>limit)return 0;
  std::vector<Part>top;
  if(!parts(p,0,n,top)||top.empty()||top[0].tag!="XPFH"||top[0].last!=top[0].first)return 0;
  const auto name=one(top,"ETIT"),uid=one(top,"EUID");if(!name||!uid)return 0;
  const auto title=text(p,*name),id=text(p,*uid);if(!safeText(title,128)||!uidOK(id))return 0;
  STPpfInfo info{};std::memcpy(info.name,title.data(),title.size());std::memcpy(info.uid,id.data(),id.size());std::set<std::string>ids;
  for(size_t i=1;i<top.size();++i){const auto&entry=top[i];
   if(entry.tag=="EUID"||entry.tag=="ETIT"||entry.tag=="EICQ")continue;
   if(entry.tag!="BLOB")return 0;
   std::vector<Part>fields;if(!parts(p,entry.first,entry.last,fields))return 0;
   const auto u=one(fields,"EUID"),t=one(fields,"ETIT"),e=one(fields,"EEXT"),b=one(fields,"FBIN");
   if(!u||!t||!e||!b||b->first==b->last)return 0;
   const auto bid=text(p,*u),title2=text(p,*t),ext=text(p,*e);
   if(!uidOK(bid)||!ids.insert(bid).second||!safeText(title2,128)||!safeText(ext,8))return 0;
   for(const auto&f:fields)if(f.tag!="EUID"&&f.tag!="ETIT"&&f.tag!="EEXT"&&f.tag!="EICO"&&f.tag!="FBIN")return 0;
   ++info.blobs;if(ext=="uvf")++info.voices;else if(ext=="APCp")++info.waves;else if(ext=="aus")++info.audio_styles;
  }
  if(!info.blobs)return 0;
  *out=info;return 1;
 }catch(...){return 0;}
}
extern "C" STPpfWriter*st_yamaha_ppf_create(const char*name,const char*uid,const uint8_t*png,size_t n){
 try{
  if(!stringOK(name,128)||!stringOK(uid,40)||!uidOK(uid)||!png||n<8||n>2*1024*1024||std::memcmp(png,"\211PNG\r\n\032\n",8))return nullptr;
  STPpfWriter w;w.name=name;w.uid=uid;w.png.assign(png,png+n);return new STPpfWriter(std::move(w));
 }catch(...){return nullptr;}
}
extern "C" void st_yamaha_ppf_destroy(STPpfWriter*w){delete w;}
extern "C" int st_yamaha_ppf_add(STPpfWriter*w,const char*uid,const char*name,const char*ext,const char*icon,const uint8_t*p,size_t n){
 try{
  if(!w||!stringOK(uid,40)||!uidOK(uid)||!stringOK(name,128)||!stringOK(ext,8)||!p||n<1||n>limit-4*1024*1024||w->blobs.size()>=8192||w->bytes>limit-n-4*1024*1024)return 0;
  if(icon&&*icon&&!stringOK(icon,4))return 0;
  for(const auto&b:w->blobs)if(b.uid==uid)return 0;
  Blob b;b.uid=uid;b.name=name;b.ext=ext;b.icon=icon?icon:"";b.data.assign(p,p+n);b.dataSize=n;
  const auto size=chunkSize(b.size());w->blobs.push_back(std::move(b));w->bytes+=size;return 1;
 }catch(...){return 0;}
}
extern "C" int st_yamaha_ppf_add_file(STPpfWriter*w,const char*uid,const char*name,const char*ext,const char*icon,const char*path){
 try{
  if(!w||!stringOK(uid,40)||!uidOK(uid)||!stringOK(name,128)||!stringOK(ext,8)||!stringOK(path,4096)||w->blobs.size()>=8192)return 0;
  if(icon&&*icon&&!stringOK(icon,4))return 0;
  if(!std::filesystem::is_regular_file(path)||std::filesystem::is_symlink(path))return 0;
  const size_t n=size_t(std::filesystem::file_size(path));
  if(n<1||n>limit-4*1024*1024||w->bytes>limit-n-4*1024*1024)return 0;
  for(const auto&b:w->blobs)if(b.uid==uid)return 0;
  Blob b;b.uid=uid;b.name=name;b.ext=ext;b.icon=icon?icon:"";b.path=path;b.dataSize=n;
  const auto size=chunkSize(b.size());w->blobs.push_back(std::move(b));w->bytes+=size;return 1;
 }catch(...){return 0;}
}
extern "C" size_t st_yamaha_ppf_file(const STPpfWriter*w,uint8_t*out,size_t cap){
 if(!w||w->blobs.empty())return 0;
 const size_t size=8+chunkSize(w->uid.size())+chunkSize(w->name.size())+chunkSize(w->png.size())+w->bytes;
 if(size>limit)return 0;
 if(!out||cap<size)return size;
 for(const auto&b:w->blobs)if(!b.path.empty())return 0; // use streaming output for file-backed inputs
 size_t o=0;chunk(out,o,"XPFH",nullptr,0);chunkText(out,o,"EUID",w->uid);chunkText(out,o,"ETIT",w->name);chunk(out,o,"EICQ",w->png.data(),w->png.size());
 for(const auto&b:w->blobs){const size_t start=o,end=o+8+b.size();std::memcpy(out+o,"BLOB",4);be32(out+o+4,uint32_t(b.size()));o+=8;
  chunkText(out,o,"EUID",b.uid);chunkText(out,o,"ETIT",b.name);chunkText(out,o,"EEXT",b.ext);if(!b.icon.empty())chunkText(out,o,"EICO",b.icon);
  chunk(out,o,"FBIN",b.data.data(),b.data.size(),false);if(o!=end)return 0;
  o=start+chunkSize(b.size());std::fill(out+end,out+o,0);
 }
 return o==size?size:0;
}
extern "C" int st_yamaha_ppf_write_file(const STPpfWriter*w,const char*path){
 try{
  if(!w||!stringOK(path,4096)||std::filesystem::exists(path))return 0;
  const auto expected=st_yamaha_ppf_file(w,nullptr,0);if(!expected)return 0;
  for(const auto&b:w->blobs)if(!b.path.empty()&&(!std::filesystem::is_regular_file(b.path)||std::filesystem::is_symlink(b.path)||std::filesystem::file_size(b.path)!=b.dataSize))return 0;
  const std::string partial=std::string(path)+".stage-part";
  if(std::filesystem::exists(partial))return 0;
  struct Cleanup{std::string path;bool done=false;~Cleanup(){if(!done){std::error_code e;std::filesystem::remove(path,e);}}}cleanup{partial};
  std::ofstream out(partial,std::ios::binary|std::ios::trunc);if(!out)return 0;
  size_t written=0;const uint8_t zero[3]={};
  auto raw=[&](const void*p,size_t n){if(n){out.write(reinterpret_cast<const char*>(p),std::streamsize(n));written+=n;}return bool(out);};
  auto header=[&](const char*t,size_t n){uint8_t h[8];std::memcpy(h,t,4);be32(h+4,uint32_t(n));return raw(h,8);};
  auto pad=[&](size_t n){return raw(zero,padded(n)-n);};
  auto value=[&](const char*t,const std::string&s){return header(t,s.size())&&raw(s.data(),s.size())&&pad(s.size());};
  if(!header("XPFH",0)||!value("EUID",w->uid)||!value("ETIT",w->name)||!header("EICQ",w->png.size())||!raw(w->png.data(),w->png.size())||!pad(w->png.size()))return 0;
  std::array<char,65536>buffer{};
  for(const auto&b:w->blobs){
   if(!header("BLOB",b.size())||!value("EUID",b.uid)||!value("ETIT",b.name)||!value("EEXT",b.ext)||(!b.icon.empty()&&!value("EICO",b.icon))||!header("FBIN",b.dataSize))return 0;
   if(b.path.empty()){if(!raw(b.data.data(),b.data.size()))return 0;}
   else{
    std::ifstream in(b.path,std::ios::binary);if(!in)return 0;size_t remaining=b.dataSize;
    while(remaining){const size_t n=std::min(remaining,buffer.size());in.read(buffer.data(),std::streamsize(n));if(size_t(in.gcount())!=n||!raw(buffer.data(),n))return 0;remaining-=n;}
    if(in.peek()!=std::char_traits<char>::eof())return 0;
   }
   if(!pad(b.size()))return 0;
  }
  out.close();if(!out||written!=expected||std::filesystem::file_size(partial)!=expected)return 0;
  std::filesystem::rename(partial,path);cleanup.done=true;return 1;
 }catch(...){return 0;}
}
extern "C" size_t st_yamaha_ytwv_header(size_t n,int loop,uint32_t first,uint32_t end,uint8_t*out,size_t cap){
 if(n<2||n>(0xffffffffULL-124)/2||(loop!=0&&loop!=1)||(loop&&(first>=end||end>n||end-first<2)))return 0;
 const size_t size=124+n*2;
 if(!out||cap<124)return 124;
 std::fill(out,out+124,0);std::memcpy(out,"FORM",4);be32(out+4,uint32_t(size-8));std::memcpy(out+8,"YTWVCOMM",8);be32(out+16,18);
 be16(out+20,1);be32(out+22,uint32_t(n));be16(out+26,16);const uint8_t sr[10]={0x40,0x0e,0xac,0x44,0,0,0,0,0,0};std::memcpy(out+28,sr,10);
 std::memcpy(out+38,"MARK",4);be32(out+42,34);be16(out+46,2);be16(out+48,1);be32(out+50,loop?first:0);out[54]=8;std::memcpy(out+55,"beg loop",8);
 be16(out+64,2);be32(out+66,loop?end-1:uint32_t(n));out[70]=8;std::memcpy(out+71,"end loop",8);
 std::memcpy(out+80,"INST",4);be32(out+84,20);out[88]=60;be16(out+96,uint16_t(loop));be16(out+98,1);be16(out+100,2);
 std::memcpy(out+108,"SSND",4);be32(out+112,uint32_t(8+n*2));return 124;
}
extern "C" size_t st_yamaha_ytwv(const int16_t*pcm,size_t n,int loop,uint32_t first,uint32_t end,uint8_t*out,size_t cap){
 if(!pcm||!st_yamaha_ytwv_header(n,loop,first,end,nullptr,0))return 0;
 const size_t size=124+n*2;if(!out||cap<size)return size;
 st_yamaha_ytwv_header(n,loop,first,end,out,cap);
 for(size_t i=0;i<n;++i){be16(out+124+i*2,uint16_t(pcm[i]));}
 return size;
}
