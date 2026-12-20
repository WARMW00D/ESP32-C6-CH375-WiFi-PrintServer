#include "PclXlCompression.h"
#include <cassert>
#include <vector>
#include <cstdio>
using namespace mobileprint;
static void check(const std::vector<uint8_t>& after,const std::vector<uint8_t>* prev){
    std::vector<uint8_t> encoded(after.size()*2+8);
    const auto* seed=prev?prev->data():nullptr;
    const size_t n=xlDeltaBytes(after.data(),seed,after.size(),encoded.data(),encoded.size());
    assert(n==xlDeltaBytes(after.data(),seed,after.size(),nullptr,encoded.size()));
    assert(n==size_t(encoded[0])+size_t(encoded[1])*256+2);
    std::vector<uint8_t> decoded=prev?*prev:std::vector<uint8_t>(after.size());
    size_t i=2,x=0;
    while(i<n){
      uint8_t c=encoded[i++];size_t skip=c&31,count=(c>>5)+1;
      if(skip==31){uint8_t e;do{assert(i<n);e=encoded[i++];skip+=e;}while(e==255);}
      x+=skip;
      assert(x+count<=decoded.size()&&i+count<=n);
      memcpy(decoded.data()+x,encoded.data()+i,count);x+=count;i+=count;
    }
    assert(decoded==after);
    assert(xlDeltaBytes(after.data(),seed,after.size(),encoded.data(),n-1)==n);
}
int main(){
    std::vector<uint8_t> seed(13983,255),row=seed;
    check(row,&seed); // empty delta is two zero bytes
    row[31]=5;row[31+1+31+255]=6;row[13982]=7;
    check(row,&seed);
    check(row,nullptr);
    std::vector<uint8_t> zero(13983,0);check(zero,nullptr);
    for(size_t i=0;i<row.size();++i)row[i]=uint8_t(i*17);
    check(row,&seed);
    std::puts("PASS: XL DeltaRow repeat, extended offsets, last pixel, zero seed, capacity, full row");
}
