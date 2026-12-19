#include "../SupplyDiag.h"
#include <cassert>
#include <iostream>
using namespace supplydiag;
int main(){
 uint8_t d[]={9,2,55,0,2,1,0,0x80,50,
 9,4,0,0,2,7,1,2,0,7,5,1,2,64,0,0,7,5,0x81,2,64,0,0,
 9,4,1,0,2,255,1,1,0,7,5,2,2,64,0,0,7,5,0x82,2,64,0,0};
 auto v=interfaces(d,sizeof d);
 assert(v.size()==2&&printer(v)->in==0x81&&ews(v)->out==2);
 assert(interfaces(d,sizeof d-1).empty());d[9]=0;assert(interfaces(d,sizeof d).empty());
 auto a=hp("HTTP/1.0 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus><BlackSupply><PercentRemaining>85</PercentRemaining></BlackSupply><CyanSupply><PercentRemaining>0</PercentRemaining></CyanSupply><MagentaSupply><PercentRemaining>Unknown</PercentRemaining></MagentaSupply></SuppliesStatus></DeviceStatusPage>");
 assert(a.levels.size()==3&&a.levels[0].percent==85&&a.levels[1].percent==0&&a.levels[2].percent==-1);
 assert(hp("HTTP/1.0 404 Error\r\n\r\n<DeviceStatusPage></DeviceStatusPage>").levels.empty());
 assert(hp("HTTP/1.0 200 OK\r\n\r\n<DeviceStatusPage><BlackSupply><PercentRemaining>99</PercentRemaining></BlackSupply>").levels.empty());
 // Live HP CP2025 capture: missing HTTP prefix and XML closing trailer.
 auto live=hp("/xml Expires: Thu, 01 Jan 1970 00:00:00 GMT\r\n\r\n"
 "<?xml version=\"1.0\"?><DeviceStatusPage xmlns=\"http://www.hp.com/schemas/imaging/pls/dev/1.0\"><DeviceStatus><StatusList/></DeviceStatus><SuppliesStatus>"
 "<BlackSupply><Status>0</Status><PercentRemaining>28</PercentRemaining><PagesRemaining>1103</PagesRemaining></BlackSupply>"
 "<CyanSupply><PercentRemaining>41</PercentRemaining><PagesRemaining>1088</PagesRemaining></CyanSupply>"
 "<MagentaSupply><PercentRemaining>57</PercentRemaining><PagesRemaining>2052</PagesRemaining></MagentaSupply>"
 "<YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>1626</PagesRemaining></YellowSupply> ");
 assert(live.partial&&live.levels.size()==4);
 int perc[]={28,41,57,62},pages[]={1103,1088,2052,1626};
 for(unsigned i=0;i<4;i++){assert(live.levels[i].percent==perc[i]);assert(live.levels[i].pages==pages[i]);}
 auto truncated=hp("HTTP/1.0 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus><BlackSupply><PercentRemaining>2</PercentRemaining></BlackSupply><CyanSupply><PercentRemaining>50</PercentRemaining>");
 assert(truncated.partial&&truncated.levels.size()==2&&truncated.levels[0].pages==-1&&truncated.levels[1].percent==50&&truncated.levels[1].pages==-1);
 const std::string completeFields="HTTP/1.1 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus>"
 "<BlackSupply><PercentRemaining>28</PercentRemaining><PagesRemaining>1103</PagesRemaining></BlackSupply>"
 "<CyanSupply><PercentRemaining>41</PercentRemaining><PagesRemaining>1088</PagesRemaining></CyanSupply>"
 "<MagentaSupply><PercentRemaining>57</PercentRemaining><PagesRemaining>2052</PagesRemaining></MagentaSupply>"
 "<YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>1626</PagesRemaining>";
 assert(hpColorFieldsComplete(completeFields));
 assert(!hpColorFieldsComplete(completeFields.substr(0,completeFields.size()-12)));
 auto cutYellow=hp("HTTP/1.1 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus><YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>162");
 assert(cutYellow.partial&&cutYellow.levels.size()==1&&cutYellow.levels[0].percent==62&&cutYellow.levels[0].pages==-1);
 auto cutValue=hp("HTTP/1.1 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus><YellowSupply><PercentRemaining>6");
 assert(cutValue.partial&&cutValue.levels.empty());
 auto error=hp("HTTP/1.0 404 Error\r\n\r\n<DeviceStatusPage><SuppliesStatus><BlackSupply><PercentRemaining>2</PercentRemaining></BlackSupply></SuppliesStatus></DeviceStatusPage>");
 assert(error.levels.empty());
 assert(xmlNumber("<pagesremaining>2147483648</pagesremaining>","pagesremaining",2147483647)==-1);
 auto b=canon("<cmd><ivec:operation>GetStatusResponse</ivec:operation><![CDATA[BST:04;CIR:CL=000,BK=UK;]]></cmd>");
 assert(b.levels.size()==2&&b.levels[0].percent==-1&&b.levels[1].percent==0);
 assert(canon("<cmd>GetStatusResponse;CIR:CL=100,BK=5;").levels.empty());
 assert(!complete("<cmd>EndJobResponse</cmd><cmd>GetStatusResponse",true));
 assert(complete("<cmd>GetStatusResponse</cmd>",true));
 assert(percentage("101")==-1&&percentage("-1")==-1&&percentage("100")==100&&percentage("0")==0);
 // Request formatting and exact legacy A/B compatibility.
 const auto req=request(false), legacy=request(true);
 assert(req.find("Connection: close\r\n")!=std::string::npos);
 assert(req.substr(req.size()-4)=="\r\n\r\n");
 for(size_t j=0;j<req.size();++j)if(req[j]=='\n')assert(j>0&&req[j-1]=='\r');
 assert(legacy=="GET /hp/device/info_device_status.xml HTTP/1.0\nContent-Length:0\nHost:localhost\nUser-Agent:ESP32-PrintServer\n\n");
 assert(request()==(EWS_HTTP_LEGACY?legacy:req));
 assert(ewsBackoffMs(1,0,5000,0)==2);
 assert(ewsBackoffMs(5,0,5000,0)==32);
 assert(ewsBackoffMs(6,0,5000,0)==50);
 assert(ewsBackoffMs(1000,4997,5000,0)==3);
 assert(ewsBackoffMs(1000,0,5000,14998)==2);
 assert(ewsBackoffMs(1000,5000,5000,5000)==0);
 assert(ewsBackoffMs(0,0,5000,0)==0);
 assert(ewsSample("abc\r\n",false)=="abc\\r\\n");
 assert(ewsSample("abcdef",true,3)=="def");
 assert(ewsSample(std::string("\x00\x1b",2),false)=="\\x00\\x1B");
 assert(ewsSummary(completeFields)=="HTTP start=yes, XML root=yes, XML end=no, percent=4, pages=4");
 assert(ewsSummary(completeFields.substr(0,completeFields.size()-12)).find("pages=3")!=std::string::npos);
 // HPLIP exact format and explicit probes.
 assert(hplipRequest()=="GET /hp/device/info_device_status.xml HTTP/1.0\nContent-Length:0\nHost:localhost\nUser-Agent:hplip\n\n");
 assert(hplipRequest(true).find("/hp/device/info_ssp.xml")!=std::string::npos);
 assert(rangeRequest(1872).find("Range: bytes=1872-\r\n")!=std::string::npos);
 const std::string header="HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n\r\n";
 assert(httpStatus(header)==200&&httpBodyOffset(header)==header.size());
 assert(rangeOffset(header+"abc")==3);
 assert(rangeOffset(header+"</DeviceStatusPage>")==std::string::npos);
 assert(rangeOffset("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nx")==std::string::npos);
 assert(httpStatus("HTTP/1.1 2000 fake")==-1);
 assert(contentRange("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes 3-9/10\r\n\r\nxyz")==" bytes 3-9/10");
 assert(complete("<SuppliesStatusPage></SuppliesStatusPage>",false));
 // Missing fields do not erase prior observations; age and freshness independent.
 HpCache cache;
 cache.update(live,1000);
 assert(cache.levels().size()==4&&!cache.stale());
 cache.update(cutYellow,2000);
 assert(cache.levels().size()==4&&cache.stale());
 auto y=cache.find("Yellow");
 assert(y&&y->percent.value==62&&!y->percent.stale&&y->percent.readAt==2000);
 assert(y->pages.value==1626&&y->pages.stale&&y->pages.readAt==1000);
 cache.update(Snapshot{},3000);assert(cache.find("Yellow")->percent.stale);
 cache.clear();assert(cache.levels().empty()&&!cache.stale());
 // Actual observed SSP structure: numeric SuppliesStatus in each
 // cartridge, individual fields complete, outer XML cut at </Y.
 const std::string ssp="HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n\r\n<SuppliesStatusPage xmlns=\"urn:test\">"
 "<BlackSupply><SuppliesStatus>0</SuppliesStatus><PartNumber>CC530A</PartNumber><PercentRemaining>28</PercentRemaining><PagesRemaining>1104</PagesRemaining></BlackSupply>"
 "<CyanSupply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>41</PercentRemaining><PagesRemaining>1085</PagesRemaining></CyanSupply>"
 "<MagentaSupply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>57</PercentRemaining><PagesRemaining>2061</PagesRemaining></MagentaSupply>"
 "<YellowSupply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>62</PercentRemaining><PagesRemaining>1638</PagesRemaining><Coverage8PercentAndHigher>288</Coverage8PercentAndHigher></Y";
 const auto sp=hp(ssp);
 assert(sp.partial&&sp.levels.size()==4&&hpColorFieldsComplete(ssp)&&hpHasNumbers(sp));
 assert(sp.levels[3].percent==62&&sp.levels[3].pages==1638);
 assert(!complete(ssp,false));
 assert(ewsSummary(ssp)=="HTTP start=yes, XML root=yes, XML end=no, percent=4, pages=4");
 const auto spFull=ssp+"ellowSupply></SuppliesStatusPage>";
 assert(!hp(spFull).partial&&complete(spFull,false));
 const auto spCut=ssp.substr(0,ssp.find("1638")+2);
 assert(hp(spCut).levels.size()==4&&hp(spCut).levels[3].pages==-1&&!hpColorFieldsComplete(spCut));
 assert(!hpHasNumbers(hp("HTTP/1.1 404 Error\r\n\r\n<SuppliesStatusPage></SuppliesStatusPage>")));
 const auto mono=hp("HTTP/1.1 200 OK\r\n\r\n<SuppliesStatusPage><BlackSupply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>50</PercentRemaining></BlackSupply></SuppliesStatusPage>");
 assert(hpHasNumbers(mono)&&mono.levels.size()==1&&!mono.partial);
 std::cout<<"USB descriptor, HP EWS XML and Canon IVEC parser tests passed\n";
}
