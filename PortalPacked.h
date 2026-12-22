#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace portalpacked {
// Offline LZ packing. 0..127 = 1..128 literal bytes.
// 128..255 = 3..130 copied bytes, followed by little-endian distance.
// Input is trusted static flash, but both lengths and distance are checked.
// Overlapping match copies are intentional. No dictionary allocation or ROM ABI dependency.
inline bool unpack(const uint8_t* src,size_t size,uint8_t* dst,size_t length){
  size_t i=0,o=0;
  while(i<size){
    const unsigned tag=src[i++];
    if(tag<128){
      const size_t n=tag+1;
      if(n>size-i || n>length-o)return false;
      memcpy(dst+o,src+i,n);i+=n;o+=n;
    }else{
      const size_t n=tag-128+3;
      if(size-i<2 || n>length-o)return false;
      const size_t distance=size_t(src[i])|(size_t(src[i+1])<<8);i+=2;
      if(!distance || distance>o)return false;
      for(size_t k=0;k<n;++k){dst[o]=dst[o-distance];++o;}
    }
  }
  return o==length;
}
}
