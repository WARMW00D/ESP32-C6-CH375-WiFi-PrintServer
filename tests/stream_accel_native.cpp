#include "PwgRaster.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <random>
#include <chrono>
#include <algorithm>
using namespace mobileprint;
static FILE* out;
static bool emit(const uint8_t* p,size_t n){return fwrite(p,1,n,out)==n;}
#ifndef C6_BASELINE_ORIGINAL
static void kernels(){
  std::mt19937 rng(3643);
  std::vector<uint8_t> in(11000),dst(1300),ref(1300),packed(24000);
  static const uint8_t bayer[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
  for(unsigned k=0;k<2000;++k){
    const unsigned width=1+rng()%9921,margin=rng()%32,row=rng()%4,depth=k%2?8:1;
    const bool ink=(k&2)!=0;
    for(auto&v:in)v=uint8_t(rng());
    // Exact-sized input validates the unaligned final input byte, using ASan.
    const size_t n=depth==1?(width+margin+7)/8:width+margin;
    std::vector<uint8_t> src(in.begin(),in.begin()+n);
    std::fill(ref.begin(),ref.end(),0);
    for(unsigned x=0;x<width;++x){
      unsigned pos=x+margin;
      bool bit=depth==1?(((src[pos/8]&(128>>(pos&7)))!=0)==ink):
                         src[pos]<unsigned(bayer[row&3][pos&3])*16+8;
      if(bit)ref[x/8]|=128>>(x&7);
    }
    const size_t bytes=(width+7)/8;
    std::vector<uint8_t> exact(bytes,0x55);
    rasterMonoBits(src.data(),exact.data(),width,margin,row,depth,ink);
    assert(std::equal(exact.begin(),exact.end(),ref.begin()));
    size_t rle=packBits(src.data(),src.size(),packed.data());
    assert(rle==packBitsSize(src.data(),src.size()));
    // Repeat-heavy datasets and literal/run boundary sizes.
    for(size_t i=0;i<src.size();++i)src[i]=uint8_t(i/(1+k%137));
    assert(packBits(src.data(),src.size(),packed.data())==packBitsSize(src.data(),src.size()));
  }
  printf("PASS 2000 mono/PackBits cases, exact-sized buffers, arbitrary bit offsets and Bayer phases\n");
}
#endif
int main(int argc,char** argv){
#ifndef C6_BASELINE_ORIGINAL
  if(argc==1){kernels();return 0;}
#endif
  if(argc!=7)return 2;
  FILE* in=fopen(argv[1],"rb");out=fopen(argv[2],"wb");
  if(!in||!out)return 2;
  PwgRaster r(emit);
  const char* lang=argv[5];
  r.setLanguage(!strcmp(lang,"xl")?OutputLanguage::PclXL:!strcmp(lang,"ps")?OutputLanguage::PostScript:OutputLanguage::Pcl5);
  r.setFormat(!strcmp(argv[3],"urf"));r.setColor(atoi(argv[4])!=0);
  unsigned block=unsigned(atoi(argv[6]));if(!block||block>8192)return 2;
  std::vector<uint8_t> buf(block);
  size_t total=0;
  auto t=std::chrono::steady_clock::now();
  for(size_t n;(n=fread(buf.data(),1,buf.size(),in))!=0;) {
    total+=n;
    for(size_t i=0;i<n;){
      while(r.pending())if(!r.drain())goto bad;
#if MOBILE_PRINT_STREAM_ACCEL
      size_t used=0;
      if(!r.feedBlock(buf.data()+i,n-i,used))goto bad;
      assert(used>0&&used<=n-i);i+=used;
#else
      if(!r.feed(buf[i++]))goto bad;
#endif
    }
  }
  while(r.pending())if(!r.drain())goto bad;
  if(!r.finish())goto bad;
  assert(r.inputBytes()==total);
  printf("%llu bytes in, %llu bytes out, %.2f ms\n",(unsigned long long)r.inputBytes(),(unsigned long long)r.pclBytes(),std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());
  fclose(in);fclose(out);return 0;
bad:
  fprintf(stderr,"%s\n",r.error()?r.error():"unknown");fclose(in);fclose(out);return 1;
}
