#include <cassert>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
#include <string>
#define PROGMEM
#include "PortalAssets.h"
#include "PortalPacked.h"
static void check(const uint8_t *in,size_t n,size_t size,const char *path){
  std::ifstream f(path,std::ios::binary);
  std::string expected((std::istreambuf_iterator<char>(f)),{});
  auto pos=expected.find("@PRINTSERVER_VERSION@");
  if(pos!=std::string::npos)expected.replace(pos,21,PRINTSERVER_VERSION);
  std::vector<uint8_t> result(size);
  assert(portalpacked::unpack(in,n,result.data(),size));
  assert(size==expected.size());
  assert(std::string(result.begin(),result.end())==expected);
  assert(!portalpacked::unpack(in,n-1,result.data(),size));
  assert(!portalpacked::unpack(in,n,result.data(),size-1));
  result.resize(size+1);
  assert(!portalpacked::unpack(in,n,result.data(),size+1));
  std::printf("PASS %s: %zu packed, %zu decoded\n",path,n,size);
}
int main(){
  check(DASHBOARD_PACKED,sizeof DASHBOARD_PACKED,DASHBOARD_SIZE,"portal/dashboard.html");
  check(WIFI_PACKED,sizeof WIFI_PACKED,WIFI_SIZE,"portal/wifi.html");
  uint8_t dst[6];
  const uint8_t match[]={0,42,130,1,0};
  assert(portalpacked::unpack(match,sizeof match,dst,sizeof dst));
  for(auto b:dst)assert(b==42);
  const uint8_t invalid[]={128,0,0};
  assert(!portalpacked::unpack(invalid,sizeof invalid,dst,sizeof dst));
}
