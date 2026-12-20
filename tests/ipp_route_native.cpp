#include "IppHttpRoute.h"
#include <cassert>
#include <cstdio>
int main(){
 using mobileprint::validIppRequestLine;
 for(const char* path:{"/ipp/print","/ipp/print/","/ipp/printer","/ipp/printer/"})
   for(const char* v:{"HTTP/1.0","HTTP/1.1"})assert(validIppRequestLine(std::string("POST ")+path+" "+v));
 for(const char* bad:{"GET /ipp/printer HTTP/1.1","POST /ipp/printerX HTTP/1.1","POST /ipp/nonexistent HTTP/1.1","POST /ipp/printer HTTP/2.0","POST /ipp/printer?x=1 HTTP/1.1","POST / HTTP/1.1"})assert(!validIppRequestLine(bad));
 puts("PASS: canonical and Windows routes, unknown routes rejected");
}
