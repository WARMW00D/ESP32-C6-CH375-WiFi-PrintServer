#include "PrinterDiscovery.h"
#include <cassert>
#include <cstdio>
using namespace printerdiscovery;
Bytes get(const Info& info,const Oid& key){
  Bytes vb=oid(key);append(vb,tlv(5,{}));
  Bytes payload=integer(1);append(payload,integer(0));append(payload,integer(0));
  append(payload,tlv(0x30,tlv(0x30,vb)));
  Bytes m=integer(0);append(m,str("public"));append(m,tlv(0xa0,payload));
  m=tlv(0x30,m);auto r=respond(m.data(),m.size(),info);
  View v{r.data(),r.size()}, msg{}, pdu{}, tmp{}, list{},var{},val{};uint8_t tag=0;
  assert(v.get(0x30,msg)&&msg.get(2,tmp)&&msg.get(4,tmp)&&msg.get(0xa2,pdu));
  assert(pdu.get(2,tmp)&&pdu.get(2,tmp));if(tmp.p[0])return {};
  assert(pdu.get(2,tmp)&&pdu.get(0x30,list)&&list.get(0x30,var)&&var.get(6,tmp)&&var.item(tag,val));
  return tlv(tag,Bytes(val.p,val.p+val.n));
}
int main(){
 uint32_t count=0;
 assert(pjlcap::pageCount("@PJL INFO PAGECOUNT\r\n123456\r\n\f",count)&&count==123456);
 assert(!pjlcap::pageCount("@PJL INFO PAGECOUNT\r\n123",count));
 assert(!pjlcap::pageCount("@PJL INFO STATUS\r\n123\f",count));
 assert(!pjlcap::pageCount("@PJL INFO PAGECOUNT\r\n4294967296\f",count));
 assert(pjlcap::memoryKiB("MFG:X;MEM:MEM=55MB;")==56320);
 assert(pjlcap::memoryKiB("MEM:64KB;")==64);
 assert(!pjlcap::memoryKiB("MEM:55;"));
 pjlcap::Details cp,p;
 pjlcap::parseConfig("@PJL INFO CONFIG\r\nIN TRAYS [2 ENUMERATED]\r\n\tINTRAY1 MP\r\n\tINTRAY2 PC\r\nOUT TRAYS [1 ENUMERATED]\r\n\tNORMAL FACEDOWN\r\nPAPERS [22 ENUMERATED] LETTER LEGAL EXECUTIVE FOOLSCAP FOURBYSIX FIVEBYEIGHT A4 A5 A6 JISB5 HUNDREDBYONEFIFTY SIXTEENK195X270 SIXTEENK184X260 ROC16K JPOST JPOSTD COM10 MONARCH B5 C5 DL CUSTOM LANGUAGES [3 ENUMERATED] PCLXL POSTSCRIPT PCL USTATUS [4 ENUMERATED] DEVICE JOB PAGE TIMED MEMORY=134217744\r\n\f",cp);
 pjlcap::parseVariables("@PJL INFO VARIABLES\r\nPAPER=A4 [22 ENUMERATED] LETTER LEGAL EXECUTIVE FOOLSCAP FOURBYSIX FIVEBYEIGHT A4 A5 A6 JISB5 HUNDREDBYONEFIFTY SIXTEENK195X270 SIXTEENK184X260 ROC16K JPOST JPOSTD COM10 MONARCH B5 C5 DL CUSTOM RESOLUTION=600 [1 ENUMERATED] 600\r\n\f",cp);
 pjlcap::parseConfig("@PJL INFO CONFIG\r\nIN TRAYS [2 ENUMERATED] INTRAY1 MP INTRAY2 PC DUPLEX OUT TRAYS [1 ENUMERATED] NORMAL FACEDOWN PAPERS [19 ENUMERATED] LETTER LEGAL A4 EXECUTIVE COM10 MONARCH C5 DL ISOB5 B5 CUSTOM JISB5 JPOST JPOSTD A5 FOOLSCAP ROC16K SIXTEENK184X260 SIXTEENK195X270 LANGUAGES [3 ENUMERATED] POSTSCRIPT PCLXL PCL USTATUS [4 ENUMERATED] DEVICE JOB PAGE TIMED MEMORY=67108848\r\n\f",p);
 pjlcap::parseMemory("@PJL INFO MEMORY\r\nTOTAL=53962016 LARGEST=31358960\r\n\f",p);
 pjlcap::parseVariables("@PJL INFO VARIABLES\r\nDUPLEX=OFF [2 ENUMERATED] OFF ON PAPER=A4 [2 ENUMERATED] LETTER A4 RESOLUTION=600 [3 ENUMERATED] 300 600 1200\r\n\f",p);
 assert(cp.inputs.size()==2 && cp.outputs.size()==1 && cp.papers.size()==22 && cp.languages.size()==3 && !cp.duplex && cp.resolutions.size()==1 && cp.installedBytes==134217744);
 assert(p.inputs.size()==2 && p.outputs.size()==1 && p.papers.size()==19 && p.duplex && p.resolutions.size()==3 && p.resolutions[2]==1200 && p.defaultDpi==600);
 assert(p.installedBytes==67108848 && p.availableBytes==53962016 && p.largestBytes==31358960);
 Extra ex;ex.countKnown=true;ex.pageCount=123456;ex.supplies={{"Black",28},{"Yellow",62}};
 Info i{"Printer","123","CMD:PCL,PCLXL,POSTSCRIPT;MEM:MEM=55MB;",true,false,0x18,0,&ex};
 assert(get(i,{1,3,6,1,2,1,25,2,2,0})==integer(56320));
 assert(get(i,{1,3,6,1,2,1,43,15,1,1,2,1,2})==integer(47));
 assert(get(i,{1,3,6,1,2,1,43,10,2,1,4,1,1})==integer(123456,0x41));
 assert(get(i,{1,3,6,1,2,1,43,11,1,1,9,1,4})==integer(62));
 assert(get(i,{1,3,6,1,2,1,43,11,1,1,9,1,2}).empty());
 ex.details=&p;
 assert(get(i,{1,3,6,1,2,1,25,2,2,0})==integer(67108848/1024));
 assert(get(i,{1,3,6,1,2,1,43,8,2,1,13,1,2})==str("INTRAY2"));
 assert(get(i,{1,3,6,1,2,1,43,8,2,1,9,1,2})==tlv(2,{0xfe}));
 assert(get(i,{1,3,6,1,2,1,43,8,2,1,13,1,3}).empty());
 assert(get(i,{1,3,6,1,2,1,43,9,2,1,7,1,1})==str("NORMAL"));
 i.ready=false;assert(get(i,{1,3,6,1,2,1,43,11,1,1,9,1,4}).empty());
 std::puts("PASS: PJL parser, reported memory, SNMP PDL/count/supply values and absent data");
}
