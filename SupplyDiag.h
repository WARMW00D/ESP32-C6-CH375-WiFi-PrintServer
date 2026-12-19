#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include <algorithm>
#include <ctype.h>
namespace supplydiag {
struct Interface {
    uint8_t number=0, alt=0, cls=0, sub=0, proto=0, in=0, out=0;
    uint16_t inMps=0,outMps=0;
};
inline std::vector<Interface> interfaces(const uint8_t* d,size_t n) {
    std::vector<Interface> v;
    if(n<9||d[1]!=2||d[0]<9||size_t(d[2]|(d[3]<<8))!=n)return v;
    for(size_t p=0;p<n;) {
        if(p+2>n||d[p]<2||p+d[p]>n) return {};
        const uint8_t* a=d+p;
        if(a[1]==4&&a[0]>=9) {
            Interface i;i.number=a[2];i.alt=a[3];i.cls=a[5];i.sub=a[6];i.proto=a[7];v.push_back(i);
        } else if(a[1]==5&&a[0]>=7&&!v.empty()&&(a[3]&3)==2&&(a[2]&15)) {
            auto &i=v.back();uint16_t m=uint16_t(a[4]|(a[5]<<8))&2047;
            if(a[2]&128){if(!i.in){i.in=a[2];i.inMps=m;}}
            else if(!i.out){i.out=a[2];i.outMps=m;}
        }
        p+=a[0];
    }
    return v;
}
inline const Interface* ews(const std::vector<Interface>& v) {
    for(const auto& i:v)if(i.alt==0&&i.cls==255&&i.sub==1&&i.proto==1&&i.in&&i.out&&i.inMps&&i.outMps&&i.inMps<=64&&i.outMps<=64)return &i;
    return nullptr;
}
inline const Interface* printer(const std::vector<Interface>& v) {
    const Interface* first=nullptr;
    for(const auto& i:v)if(i.alt==0&&i.cls==7&&i.sub==1&&i.out&&i.outMps&&i.outMps<=64){
        if(i.proto==2&&i.in)return &i;
        if(!first)first=&i;
    }
    return first;
}
struct Level { const char* name; int percent; int pages; };
struct Snapshot {
    std::vector<Level> levels;
    std::string source,detail;
    bool partial=false;
};
inline std::string lower(std::string s) {for(char& c:s)c=char(tolower(static_cast<unsigned char>(c)));return s;}
inline int percentage(const std::string& value){
    size_t i=0;while(i<value.size()&&isspace((unsigned char)value[i]))++i;
    int n=0;size_t start=i;
    while(i<value.size()&&isdigit((unsigned char)value[i])){n=n*10+value[i++]-'0';if(n>100)return -1;}
    if(i==start)return -1;
    while(i<value.size()&&isspace((unsigned char)value[i]))++i;
    return i==value.size()?n:-1;
}
inline int xmlNumber(const std::string& xml,const std::string& tag,int maxValue){
    const std::string open="<"+tag+">",close="</"+tag+">";
    size_t p=xml.find(open);if(p==std::string::npos)return -1;
    p+=open.size();size_t e=xml.find(close,p);if(e==std::string::npos)return -1;
    while(p<e&&isspace((unsigned char)xml[p]))++p;
    int n=0;size_t first=p;
    while(p<e&&isdigit((unsigned char)xml[p])){
        int digit=xml[p++]-'0';
        if(n>maxValue/10||(n==maxValue/10&&digit>maxValue%10))return -1;
        n=n*10+digit;
    }
    if(p==first)return -1;
    while(p<e&&isspace((unsigned char)xml[p]))++p;
    return p==e?n:-1;
}
inline Snapshot hp(const std::string& raw){
    Snapshot s;s.source="HP EWS XML";
    auto xml=lower(raw);
    bool httpOk=false;
    // Some USB EWS responses have a truncated header or trailer. Never
    // accept a known HTTP error; require the correct XML root and supply blocks.
    if(xml.compare(0,5,"http/")==0){
        auto sp=xml.find(' ');
        if(sp==std::string::npos||xml.substr(sp+1,3)!="200")return s;
        httpOk=true;
    }
    size_t root=xml.find("<devicestatuspage");
    std::string rootEnd="</devicestatuspage>";
    if(root==std::string::npos){root=xml.find("<suppliesstatuspage");rootEnd="</suppliesstatuspage>";}
    if(root==std::string::npos)return s;
    auto rootOpenEnd=xml.find('>',root);
    if(rootOpenEnd==std::string::npos)return s;
    size_t p=xml.find("<suppliesstatus>",rootOpenEnd);
    if(p==std::string::npos)return s;
    size_t e=xml.find("</suppliesstatus>",p);
    size_t rootClose=xml.find(rootEnd,rootOpenEnd);
    s.partial=!httpOk||e==std::string::npos||rootClose==std::string::npos;
    size_t stop=e==std::string::npos?xml.size():e;
    if(rootClose!=std::string::npos)stop=std::min(stop,rootClose);
    if(stop<p)return s;
    auto body=xml.substr(p,stop-p);
    for(auto c:{"Black","Cyan","Magenta","Yellow"}){
        std::string tag=lower(c)+"supply";
        size_t a=body.find("<"+tag+">");if(a==std::string::npos)continue;
        size_t b=body.find("</"+tag+">",a);
        const bool closed=b!=std::string::npos;
        if(!closed)b=body.size();
        // Keep only fully received fields, never consume a different cartridge.
        for(auto other:{"Black","Cyan","Magenta","Yellow"}){
            auto next=body.find("<"+lower(other)+"supply>",a+1);
            if(next!=std::string::npos)b=std::min(b,next);
        }
        auto block=body.substr(a,b-a);
        int level=xmlNumber(block,"percentremaining",100);
        int pages=xmlNumber(block,"pagesremaining",2147483647);
        if(!closed)s.partial=true;
        if(closed||level>=0||pages>=0)s.levels.push_back({c,level,pages});
    }
    if(s.partial&&!s.levels.empty())s.detail="Partial USB reply: only fully received values shown.";
    return s;
}
// A shortened idle wait is safe only when the full set of common CMYK
// readings (percent AND estimated pages) is already present. Keep the
// partial-reply flag even when all of these fields have been received.
inline bool hpColorFieldsComplete(const std::string& raw){
    const auto snap=hp(raw);
    unsigned complete=0;
    for(const auto& l:snap.levels)if(l.percent>=0&&l.pages>=0)++complete;
    return complete==4;
}
inline Snapshot canon(const std::string& raw){
    Snapshot s;s.source="Canon IVEC";
    auto op=raw.find("GetStatusResponse");if(op==std::string::npos)return s;
    auto close=raw.find("</cmd>",op);if(close==std::string::npos)return s;
    auto p=raw.find("CIR:",op);if(p==std::string::npos||p>=close)return s;
    auto e=raw.find(';',p);if(e==std::string::npos)e=raw.find("]]>",p);
    if(e==std::string::npos||e>close)return s;
    std::string cir=raw.substr(p+4,e-p-4);
    for(auto key:{"BK=","CL="}){
        size_t a=0;
        while(a<cir.size()){
            size_t b=cir.find(',',a);if(b==std::string::npos)b=cir.size();
            if(cir.compare(a,3,key)==0){s.levels.push_back({key[0]=='B'?"Black":"Color",percentage(cir.substr(a+3,b-a-3)),-1});break;}
            a=b+1;
        }
    }
    if(raw.find("MarkerSupplyEmpty")!=std::string::npos)s.detail="Supply empty";
    else if(raw.find("MarkerSupplyMissing")!=std::string::npos)s.detail="Supply missing";
    else if(raw.find("MarkerSupplyAttention")!=std::string::npos||raw.find("MarkerSupplyLow")!=std::string::npos)s.detail="Supply low";
    return s;
}
inline std::string request(){return "GET /hp/device/info_device_status.xml HTTP/1.0\nContent-Length:0\nHost:localhost\nUser-Agent:ESP32-PrintServer\n\n";}
inline bool complete(const std::string& s,bool isCanon){if(isCanon){auto p=s.find("GetStatusResponse");return p!=std::string::npos&&s.find("</cmd>",p)!=std::string::npos;}return lower(s).find("</devicestatuspage>")!=std::string::npos;}
}
