#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mobileprint {
// XL protocol 2.1: little-endian 16-bit count per row, no alignment
// padding in DeltaRow. A null seed denotes the zero initial image row.
// Count-only mode (out==nullptr) allows choosing a band without extra buffers.
inline size_t xlDeltaBytes(const uint8_t* src,const uint8_t* seed,size_t n,
                           uint8_t* out,size_t cap) {
  size_t o=2,pos=0;
  if(cap<2)return cap+1;
  while(pos<n){
    size_t start=pos;
    while(start<n && src[start]==(seed?seed[start]:0))++start;
    if(start==n)break;
    size_t count=1;
    while(count<8 && start+count<n && src[start+count]!=(seed?seed[start+count]:0))++count;
    size_t offset=start-pos;
    const size_t ext=offset>=31?1+(offset-31)/255:0;
    if(1+ext+count>cap-o || o+1+ext+count-2>65535)return cap+1;
    if(out)out[o]=uint8_t(((count-1)<<5)|(offset<31?offset:31));
    ++o;
    if(offset>=31){
      offset-=31;
      while(offset>=255){if(out)out[o]=255;++o;offset-=255;}
      if(out)out[o]=uint8_t(offset);
      ++o;
    }
    if(out)memcpy(out+o,src+start,count);
    o+=count;pos=start+count;
  }
  if(out){out[0]=uint8_t(o-2);out[1]=uint8_t((o-2)>>8);}
  return o;
}
struct XlSpan { size_t left,right; bool empty()const{return left==right;} };
// Byte-aligned pixel ranges: RGB groups of three, monochrome groups of one
// packed byte. All-white padding bits in the mono row are already set to 1.
inline XlSpan xlNonWhite(const uint8_t* p,size_t n,size_t pixelBytes){
  size_t a=0,b=n;
  while(a<b){bool white=true;for(size_t i=0;i<pixelBytes;++i)white&=p[a+i]==255;if(!white)break;a+=pixelBytes;}
  while(b>a){bool white=true;for(size_t i=0;i<pixelBytes;++i)white&=p[b-pixelBytes+i]==255;if(!white)break;b-=pixelBytes;}
  return {a,b};
}
}
