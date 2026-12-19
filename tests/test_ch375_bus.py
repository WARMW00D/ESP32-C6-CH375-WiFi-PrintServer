"""Compile the actual low-level sketch functions against simulated GPIO."""
from pathlib import Path
import tempfile
import subprocess
import re
root=Path(__file__).resolve().parents[1]
src=next(root.glob('*.ino')).read_text()
defines='\n'.join(re.findall(r'^#define CH375_(?:D[0-7]_PIN|RD_PIN|WR_PIN|A0_PIN|INT_PIN|CMD_\w+|USB_INT_SUCCESS)\s+[^\n]+',src,re.M))
pins=src[src.index('const uint8_t CH375_D_PINS'):src.index('const int RESET_BUTTON_PIN')]
part=src[src.index('enum Ch375BusDir'):src.index('// Определена ниже (секция передач)')]
part+=src[src.index('void ch375WrUsbData(const uint8_t *buf, uint8_t len) {'):src.index('// Where the time of a print job goes:')]
mock=r'''
#include <cstdint>
#include <cassert>
#include <vector>
#include <deque>
#include <utility>
#include <cstdio>
#include "Ch375FastTiming.h"
#define LOW 0
#define HIGH 1
#define OUTPUT 1
#define INPUT 0
#define GPIO_OUT_W1TS_REG 1
#define GPIO_OUT_W1TC_REG 2
#define GPIO_IN_REG 3
#if CH375_FAST_BUS
#define CH375_BUS_DELAY_US 1
#else
#define CH375_BUS_DELAY_US 3
#endif
uint32_t cyclesNow=0;
uint32_t getCpuFrequencyMhz(){return 160;}
uint32_t esp_cpu_get_cycle_count(){return ++cyclesNow;}
void delayMicroseconds(uint32_t us){cyclesNow+=160*us;}
unsigned long millis(){return cyclesNow/160000;}
void yield(){}
void pinMode(uint8_t,int){}
struct { template<typename... T> void printf(const char*,T...){} } Serial;
'''
mock2=r'''
uint32_t gpio=(1u<<CH375_RD_PIN)|(1u<<CH375_WR_PIN);
std::deque<uint8_t> in;
std::vector<std::pair<bool,uint8_t>> out;
uint32_t regRead(int){
  assert(!(gpio&(1u<<CH375_RD_PIN)));
  assert(!in.empty());
  uint32_t v=0;
  for(unsigned i=0;i<8;i++) if(in.front()&(1u<<i))v|=1u<<CH375_D_PINS[i];
  return v;
}
void regWrite(int r,uint32_t v){
  auto old=gpio;
  if(r==GPIO_OUT_W1TS_REG)gpio|=v;else gpio&=~v;
  if(!(old&(1u<<CH375_WR_PIN))&&(gpio&(1u<<CH375_WR_PIN))){
    uint8_t byte=0;
    for(unsigned i=0;i<8;i++) if(gpio&(1u<<CH375_D_PINS[i]))byte|=1u<<i;
    out.emplace_back(bool(gpio&(1u<<CH375_A0_PIN)),byte);
  }
  if(!(old&(1u<<CH375_RD_PIN))&&(gpio&(1u<<CH375_RD_PIN))){
    assert(!in.empty());in.pop_front();
  }
}
#define REG_WRITE regWrite
#define REG_READ regRead
void digitalWrite(uint8_t p,bool h){regWrite(h?1:2,1u<<p);}
int digitalRead(uint8_t p){if(p==CH375_INT_PIN)return LOW;return (regRead(3)>>p)&1;}
'''
test=r'''
int main(){
  for(uint32_t mhz: {80,160,240}){
    auto t=ch375fast::timing(mhz);
    assert(t.setup*1000>=mhz*250);
    assert(t.pulse*1000>=mhz*250);
    assert(t.dataGap*1000>=mhz*800);
    assert(t.commandGap*1000>=mhz*2000);
  }
#if CH375_FAST_BUS
  ch375FastBusInit();
#endif
  uint8_t data[64];
  for(int j=0;j<64;j++)data[j]=uint8_t(j*137);
  ch375WrUsbData(data,64);
  assert(out.size()==66);
  assert(out[0]==std::make_pair(true,uint8_t(CH375_CMD_WR_USB_DATA7)));
  assert(out[1]==std::make_pair(false,uint8_t(64)));
  for(int j=0;j<64;j++)assert(out[j+2]==std::make_pair(false,data[j]));
  out.clear();
  ch375WrUsbData(nullptr,0);
  assert(out.size()==2);
  assert(out[1]==std::make_pair(false,uint8_t(0)));
  in.push_back(64);
  for(auto b:data)in.push_back(b);
  uint8_t result[65]={};
  result[64]=123;
  assert(ch375RdUsbDataInto(result,64)==64);
  assert(in.empty()&&result[64]==123);
  for(int j=0;j<64;j++)assert(result[j]==data[j]);
  in={3,0x55,0xaa,0x77};
  assert(ch375RdUsbDataInto(result,2)==2);
  assert(in.empty()&&result[0]==0x55&&result[1]==0xaa);
  in={0};
  assert(ch375RdUsbDataInto(nullptr,0)==0&&in.empty());
  out.clear();
  in={0x14};
  uint8_t status=0;
  assert(ch375WaitInterrupt(status)&&status==0x14&&in.empty());
  assert(out.size()==1&&out[0]==std::make_pair(true,uint8_t(CH375_CMD_GET_STATUS)));
  out.clear();
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,true);
  assert(out.size()==2&&out[1]==std::make_pair(false,uint8_t(0xc0)));
  puts("CH375 mode " STR(CH375_FAST_BUS) ": simulated transfers OK");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'bus.cpp'
    p.write_text(mock+defines+'\n'+pins+mock2+part+'\n#define STR2(x) #x\n#define STR(x) STR2(x)\n'+test)
    for mode in range(4):
        exe=Path(d)/'bus'
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-O2','-I'+str(root),f'-DCH375_FAST_BUS={mode}',str(p),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
