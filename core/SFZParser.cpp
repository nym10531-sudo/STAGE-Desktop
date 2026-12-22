#include "StageCore.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Values=std::map<std::string,std::string>;
struct Reader{
    std::string s;size_t p=0;
    void skip(){
        for(;;){
            while(p<s.size()&&std::isspace(static_cast<unsigned char>(s[p])))++p;
            if(s.compare(p,2,"//")==0){while(p<s.size()&&s[p]!='\n')++p;continue;}
            if(s.compare(p,2,"/*")==0){auto end=s.find("*/",p+2);if(end==std::string::npos)throw std::runtime_error("Unclosed comment");p=end+2;continue;}
            break;
        }
    }
    std::string word(){size_t a=p;while(p<s.size()&&(std::isalnum(static_cast<unsigned char>(s[p]))||s[p]=='_'))++p;if(a==p)throw std::runtime_error("Expected opcode (quote paths containing spaces)");return s.substr(a,p-a);}
    std::string value(){
        if(p<s.size()&&s[p]=='"'){++p;auto a=p;while(p<s.size()&&s[p]!='"')++p;if(p==s.size())throw std::runtime_error("Unclosed quote");return s.substr(a,p++-a);}
        auto a=p;while(p<s.size()&&!std::isspace(static_cast<unsigned char>(s[p]))&&s[p]!='<'&&s.compare(p,2,"//")!=0)++p;
        if(a==p)throw std::runtime_error("Missing value");
        return s.substr(a,p-a);
    }
};
double number(const Values&v,const std::string&key,double fallback){
    auto it=v.find(key);if(it==v.end())return fallback;
    size_t read=0;double n=std::stod(it->second,&read);
    if(read!=it->second.size()||!std::isfinite(n))throw std::runtime_error("Invalid number: "+key);
    return n;
}
int note(const Values&v,const std::string&key,int fallback){
    auto it=v.find(key);if(it==v.end())return fallback;
    const auto &s=it->second;
    if(!s.empty()&&std::isalpha(static_cast<unsigned char>(s[0]))){int root=0,vel=0;if(st_name_hint(("_"+s+"_").c_str(),&root,&vel)&1)return root;throw std::runtime_error("Invalid note: "+key);}
    double n=number(v,key,fallback);if(n<0||n>127||n!=std::floor(n))throw std::runtime_error("Invalid MIDI value: "+key);return int(n);
}
STSfzRegion region(const Values&v){
    STSfzRegion r{};auto sample=v.find("sample");
    if(sample==v.end()||sample->second.empty()||sample->second.size()>511)throw std::runtime_error("Missing or long sample path");
    std::memcpy(r.sample,sample->second.c_str(),sample->second.size()+1);
    int key=note(v,"key",-1);
    r.root=note(v,"pitch_keycenter",key<0?60:key);r.low=note(v,"lokey",key<0?0:key);r.high=note(v,"hikey",key<0?127:key);
    r.velocity_low=std::max(1,note(v,"lovel",1));r.velocity_high=note(v,"hivel",127);
    const double transpose=number(v,"transpose",0);
    if(transpose < -127 || transpose>127 || transpose!=std::floor(transpose))throw std::runtime_error("Invalid transpose");
    r.tune=number(v,"tune",0)+transpose*100;r.volume_db=number(v,"volume",0);
    r.attack=number(v,"ampeg_attack",0.01);r.decay=number(v,"ampeg_decay",0.2);
    r.sustain=number(v,"ampeg_sustain",80)/100;r.release=number(v,"ampeg_release",0.3);r.cutoff=number(v,"cutoff",18000);
    auto loop=v.find("loop_mode");
    if(loop!=v.end()&&loop->second!="no_loop"&&loop->second!="loop_continuous")throw std::runtime_error("Unsupported loop_mode");
    const bool points=v.count("loop_start")||v.count("loop_end");
    r.continuous_loop=loop!=v.end()&&loop->second=="loop_continuous";
    if(r.continuous_loop){
        if(!v.count("loop_start")||!v.count("loop_end"))throw std::runtime_error("Explicit loop_start and loop_end required");
        double start=number(v,"loop_start",0),end=number(v,"loop_end",0);
        if(start<0||end<=start||end>4294967295.0||start!=std::floor(start)||end!=std::floor(end))throw std::runtime_error("Invalid sample loop");
        r.loop_start=uint32_t(start);r.loop_end=uint32_t(end);
    }else if(points)throw std::runtime_error("Loop points require loop_continuous");
    if(r.low>r.high||r.velocity_low>r.velocity_high||r.tune< -2400||r.tune>2400||r.volume_db< -144||r.volume_db>0||r.attack<0||r.attack>5||r.decay<0||r.decay>5||r.release<0||r.release>10||r.sustain<0||r.sustain>1||r.cutoff<40||r.cutoff>20000)throw std::runtime_error("Region parameter outside supported range");
    return r;
}
}
static size_t parse(const char*text,STSfzRegion*out,double*pan,size_t cap,char*error,size_t errorCap,bool allowPan){
    auto fail=[&](const std::string&s){if(error&&errorCap){auto n=std::min(errorCap-1,s.size());std::memcpy(error,s.data(),n);error[n]=0;}return size_t(0);};
    if(error&&errorCap)error[0]=0;
    if(!text)return fail("Missing SFZ text");
    try{
        Reader reader{std::string(text)};if(reader.s.size()>1000000)return fail("SFZ too large");
        const std::set<std::string>allowed={"sample","key","lokey","hikey","pitch_keycenter","lovel","hivel","tune","transpose","volume","ampeg_attack","ampeg_decay","ampeg_sustain","ampeg_release","cutoff","loop_mode","loop_start","loop_end","pan"};
        Values global,group,current;std::string scope;std::vector<STSfzRegion>result;std::vector<double>pans;
        auto flush=[&](){if(scope=="region"){if(result.size()>=128)throw std::runtime_error("More than 128 regions");double p=number(current,"pan",0);if(p< -100||p>100)throw std::runtime_error("Invalid pan");result.push_back(region(current));pans.push_back(p/100);}};
        for(;;){reader.skip();if(reader.p==reader.s.size())break;
            if(reader.s[reader.p]=='<'){
                flush();++reader.p;auto header=reader.word();if(reader.p>=reader.s.size()||reader.s[reader.p++]!='>')return fail("Invalid header");
                if(header=="global"){global.clear();group.clear();current.clear();}
                else if(header=="group"){group=global;current.clear();}
                else if(header=="region"){current=group.empty()?global:group;}
                else return fail("Unsupported header: "+header);
                scope=header;continue;
            }
            auto opcode=reader.word();reader.skip();if(reader.p>=reader.s.size()||reader.s[reader.p++]!='=')return fail("Expected = after opcode");
            reader.skip();auto value=reader.value();if(!allowed.count(opcode)||(opcode=="pan"&&!allowPan))return fail("Unsupported opcode: "+opcode);
            if(scope=="global")global[opcode]=value;else if(scope=="group")group[opcode]=value;else if(scope=="region")current[opcode]=value;else return fail("Opcode before header");
        }
        flush();if(result.empty())return fail("No sample regions");
        if((out||pan)&&cap<result.size())return fail("Output buffer too small");
        if(out)std::copy(result.begin(),result.end(),out);
        if(pan)std::copy(pans.begin(),pans.end(),pan);
        return result.size();
    }catch(const std::exception&e){return fail(e.what());}
}
size_t st_sfz_parse(const char*t,STSfzRegion*out,size_t cap,char*e,size_t ec){return parse(t,out,nullptr,cap,e,ec,false);}
size_t st_sfz_parse_pan(const char*t,STSfzRegion*out,double*pan,size_t cap,char*e,size_t ec){return parse(t,out,pan,cap,e,ec,true);}
