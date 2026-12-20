#include "SmartHomeTelemetry.h"
#include <cassert>
#include <cstdio>
struct Response {
 std::vector<std::string> names;std::vector<int> values;
 void text(int,const char* n,const std::string& v){if(std::string(n)=="marker-names"||(!names.empty()&&names.size()==1&&v=="Cyan"))names.push_back(v);}
 void integer(const char*,int v){values.push_back(v);}
};
int main(){
 smarthome::Status s;s.connected=true;s.port=0x18;
 s.markers={{"Black","#000000","toner",28},{"Cyan","#00FFFF","toner",41}};
 auto p=smarthome::bthome(s); assert(p.size()==19&&p[1]==0x0f&&p[2]==0&&p[10]==28&&p[12]==41&&p[18]==255);
 s.port=0x38;p=smarthome::bthome(s);assert(p[2]==1&&p[6]==1);
 s.connected=false;p=smarthome::bthome(s);assert(p.size()==15&&p[2]==0&&p[6]==255);
 s.markers[0].level=-2;Response r;smarthome::markerAttributes(r,s);assert(r.values[0]==-2&&r.values[1]==41);
 puts("PASS: shared telemetry encoding and IPP arrays");
}
