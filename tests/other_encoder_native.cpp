#include "PwgRaster.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static FILE* out;
static bool emit(const uint8_t* p,size_t n){return fwrite(p,1,n,out)==n;}
int main(int argc,char** argv){
    if(argc!=6)return 2;
    FILE* in=fopen(argv[1],"rb");out=fopen(argv[2],"wb");
    if(!in||!out)return 2;
    mobileprint::PwgRaster r(emit);
    r.setLanguage(!strcmp(argv[5],"ps")?mobileprint::OutputLanguage::PostScript:mobileprint::OutputLanguage::Pcl5,false);
    r.setFormat(!strcmp(argv[3],"urf"));r.setColor(atoi(argv[4])!=0);
    for(int c;(c=fgetc(in))!=EOF;){
      while(r.pending())if(!r.drain())goto bad;
      if(!r.feed(uint8_t(c)))goto bad;
    }
    while(r.pending())if(!r.drain())goto bad;
    if(!r.finish())goto bad;
    fprintf(stderr,"bands=%u white=%u raw=%u rle=%u delta=%u psFlate=%u psRle=%u\n",r.bands(),r.whiteRows(),r.pclRawRows(),r.mode2Rows(),r.mode3Rows(),r.psFlateBands(),r.psRleBands());
    fclose(in);fclose(out);return 0;
bad:
    fprintf(stderr,"%s\n",r.error()?r.error():"unknown");return 1;
}
