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
 std::cout<<"USB descriptor, HP EWS XML and Canon IVEC parser tests passed\n";
}
