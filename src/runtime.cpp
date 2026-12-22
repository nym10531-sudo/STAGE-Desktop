// The GNU cross-build uses only the universal C memory operations from Windows.
#include "api.hpp"
#include <cstdlib>
#include <new>
void* operator new(std::size_t n){
    if(auto p=std::malloc(n?n:1))return p;
    MessageBoxW(nullptr,L"Nicht genug Arbeitsspeicher.",L"STAGE",16);ExitProcess(1);__builtin_unreachable();
}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
namespace std{
[[noreturn]] void __throw_length_error(const char*){ExitProcess(2);__builtin_unreachable();}
[[noreturn]] void __throw_bad_alloc(){ExitProcess(3);__builtin_unreachable();}
[[noreturn]] void __throw_bad_array_new_length(){ExitProcess(4);__builtin_unreachable();}
}
extern "C" long long llround(double x) noexcept{return (long long)(x<0?x-.5:x+.5);}
namespace std{
[[noreturn]] void __throw_logic_error(const char*){ExitProcess(5);__builtin_unreachable();}
[[noreturn]] void __throw_out_of_range_fmt(const char*,...){ExitProcess(6);__builtin_unreachable();}
}
extern "C" double round(double x) noexcept{return double(llround(x));}
namespace std {const nothrow_t nothrow{};}
void* operator new(std::size_t n,const std::nothrow_t&)noexcept{return std::malloc(n);}
