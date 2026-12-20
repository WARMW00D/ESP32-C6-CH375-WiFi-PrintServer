#include "RasterDeflate.h"
#include <cstdio>
#include <vector>
#include <cstdlib>
int main(int argc,char** argv){
    if(argc!=4)return 2;
    FILE* in=fopen(argv[1],"rb");FILE* out=fopen(argv[2],"wb");
    if(!in||!out)return 2;
    std::vector<uint8_t> v;
    for(int c;(c=fgetc(in))!=EOF;)v.push_back(uint8_t(c));
    uint16_t hash[2048];
    bool ok=mobileprint::rasterDeflate(v.data(),v.size(),strtoul(argv[3],nullptr,10),hash,[&](uint8_t b){return fputc(b,out)!=EOF;});
    fclose(in);fclose(out);return ok?0:1;
}
