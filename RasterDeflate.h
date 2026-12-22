#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifndef MOBILE_PRINT_STREAM_ACCEL
#define MOBILE_PRINT_STREAM_ACCEL 1
#endif

namespace mobileprint {
// Small bounded zlib encoder (RFC 1950/1951), fixed Huffman + LZ77.
// Input is a complete <=65535 byte raster band. No heap/ROM API dependency;
// caller provides a 2048-entry hash table and an output byte sink.
template<class Sink> bool rasterDeflate(const uint8_t* src,size_t n,size_t stride,uint16_t* hash,Sink sink) {
  if(n>65535 || !stride)return false;
  memset(hash,0,2048*sizeof(*hash));
  uint32_t bits=0;unsigned count=0;bool ok=true;
  auto byte=[&](uint8_t b){if(ok)ok=sink(b);};
  auto put=[&](unsigned v,unsigned k){
    bits|=uint32_t(v)<<count;count+=k;
    while(count>=8){byte(uint8_t(bits));bits>>=8;count-=8;}
  };
  auto reverse=[](unsigned v,unsigned k){unsigned r=0;while(k--){r=(r<<1)|(v&1);v>>=1;}return r;};
  auto symbol=[&](unsigned v){
    if(v<=143)put(reverse(v+48,8),8);
    else if(v<=255)put(reverse(v-144+400,9),9);
    else if(v<=279)put(reverse(v-256,7),7);
    else put(reverse(v-280+192,8),8);
  };
  static const uint16_t lb[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const uint8_t le[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  static const uint16_t db[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const uint8_t de[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
  auto slot=[&](size_t p){return (unsigned(src[p])*251u+unsigned(src[p+1])*31u+src[p+2])&2047u;};
  byte(0x78);byte(0x01);put(3,3); // final fixed-Huffman block
#if MOBILE_PRINT_STREAM_ACCEL
  for(size_t p=0;p<n && ok;){
    size_t best=0,dist=0,limit=n-p<258?n-p:258;
    unsigned currentSlot=0;
    auto match=[&](size_t d){
      if(!d||d>p||d>32768||limit<3)return;
      if(best==limit && d>=dist)return; // cannot beat the length or tie-break
      if(best>=3 && d>=dist && src[p+best-1]!=src[p+best-1-d])return;
      if(src[p]!=src[p-d]||src[p+1]!=src[p-d+1]||src[p+2]!=src[p-d+2])return;
      size_t k=3;while(k<limit && src[p+k]==src[p+k-d])++k;
      if(k>best || (k==best && d<dist)){best=k;dist=d;}
    };
    if(limit>=3){
      match(1);match(3);match(stride);
      currentSlot=slot(p);
      const uint16_t prev=hash[currentSlot];
      if(prev)match(p-(size_t(prev)-1));
    }
    const size_t consumed=best>=3?best:1;
    if(best>=3){
      // Binary search the same RFC code ranges (including 258 -> 285).
      auto code=[](const uint16_t* bases,unsigned hi,size_t value){
        unsigned lo=0;
        while(lo<hi){unsigned mid=(lo+hi+1)/2;if(bases[mid]<=value)lo=mid;else hi=mid-1;}
        return lo;
      };
      unsigned l=best<=10?unsigned(best-3):code(lb,28,best);
      unsigned d=dist<=4?unsigned(dist-1):code(db,29,dist);
      symbol(257+l);put(unsigned(best-lb[l]),le[l]);
      put(reverse(d,5),5);put(unsigned(dist-db[d]),de[d]);
    }else symbol(src[p]);
    // Rolling three-byte hash: one new source byte per position.
    // Keep every original table update, including overlapping matches.
    if(limit>=3 && consumed==1)hash[currentSlot]=uint16_t(p+1);
    else if(p+2<n){
      unsigned a=src[p],b=src[p+1];
      for(size_t q=p;q<p+consumed&&q+2<n;++q){
        unsigned c=src[q+2];
        hash[(a*251u+b*31u+c)&2047u]=uint16_t(q+1);
        a=b;b=c;
      }
    }
    p+=consumed;
  }
  symbol(256);if(count)byte(uint8_t(bits));
  uint32_t a=1,b=0;
  // Adler-32 reduction after bounded batches, rather than modulo-like
  // branches per byte. NMAX=5552 keeps both accumulators within uint32_t.
  for(size_t p=0;p<n;){
    const size_t end=p+(n-p<5552?n-p:5552);
    while(end-p>=4){
      const uint32_t x=src[p],y=src[p+1],z=src[p+2],w=src[p+3];
      b+=4*a+4*x+3*y+2*z+w;a+=x+y+z+w;p+=4;
    }
    while(p<end){a+=src[p++];b+=a;}
    a%=65521u;b%=65521u;
  }
#else
  for(size_t p=0;p<n && ok;){
    size_t best=0,dist=0,limit=n-p<258?n-p:258;
    auto match=[&](size_t d){
      if(!d||d>p||d>32768||limit<3)return;
      if(src[p]!=src[p-d]||src[p+1]!=src[p-d+1]||src[p+2]!=src[p-d+2])return;
      size_t k=3;while(k<limit && src[p+k]==src[p+k-d])++k;
      if(k>best || (k==best && d<dist)){best=k;dist=d;}
    };
    if(limit>=3){
      match(1);match(3);match(stride);
      const uint16_t prev=hash[slot(p)];
      if(prev)match(p-(size_t(prev)-1));
    }
    const size_t consumed=best>=3?best:1;
    if(best>=3){
      unsigned l=0,d=0;
      while(l<28&&lb[l+1]<=best)++l;
      while(d<29&&db[d+1]<=dist)++d;
      symbol(257+l);put(unsigned(best-lb[l]),le[l]);
      put(reverse(d,5),5);put(unsigned(dist-db[d]),de[d]);
    }else symbol(src[p]);
    for(size_t q=p;q<p+consumed&&q+2<n;++q)hash[slot(q)]=uint16_t(q+1);
    p+=consumed;
  }
  symbol(256);if(count)byte(uint8_t(bits));
  uint32_t a=1,b=0;
  for(size_t p=0;p<n;++p){a+=src[p];if(a>=65521)a-=65521;b+=a;if(b>=65521)b-=65521;}
#endif
  byte(uint8_t(b>>8));byte(uint8_t(b));byte(uint8_t(a>>8));byte(uint8_t(a));
  return ok;
}
}
