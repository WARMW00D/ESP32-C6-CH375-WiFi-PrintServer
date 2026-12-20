#include "PrinterDiscovery.h"
#include <cassert>
#include <cstdio>
int main(){
 using mobileprint::OutputLanguage;
 using namespace printerdiscovery;
 auto all=languagesFromId("MFG:Generic;CMD:PCL,PCLXL,POSTSCRIPT;");
 assert(selectOutputLanguage(all,"auto")==OutputLanguage::Pcl5);
 assert(selectOutputLanguage(all,"pcl6")==OutputLanguage::PclXL);
 assert(selectOutputLanguage(languagesFromId("CMD:PCLXL,POSTSCRIPT;"),"auto")==OutputLanguage::PclXL);
 assert(selectOutputLanguage(languagesFromId("CMD:PCL5C,PCLXL;"),"auto")==OutputLanguage::Pcl5);
 assert(selectOutputLanguage(all,"pcl5")==OutputLanguage::Pcl5);
 assert(selectOutputLanguage(all,"ps")==OutputLanguage::PostScript);
 assert(selectOutputLanguage(languagesFromId("CMD:PCL5E,POSTSCRIPT;"),"auto")==OutputLanguage::Pcl5);
 assert(selectOutputLanguage(languagesFromId("CMD:PCL6;"),"auto")==OutputLanguage::PclXL);
 assert(selectOutputLanguage(languagesFromId("CMD:PS;"),"auto")==OutputLanguage::PostScript);
 assert(selectOutputLanguage(languagesFromId("CMD:PDF;"),"auto")==OutputLanguage::None);
 std::puts("PASS: PCL5-first Auto, declared fallback, manual override");
}
