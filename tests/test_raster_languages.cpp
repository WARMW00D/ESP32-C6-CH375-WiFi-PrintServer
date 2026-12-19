#include <cassert>
#include <algorithm>
#include <vector>
#include <fstream>
#include <string>
#include "PwgRaster.h"
using namespace mobileprint;
static std::vector<uint8_t> v;
bool wr(const uint8_t*p,size_t n){v.insert(v.end(),p,p+n);return true;}
void put(std::vector<uint8_t>& h,size_t pos,uint32_t x){for(int i=3;i>=0;--i){h[pos+i]=x;x>>=8;}}
int main(int argc,char** argv){
 assert(argc==2);
 PwgRaster d(wr);
 for(auto language:{OutputLanguage::PostScript,OutputLanguage::PclXL})for(bool color:{false,true})for(unsigned dpi:{300u,600u}){
  d.reset();d.setLanguage(language,false);d.setFormat(true);d.setColor(color);d.setDuplex("two-sided-long-edge");v.clear();
  unsigned width=dpi==300?2480:4960,height=dpi==300?3508:7016;
  std::vector<uint8_t> src={'U','N','I','R','A','S','T',0,0,0,0,2};
  for(unsigned page=0;page<2;++page){
   std::vector<uint8_t> h(32);h[0]=color?24:8;h[1]=color?1:0;put(h,12,width);put(h,16,height);put(h,20,dpi);src.insert(src.end(),h.begin(),h.end());
   for(unsigned y=0;y<height;){unsigned r=std::min(16u,height-y);src.push_back(r-1);for(unsigned x=0;x<width;){unsigned n=std::min(128u,width-x);src.push_back(n-1);bool ink=y>=300+page*200 && y<600+page*200 && x>=256 && x<1024;src.push_back(ink?(color?255:0):255);if(color){src.push_back(ink?0:255);src.push_back(ink?0:255);}x+=n;}y+=r;}
  }
  for(uint8_t b:src){while(d.pending())assert(d.drain());assert(d.feed(b));}
  while(d.pending()) {assert(d.drain());}
  assert(d.finish()&&d.pages()==2);
  std::string file=std::string(argv[1])+"/generated-"+(color?"rgb":"mono")+"-"+std::to_string(dpi)+(language==OutputLanguage::PostScript?".ps":".pxl");
  std::ofstream out(file,std::ios::binary);out.write((const char*)v.data(),v.size());
 }
}
