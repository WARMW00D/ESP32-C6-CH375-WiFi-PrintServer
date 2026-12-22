#pragma once
#include <string>
#include <stdint.h>
#include <vector>
#include <algorithm>
namespace pjlcap {
inline constexpr const char* categories[]={"ID","CONFIG","MEMORY","PAGECOUNT","STATUS","VARIABLES","USTATUS"};
inline int category(const std::string& s){for(int i=0;i<7;++i)if(s==categories[i])return i;return -1;}
inline std::string trim(std::string s){
  auto i=s.find_first_not_of(" \t\r\n");if(i==std::string::npos)return {};
  return s.substr(i,s.find_last_not_of(" \t\r\n")-i+1);
}
inline bool number(const std::string& s,uint32_t& v){
  if(s.empty())return false;
  uint64_t n=0;for(char c:s){if(c<'0'||c>'9')return false;n=n*10+c-'0';if(n>UINT32_MAX)return false;}
  v=uint32_t(n);return true;
}
// Accept only a matching INFO header and form-feed terminator. Preserve incomplete
// responses for diagnostics, never infer values from an unsolicited reply.
inline bool body(const std::string& raw,const std::string& cat,std::string& out){
  const std::string header="@PJL INFO "+cat;
  size_t i=raw.find(header);if(i==std::string::npos)return false;
  if(i && raw[i-1]!='\n' && raw[i-1]!='X')return false;
  size_t j=i+header.size();if(j>=raw.size()||(raw[j]!='\r'&&raw[j]!='\n'))return false;
  size_t end=raw.find('\f',j);if(end==std::string::npos)return false;
  out=trim(raw.substr(j,end-j));return true;
}
inline bool pageCount(const std::string& raw,uint32_t& count){
  std::string b;return body(raw,"PAGECOUNT",b)&&number(b,count);
}
inline uint32_t memoryKiB(const char* raw){
  // IEEE1284 MEM field, explicit KB/MB only; no guessed unit.
  std::string id=raw?raw:"";
  for(size_t p=0;p<id.size();){
    size_t e=id.find(';',p);if(e==std::string::npos)e=id.size();
    std::string f=trim(id.substr(p,e-p));p=e+1;
    if(f.compare(0,4,"MEM:"))continue;
    std::string v=trim(f.substr(4));if(!v.compare(0,4,"MEM="))v=trim(v.substr(4));
    if(v.size()<3)continue;
    auto u=v.substr(v.size()-2);uint32_t n=0;
    if(!number(trim(v.substr(0,v.size()-2)),n))continue;
    uint64_t k=u=="MB"?uint64_t(n)*1024:u=="KB"?n:0;
    if(k&&k<=2147483647)return uint32_t(k);
  }return 0;
}
struct Tray {std::string name,kind;};
struct Details {
  std::vector<Tray> inputs,outputs;
  std::vector<std::string> papers,languages;
  std::vector<uint32_t> resolutions;
  uint32_t installedBytes=0,availableBytes=0,largestBytes=0,defaultDpi=0;
  bool duplex=false,configKnown=false,variablesKnown=false;
  std::string paper;
};
inline std::vector<std::string> tokens(const std::string& b){
  // PJL keywords are ASCII; match the C locale's six whitespace characters.
  std::vector<std::string> v;
  auto space=[](unsigned char c){return c==' ' || (c>=9 && c<=13);};
  size_t i=0;
  while(i<b.size() && v.size()<2048){
    while(i<b.size() && space(b[i]))++i;
    const size_t start=i;
    while(i<b.size() && !space(b[i]))++i;
    if(i>start)v.emplace_back(b,start,i-start);
  }
  return v;
}
inline bool fieldNumber(const std::vector<std::string>& v,const std::string& name,uint32_t& n){
  for(const auto& t:v)if(t.compare(0,name.size()+1,name+"=")==0)return number(t.substr(name.size()+1),n);
  return false;
}
inline bool section(const std::vector<std::string>& v,const std::string& key,size_t& pos,uint32_t& n){
  for(size_t i=0;i+2<v.size();++i){
    if(v[i]!=key)continue;
    size_t j=i+1;if(key=="IN"||key=="OUT"){if(v[j++]!="TRAYS")continue;}
    if(j+1>=v.size()||v[j].size()<2||v[j][0]!='['||v[j+1]!="ENUMERATED]")continue;
    if(!number(v[j].substr(1),n)||n>64)return false;
    pos=j+2;return true;
  }return false;
}
inline std::vector<std::string> enumList(const std::vector<std::string>& v,const std::string& key){
  size_t p;uint32_t n;if(!section(v,key,p,n)||p+n>v.size())return {};
  return {v.begin()+p,v.begin()+p+n};
}
inline std::vector<Tray> trays(const std::vector<std::string>& v,const std::string& key,bool& duplex){
  size_t p;uint32_t n;if(!section(v,key,p,n)||n>16)return {};
  std::vector<Tray> r;
  for(unsigned i=0;i<n;++i){
    if(p+1>=v.size()||v[p]=="IN"||v[p]=="OUT"||v[p]=="PAPERS"||v[p]=="LANGUAGES")return {};
    r.push_back({v[p],v[p+1]});p+=2;
    if(key=="IN"&&p<v.size()&&v[p]=="DUPLEX"){duplex=true;++p;}
  }return r;
}
inline void parseConfig(const std::string& raw,Details& d){
  std::string b;if(!body(raw,"CONFIG",b))return;
  auto v=tokens(b);d.configKnown=true;d.duplex=false;
  d.inputs=trays(v,"IN",d.duplex);d.outputs=trays(v,"OUT",d.duplex);
  d.papers=enumList(v,"PAPERS");d.languages=enumList(v,"LANGUAGES");
  d.installedBytes=0;fieldNumber(v,"MEMORY",d.installedBytes);
}
inline void parseMemory(const std::string& raw,Details& d){
  std::string b;if(!body(raw,"MEMORY",b))return;
  auto v=tokens(b);fieldNumber(v,"TOTAL",d.availableBytes);fieldNumber(v,"LARGEST",d.largestBytes);
}
inline void parseVariables(const std::string& raw,Details& d){
  std::string b;if(!body(raw,"VARIABLES",b))return;
  auto v=tokens(b);d.variablesKnown=true;
  for(const auto& t:v){
    if(t=="DUPLEX=OFF"||t=="DUPLEX=ON")d.duplex=true;
    if(t.compare(0,6,"PAPER=")==0)d.paper=t.substr(6);
    if(t.compare(0,11,"RESOLUTION=")==0){
      uint32_t x=0;if(!number(t.substr(11),x)||!x||x>9600)continue;
      d.defaultDpi=x;d.resolutions.clear();
      for(const auto& n:enumList(v,t)){uint32_t dpi;if(number(n,dpi)&&dpi&&dpi<=9600)d.resolutions.push_back(dpi);}
    }
  }
}
struct Reply {std::string raw,state;uint32_t at=0;};
struct Cache {
  uint32_t generation=0; Reply replies[7]; Details details;
  void reset(uint32_t g){generation=g;details={};for(auto& r:replies)r={};}
};
}
