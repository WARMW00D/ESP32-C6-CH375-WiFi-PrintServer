#pragma once
#include "CompactNumbers.h"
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
    bool ssp=false;
    std::string rootEnd="</devicestatuspage>";
    if(root==std::string::npos){root=xml.find("<suppliesstatuspage");rootEnd="</suppliesstatuspage>";ssp=true;}
    if(root==std::string::npos)return s;
    auto rootOpenEnd=xml.find('>',root);
    if(rootOpenEnd==std::string::npos)return s;
    // SSP places the cartridge blocks directly under SuppliesStatusPage.
    // The per-cartridge <SuppliesStatus> is numeric, not a container.
    size_t p=ssp?rootOpenEnd+1:xml.find("<suppliesstatus>",rootOpenEnd);
    if(p==std::string::npos)return s;
    size_t e=ssp?xml.find(rootEnd,p):xml.find("</suppliesstatus>",p);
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
inline bool hpHasNumbers(const Snapshot& snapshot){
    for(const auto& l:snapshot.levels)if(l.percent>=0||l.pages>=0)return true;
    return false;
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
// Alternate legacy request is a compile-time A/B option for older USB EWS.
#ifndef EWS_HTTP_LEGACY
#define EWS_HTTP_LEGACY 0
#endif
inline std::string request(bool legacy=EWS_HTTP_LEGACY!=0){
    if(legacy)return "GET /hp/device/info_device_status.xml HTTP/1.0\nContent-Length:0\nHost:localhost\nUser-Agent:ESP32-PrintServer\n\n";
    return "GET /hp/device/info_device_status.xml HTTP/1.0\r\n"
           "Content-Length: 0\r\nHost: localhost\r\nUser-Agent: ESP32-PrintServer\r\n"
           "Connection: close\r\n\r\n";
}
// HPLIP-compatible request, and explicit read-only diagnostic probes.
// The alternative path is fixed; no arbitrary HTTP command is exposed.
inline std::string hplipRequest(bool ssp=false){
    return std::string("GET ")+(ssp?"/hp/device/info_ssp.xml":"/hp/device/info_device_status.xml")+
        " HTTP/1.0\nContent-Length:0\nHost:localhost\nUser-Agent:hplip\n\n";
}
inline int httpStatus(const std::string& raw){
    if(raw.compare(0,5,"HTTP/")!=0)return -1;
    auto p=raw.find(' ');
    if(p==std::string::npos||p+4>=raw.size())return -1;
    int status=0;
    for(size_t j=p+1;j<p+4;++j){if(raw[j]<'0'||raw[j]>'9')return -1;status=status*10+raw[j]-'0';}
    if(raw[p+4]!=' '&&raw[p+4]!='\r'&&raw[p+4]!='\n')return -1;
    return status;
}
inline size_t httpBodyOffset(const std::string& raw){
    if(httpStatus(raw)<0)return std::string::npos;
    auto p=raw.find("\r\n\r\n");if(p!=std::string::npos)return p+4;
    p=raw.find("\n\n");return p==std::string::npos?p:p+2;
}
inline size_t rangeOffset(const std::string& raw){
    auto p=httpBodyOffset(raw);
    if(httpStatus(raw)!=200||p==std::string::npos||p>=raw.size())return std::string::npos;
    auto header=lower(raw.substr(0,p));
    if(header.find("transfer-encoding:")!=std::string::npos||header.find("content-encoding:")!=std::string::npos)return std::string::npos;
    if(lower(raw).find("</devicestatuspage>")!=std::string::npos)return std::string::npos;
    return raw.size()-p; // Range is a BODY offset, never the USB byte count.
}
inline std::string rangeRequest(size_t offset){
    return "GET /hp/device/info_device_status.xml HTTP/1.1\r\nHost: localhost\r\nUser-Agent: hplip\r\nConnection: close\r\nRange: bytes="+compactnum::sizeDecimal(offset)+"-\r\n\r\n";
}
inline std::string contentRange(const std::string& raw){
    auto n=httpBodyOffset(raw);if(n==std::string::npos)return {};
    auto h=raw.substr(0,n),l=lower(h);
    auto p=l.find("\ncontent-range:");if(p==std::string::npos)return {};
    p+=15;auto e=h.find_first_of("\r\n",p);
    return h.substr(p,e==std::string::npos?e:e-p);
}
// Cache each valid number independently, for the current attached printer only.
// An absent/truncated field never overwrites a previously validated number.
struct HpField {int value;uint32_t readAt;bool stale;HpField(int v=-1,uint32_t t=0,bool old=false):value(v),readAt(t),stale(old){}};
struct HpCachedLevel {const char* name;HpField percent,pages;};
class HpCache {
    std::vector<HpCachedLevel> items;
public:
    HpCache(){clear();}
    void clear(){items.clear();for(auto name:{"Black","Cyan","Magenta","Yellow"})items.push_back({name,{},{}});}
    const HpCachedLevel* find(const char* name)const{
        for(const auto& item:items)if(std::string(item.name)==name)return &item;
        return nullptr;
    }
    void update(const Snapshot& fresh,uint32_t now){
        for(auto& c:items){
            c.percent.stale=c.percent.value>=0;c.pages.stale=c.pages.value>=0;
            for(const auto& l:fresh.levels)if(std::string(l.name)==c.name){
                if(l.percent>=0)c.percent={l.percent,now,false};
                if(l.pages>=0)c.pages={l.pages,now,false};
            }
        }
    }
    std::vector<Level> levels()const{
        std::vector<Level> out;
        for(const auto& c:items)if(c.percent.value>=0||c.pages.value>=0)
            out.push_back({c.name,c.percent.value,c.pages.value});
        return out;
    }
    bool stale()const{for(const auto& c:items)if(c.percent.stale||c.pages.stale)return true;return false;}
};
// Back off on successive ZLPs; never extend the original idle/read deadlines.
inline uint32_t ewsBackoffMs(unsigned streak,uint32_t idle,uint32_t idleLimit,
                            uint32_t elapsed,uint32_t totalLimit=15000){
    if(!streak||idle>=idleLimit||elapsed>=totalLimit)return 0;
    const uint32_t pause=streak>=6?50u:(1u<<streak);
    return std::min(pause,std::min(idleLimit-idle,totalLimit-elapsed));
}
// Sanitise control/binary bytes so reply samples do not alter terminal state.
inline std::string ewsSample(const std::string& raw,bool tail,size_t limit=128){
    const size_t n=std::min(raw.size(),limit),start=tail?raw.size()-n:0;
    std::string out;
    const char* hex="0123456789ABCDEF";
    for(size_t p=start;p<start+n;++p){
        unsigned char c=raw[p];
        if(c=='\r')out+="\\r";
        else if(c=='\n')out+="\\n";
        else if(c=='\t')out+="\\t";
        else if(c=='\\')out+="\\\\";
        else if(c>=32&&c<=126)out+=char(c);
        else{out+="\\x";out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
inline std::string ewsSummary(const std::string& raw){
    const auto xml=lower(raw);
    const auto snap=hp(raw);
    unsigned percent=0,pages=0;
    for(const auto& l:snap.levels){if(l.percent>=0)++percent;if(l.pages>=0)++pages;}
    return std::string("HTTP start=")+(xml.compare(0,5,"http/")==0?"yes":"no")+
        ", XML root="+((xml.find("<devicestatuspage")!=std::string::npos||xml.find("<suppliesstatuspage")!=std::string::npos)?"yes":"no")+
        ", XML end="+((xml.find("</devicestatuspage>")!=std::string::npos||xml.find("</suppliesstatuspage>")!=std::string::npos)?"yes":"no")+
        ", percent="+compactnum::decimal(percent)+", pages="+compactnum::decimal(pages);
}
inline bool complete(const std::string& s,bool isCanon){if(isCanon){auto p=s.find("GetStatusResponse");return p!=std::string::npos&&s.find("</cmd>",p)!=std::string::npos;}auto xml=lower(s);return xml.find("</devicestatuspage>")!=std::string::npos||xml.find("</suppliesstatuspage>")!=std::string::npos;}
}

