#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include <algorithm>
namespace smarthome {
struct Marker { std::string name, color, type; int level=-2; };
struct Status {
  bool connected=false, running=false;
  int port=-1;
  std::vector<Marker> markers;
};
inline const char* color(const std::string& name) {
  if(name=="Black")return "#000000";
  if(name=="Cyan")return "#00FFFF";
  if(name=="Magenta")return "#FF00FF";
  if(name=="Yellow")return "#FFFF00";
  return "unknown";
}
inline bool known(const Status& s){return s.connected && s.port>=0;}
inline bool empty(const Status& s){return known(s)&&(s.port&0x20);}
inline bool problem(const Status& s){return known(s)&&((s.port&0x38)!=0x18);}
inline std::vector<uint8_t> bthome(const Status& s) {
  std::vector<uint8_t> p{0x40};
  auto add=[&](uint8_t id,int v){p.push_back(id);p.push_back(uint8_t(v));};
  if(known(s))add(0x0f,empty(s));
  add(0x19,s.connected);
  if(known(s))add(0x26,problem(s));
  add(0x27,s.running);
  // Fixed order even for monochrome/partial replies; -1 is unknown, not empty.
  for(const char* name:{"Black","Cyan","Magenta","Yellow","Color"}){
    int n=-1;
    if(s.connected)for(const auto& m:s.markers)if(m.name==name&&m.level>=0&&m.level<=100)n=m.level;
    add(0x59,n);
  }
  return p;
}
template<class Response> void markerAttributes(Response& r,const Status& s){
  if(s.markers.empty())return;
  for(size_t i=0;i<s.markers.size();++i)r.text(0x42,i?"":"marker-names",s.markers[i].name);
  for(size_t i=0;i<s.markers.size();++i)r.text(0x41,i?"":"marker-colors",s.markers[i].color);
  for(size_t i=0;i<s.markers.size();++i)r.text(0x44,i?"":"marker-types",s.markers[i].type);
  for(size_t i=0;i<s.markers.size();++i)r.integer(i?"":"marker-levels",s.markers[i].level);
  for(size_t i=0;i<s.markers.size();++i)r.integer(i?"":"marker-high-levels",100);
  for(size_t i=0;i<s.markers.size();++i)r.integer(i?"":"marker-low-levels",-1);
}
}
