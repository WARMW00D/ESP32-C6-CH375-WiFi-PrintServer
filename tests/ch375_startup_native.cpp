#include "Ch375Startup.h"
#include <cassert>
#include <vector>
#include <cstdio>
using namespace ch375startup;
enum { Cmd=0x10000, Pause=0x20000, Check=0x30000, Mode=0x40000, Connect=0x50000, Clear=0x60000 };
struct Mock {
  std::vector<unsigned> calls;
  unsigned pending=0;
  int fail=-1;
  bool record(unsigned n){calls.push_back(n);return int(calls.size()-1)!=fail;}
  void command(uint8_t cmd){record(Cmd|cmd);}
  void pause(uint32_t ms){record(Pause|ms);}
  bool check(uint8_t value){return record(Check|value);}
  bool irqPending(){return pending!=0;}
  void clearIrq(){record(Clear);--pending;}
  bool mode(uint8_t mode){return record(Mode|mode);}
  bool waitConnect(){return record(Connect);}
};
int main(){
  Mock m;m.pending=2;
  assert(resetController(m)==Stage::Done);
  assert((m.calls==std::vector<unsigned>{Cmd|5,Pause|200,Check|0x5A,Check|0xA5,Clear,Clear}));
  for(int fail:{2,3}){
    Mock bad;bad.fail=fail;
    assert(resetController(bad)==Stage::ChipCheck);
    assert(bad.calls.size()==unsigned(fail+1));
  }
  Mock irq;irq.pending=5;
  assert(resetController(irq)==Stage::StaleIRQ);
  assert(irq.pending==1);
  Mock ok;
  assert(prepareAttachedDevice(ok)==Stage::Done);
  assert((ok.calls==std::vector<unsigned>{Mode|6,Connect,Pause|100,Mode|7,Pause|30,Mode|6,Pause|100,Connect,Pause|300}));
  const int failureIndex[]={0,1,3,5,7};
  const Stage expected[]={Stage::HostMode,Stage::Attach,Stage::BusReset,Stage::HostRestore,Stage::Reattach};
  for(unsigned i=0;i<5;i++){
    Mock bad;bad.fail=failureIndex[i];
    assert(prepareAttachedDevice(bad)==expected[i]);
    assert(bad.calls.size()==unsigned(failureIndex[i]+1));
  }
  std::puts("PASS controller reset command, margins, stale IRQ bound, enumeration ordering and all failure stages");
}
