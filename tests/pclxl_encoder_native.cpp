#include "PwgRaster.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static FILE* out;
static bool emit(const uint8_t* p,size_t n){return fwrite(p,1,n,out)==n;}
int main(int argc,char** argv){
    if(argc!=5)return 2;
    FILE* in=fopen(argv[1],"rb");out=fopen(argv[2],"wb");
    if(!in||!out)return 2;
    mobileprint::PwgRaster r(emit);
    r.setLanguage(mobileprint::OutputLanguage::PclXL);
    r.setFormat(!strcmp(argv[3],"urf"));r.setColor(atoi(argv[4])!=0);
    for(int c;(c=fgetc(in))!=EOF;){
      while(r.pending())if(!r.drain())goto bad;
      if(!r.feed(uint8_t(c)))goto bad;
    }
    while(r.pending())if(!r.drain())goto bad;
    if(!r.finish())goto bad;
    fclose(in);fclose(out);return 0;
bad:
    fprintf(stderr,"%s\n",r.error()?r.error():"unknown");return 1;
}
