#pragma once
#include <string>
namespace mobileprint {
// Single logical printer, canonical AirPrint path and Windows IPP probe alias.
inline bool validIppRequestLine(const std::string& line) {
    for(const char* path:{"/ipp/print","/ipp/print/","/ipp/printer","/ipp/printer/"})
        for(const char* version:{"HTTP/1.0","HTTP/1.1"})
            if(line==std::string("POST ")+path+" "+version)return true;
    return false;
}
}
