"""Run the sketch's HP EWS collector with simulated USB packets."""
from pathlib import Path
import tempfile
import subprocess

root=Path(__file__).resolve().parents[1]
src=next(root.glob('*.ino')).read_text()
collector=src[src.index('bool collectSupplyRaw('):src.index('// Manual read only;')]

pre=r'''
#include "SupplyDiag.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <deque>
#define PRINTSERVER_DEBUG 1
uint32_t t=0;
uint32_t millis(){return t;}
void delay(uint32_t n){t+=n;}
struct { template<typename... T> void printf(const char* fmt,T...x){std::printf(fmt,x...);} } Serial;
bool printerHasInEndpoint=true,ewsInToggle=false,ewsOutToggle=false;
uint8_t printerInEndpoint=1;
constexpr uint8_t CH375_CMD_SET_ENDP7=0x1d,CH375_CMD_SET_ENDP6=0x1c,USB_PID_IN=9,USB_PID_OUT=1;
std::deque<std::string> input;
std::string output;
unsigned inRequests=0,outRequests=0;
void ch375ToggleHostEndpoint(uint8_t,bool){}
void ch375WrUsbData(const uint8_t* b,uint8_t n){if(n)output.append((const char*)b,n);}
bool ch375IssueToken(uint8_t,uint8_t pid,uint32_t){if(pid==USB_PID_IN)++inRequests;else ++outRequests;return true;}
uint8_t ch375RdUsbDataInto(uint8_t* b,uint8_t n){
 if(input.empty())return 0;
 auto p=input.front();input.pop_front();
 assert(p.size()<=n);if(!p.empty())std::memcpy(b,p.data(),p.size());return p.size();
}
bool ch375DoBulkInTransfer(uint8_t,uint8_t*,uint8_t,uint8_t*,uint32_t){return false;}
'''
post=r'''
void reset(){t=inRequests=outRequests=0;output.clear();input.clear();}
void packets(std::string s){for(size_t p=0;p<s.size();p+=64)input.push_back(s.substr(p,64));}
int main(){
 supplydiag::Interface e;e.in=0x8b;e.out=0x0b;e.inMps=e.outMps=64;
 std::string first="HTTP/1.1 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus>";
 first.resize(2048,' ');
 const std::string last="<YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>1626</PagesRemaining></YellowSupply></SuppliesStatus></DeviceStatusPage>";
 std::string raw;
 reset();packets(first);for(int i=0;i<6;i++)input.push_back("");packets(last);
 assert(collectSupplyRaw(false,&e,raw,supplydiag::hplipRequest())&&raw==first+last);
 assert(output==supplydiag::hplipRequest());
 assert(outRequests==(output.size()+63)/64+(output.size()%64==0));
 assert(t==112);
 reset();raw.clear();packets(first);
 assert(collectSupplyRaw(false,&e,raw,supplydiag::hplipRequest())&&raw==first);
 assert(t==5000&&inRequests<150);
 reset();raw.clear();packets("HTTP/1.1 200 OK\r\n\r\n<SuppliesStatusPage></SuppliesStatusPage>");
 assert(collectSupplyRaw(false,&e,raw,supplydiag::hplipRequest(true)));
 assert(output==supplydiag::hplipRequest(true)&&t==0);
 // All eight SSP fields, missing trailer: bounded 300 ms idle,
 // not five seconds. Continue consuming until idle, not until field 8.
 reset();raw.clear();
 std::string ssp="HTTP/1.1 200 OK\r\n\r\n<SuppliesStatusPage>";
 for(auto c:{"Black","Cyan","Magenta","Yellow"}){
   ssp+="<"+std::string(c)+"Supply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>62</PercentRemaining><PagesRemaining>1638</PagesRemaining></"+c+"Supply>";
 }
 ssp+="</Y";
 packets(ssp);
 assert(collectSupplyRaw(false,&e,raw,supplydiag::hplipRequest(true)));
 assert(raw==ssp&&supplydiag::hpColorFieldsComplete(raw)&&supplydiag::hp(raw).partial);
 assert(t==300&&inRequests<40);
 reset();raw.clear();packets("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes 2029-2299/2300\r\n\r\n</DeviceStatusPage>");
 assert(collectSupplyRaw(false,&e,raw,supplydiag::rangeRequest(2029)));
 assert(output==supplydiag::rangeRequest(2029)&&supplydiag::httpStatus(raw)==206);
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td)/'test.cpp'
    p.write_text(pre+collector+post)
    for mode in (0,1):
        exe=Path(td)/'test'
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(root),f'-DEWS_HTTP_LEGACY={mode}',str(p),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
