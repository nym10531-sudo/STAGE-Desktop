#include "StageCore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
void normalize(float*p,size_t n){double energy=0;for(size_t i=0;i<n;++i)energy+=double(p[i])*p[i];
    if(energy>1e-20){const double gain=1/std::sqrt(energy);for(size_t i=0;i<n;++i)p[i]=float(p[i]*gain);}}
double score(const float*a,const float*b,size_t n){double dot=0,aa=0,bb=0;
    for(size_t i=0;i<n;++i){dot+=double(a[i])*b[i];aa+=double(a[i])*a[i];bb+=double(b[i])*b[i];}
    return aa>1e-20&&bb>1e-20?std::min(1.0,dot/std::sqrt(aa*bb)):0;
}
}
extern "C" int st_slice_fingerprint(const float*l,const float*r,size_t count,double sr,float*out,size_t cap){
    if(!l||!out||cap<48||count<16||!std::isfinite(sr)||sr<8000||sr>192000||count>size_t(sr*.25)+1)return -1;
    std::array<float,48> f{};double energy=0;
    for(size_t i=0;i<count;++i){
        if(!std::isfinite(l[i])||std::abs(l[i])>16||(r&&(!std::isfinite(r[i])||std::abs(r[i])>16)))return -1;
        const double x=double(l[i])*l[i]+(r?double(r[i])*r[i]:0);
        const auto bin=std::min(size_t(31),size_t(double(i)/sr/.25*32));f[bin]+=float(x);energy+=x;
    }
    if(energy<1e-16)return 0;
    for(size_t i=0;i<32;++i)f[i]=std::sqrt(f[i]);
    for(size_t band=0;band<16;++band){
        const double frequency=60*std::pow(std::min(16000.0,sr*.45)/60,double(band)/15);
        const double coefficient=2*std::cos(6.283185307179586*frequency/sr);
        double l1=0,l2=0,r1=0,r2=0;
        for(size_t i=0;i<count;++i){
            const double window=.5-.5*std::cos(6.283185307179586*double(i)/double(count-1));
            const double a=l[i]*window+coefficient*l1-l2;l2=l1;l1=a;
            if(r){const double b=r[i]*window+coefficient*r1-r2;r2=r1;r1=b;}
        }
        const double power=std::max(0.0,l1*l1+l2*l2-coefficient*l1*l2+r1*r1+r2*r2-coefficient*r1*r2);
        f[32+band]=float(std::sqrt(power));
    }
    normalize(f.data(),32);normalize(f.data()+32,16);std::memcpy(out,f.data(),48*sizeof(float));return 1;
}
extern "C" size_t st_slice_groups(const float*f,size_t count,double threshold,int*out,size_t cap){
    try{
        if(!f||count<1||count>513||!std::isfinite(threshold)||threshold<.8||threshold>1)return 0;
        for(size_t i=0;i<count*48;++i)if(!std::isfinite(f[i])||f[i]<0)return 0;
        std::vector<int> groups;std::vector<size_t> representatives;
        for(size_t i=0;i<count;++i){
            int match=-1;double best=threshold-1e-7;
            for(size_t group=0;group<representatives.size();++group){
                const float*a=f+i*48,*b=f+representatives[group]*48;
                const double similarity=std::min(score(a,b,32),score(a+32,b+32,16));
                if(similarity>=threshold-1e-7&&similarity>=best){match=int(group);best=similarity;}
            }
            if(match<0){if(representatives.size()==128)return 0;match=int(representatives.size());representatives.push_back(i);}
            groups.push_back(match);
        }
        if(out&&cap>=count){std::memcpy(out,groups.data(),count*sizeof(int));}
        return representatives.size();
    }catch(...){return 0;}
}
