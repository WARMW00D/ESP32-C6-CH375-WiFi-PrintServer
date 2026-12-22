#include <cstring>
#include <cassert>
#include <fstream>
#include <iterator>
#include <thread>
#include "MobilePrint.h"
using namespace mobileprint;
static std::vector<uint8_t> sent,reference;
static bool failWrite=false,active=false;
static unsigned writes=0,flushes=0;
static std::thread::id mainThread;
static bool write(const uint8_t* p,size_t n){
  assert(std::this_thread::get_id()==mainThread&&active);
  ++writes;if(failWrite)return false;
  sent.insert(sent.end(),p,p+n);return true;
}
static bool collect(const uint8_t* p,size_t n){reference.insert(reference.end(),p,p+n);return true;}
static bool ready(){return true;}
static bool flush(){assert(std::this_thread::get_id()==mainThread);++flushes;return true;}
static void activity(bool b){assert(std::this_thread::get_id()==mainThread);active=b;}
static std::shared_ptr<Socket> enqueue(unsigned op,const std::vector<uint8_t>& doc={},bool chunk=false,unsigned id=0,const char* fmt="image/urf",unsigned dpi=600){
  Request req;req.id=42;Response q(req,op);
  q.text(0x45,"printer-uri","ipp://192.168.4.1:631/ipp/print");
  if(op==PrintJob||op==SendDocument||op==CreateJob){
    q.text(0x49,"document-format",fmt);
    if(op!=SendDocument){q.group(2);q.resolution("printer-resolution",dpi);}
  }
  if(id)q.integer("job-id",id);
  if(op==SendDocument)q.boolean("last-document",true);
  q.end();q.bytes.insert(q.bytes.end(),doc.begin(),doc.end());
  std::string h="POST /ipp/print HTTP/1.1\r\nContent-Type: application/ipp\r\n";
  h+=chunk?"Transfer-Encoding: chunked\r\n\r\n":"Content-Length: "+std::to_string(q.bytes.size())+"\r\n\r\n";
  auto p=std::make_shared<Socket>();p->input.assign(h.begin(),h.end());
  if(!chunk)p->input.insert(p->input.end(),q.bytes.begin(),q.bytes.end());
  else {
    size_t i=0;
    while(i<q.bytes.size()){
      size_t n=std::min(q.bytes.size()-i,(i%997)+1);
      char l[32];int k=snprintf(l,sizeof(l),"%zx\r\n",n);
      p->input.insert(p->input.end(),l,l+k);p->input.insert(p->input.end(),q.bytes.begin()+i,q.bytes.begin()+i+n);
      p->input.push_back('\r');p->input.push_back('\n');i+=n;
    }
    const char* end="0\r\nX-Test: ok\r\n\r\n";p->input.insert(p->input.end(),end,end+strlen(end));
  }
  WiFiServer::incoming.push_back(p);return p;
}
static void poll(Server& s){s.poll();++testMillis;std::this_thread::sleep_for(std::chrono::microseconds(100));}
static uint16_t wait(Server& s,std::shared_ptr<Socket> p){
  for(unsigned i=0;i<500000&&p->open;++i)poll(s);
  assert(!p->open);std::string r(p->output.begin(),p->output.end());size_t i=r.find("\r\n\r\n");assert(i!=std::string::npos);return be16(p->output.data()+i+6);
}
static void compare(Server& s,const std::vector<uint8_t>& doc,OutputLanguage lang,const char* fmt,unsigned dpi,bool chunk,size_t maxRead=SIZE_MAX){
  PwgRaster r(collect);r.setLanguage(lang);r.setFormat(!strcmp(fmt,"image/urf"));r.setColor(true);
  reference.clear();sent.clear();writes=flushes=0;
  for(uint8_t b:doc){while(r.pending())assert(r.drain());assert(r.feed(b));}
  while(r.pending())assert(r.drain());
  assert(r.finish());
  auto socket=enqueue(PrintJob,doc,chunk,0,fmt,dpi);socket->maxRead=maxRead;
  assert(wait(s,socket)==Ok);
  assert(sent==reference&&flushes==1&&!s.busy()&&!active);
  printf("PASS C6 single %s %u dpi %s: %zu bytes, %u blocks, exact stream\n",outputLanguageName(lang),dpi,chunk?"chunked":"fixed",sent.size(),writes);
}
int main(int argc,char** argv){
  assert(argc==4);mainThread=std::this_thread::get_id();
  std::ifstream in(argv[1],std::ios::binary);
  std::vector<uint8_t> doc((std::istreambuf_iterator<char>(in)),{});
  unsigned dpi=unsigned(atoi(argv[2]));const char* fmt=argv[3];
  static Server s(write,ready,flush,activity);s.begin();
  unsigned jobs=0;
  for(auto lang:{OutputLanguage::Pcl5,OutputLanguage::PclXL,OutputLanguage::PostScript}){
    if(dpi==1200&&lang==OutputLanguage::Pcl5)continue;
    s.configure(true,true,false,"Printer","",lang,true);
    compare(s,doc,lang,fmt,dpi,false);++jobs;
    compare(s,doc,lang,fmt,dpi,true);++jobs;
  }
  // Cancel while the worker may hold input/output slots; no pending
  // suffix may get written after cancel, and next job must work.
  auto job=enqueue(PrintJob,doc,false,0,fmt,dpi);++jobs;
  poll(s);assert(s.busy());
  auto cancel=enqueue(CancelJob,{},false,jobs);
  assert(wait(s,cancel)==Ok);
  assert(!s.busy()&&!active);wait(s,job);
  unsigned before=writes;
  for(int i=0;i<20;++i)poll(s);
  assert(writes==before);
  failWrite=true;writes=0;
  assert(wait(s,enqueue(PrintJob,doc,false,0,fmt,dpi))==InternalError);++jobs;
  assert(writes>=1&&!s.busy());
  failWrite=false;
  std::vector<uint8_t> bad(doc.begin(),doc.begin()+20);
  assert(wait(s,enqueue(PrintJob,bad,false,0,fmt,dpi))==BadRequest);++jobs;
  compare(s,doc,OutputLanguage::PostScript,fmt,dpi,false);++jobs;
  // CreateJob + SendDocument uses same worker lifecycle.
  assert(wait(s,enqueue(CreateJob,{},false,0,fmt,dpi))==Ok);++jobs;
  assert(s.busy());
  sent.clear();
  assert(wait(s,enqueue(SendDocument,doc,true,jobs,fmt,dpi))==Ok);
  assert(sent==reference&&!active&&!s.busy());
  puts("PASS cancel, USB failure, truncated raster, next job, CreateJob/SendDocument");
  compare(s,doc,OutputLanguage::PostScript,fmt,dpi,true,7);
  puts("PASS chunked input with short socket reads (7 bytes)");
  auto invalid=enqueue(PrintJob,doc,true,0,fmt,dpi);
  invalid->input[invalid->input.size()-2]='X'; // malformed final trailer terminator
  for(unsigned i=0;i<500000&&invalid->open;++i)poll(s);
  assert(!invalid->open);
  const std::string badResponse(invalid->output.begin(),invalid->output.end());
  assert(badResponse.find("HTTP/1.1 400 Bad Request")==0);
  assert(!s.busy()&&!active);
  puts("PASS malformed chunk framing");

}
