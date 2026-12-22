#include "PjlCapabilities.h"
#include "CompactNumbers.h"
#include <cassert>
#include <sstream>
#include <random>
#include <limits>
#include <iostream>
static std::vector<std::string> reference(const std::string& s){
    std::istringstream in(s);
    std::vector<std::string> v;
    std::string t;
    while(v.size()<2048 && in>>t)v.push_back(t);
    return v;
}
int main(){
    std::mt19937 rng(815);
    for(unsigned i=0;i<1000;++i){
        std::string s;
        size_t n=rng()%6000;
        for(size_t j=0;j<n;++j)s+=char(rng()%3==0?' ':rng()%256);
        assert(pjlcap::tokens(s)==reference(s));
        uint32_t v=rng();
        assert(compactnum::decimal(v)==std::to_string(v));
        auto sign=int32_t(v);
        assert(compactnum::signedDecimal(sign)==std::to_string(sign));
    }
    assert(compactnum::decimal(0)=="0");
    assert(compactnum::signedDecimal(INT32_MIN)=="-2147483648");
    assert(compactnum::decimal(UINT32_MAX)=="4294967295");
    assert(compactnum::sizeDecimal(SIZE_MAX)==std::to_string(SIZE_MAX));
    assert(compactnum::kibPerSecond10(206412,4621)==436);
    assert(compactnum::kibPerSecond10(0,0)==0);
    std::string big;
    for(int i=0;i<6000;i++)big+="a ";
    assert(pjlcap::tokens(big)==reference(big));
    std::cout<<"PASS PJL tokens and integer formatting\n";
}
