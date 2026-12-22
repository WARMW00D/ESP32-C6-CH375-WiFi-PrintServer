#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>

namespace compactnum {
inline __attribute__((noinline)) std::string magnitude(uint32_t value,bool negative=false) {
  char b[12];char* end=b+sizeof(b);char* p=end;
  do{*--p=char('0'+value%10);value/=10;}while(value);
  if(negative)*--p='-';
  return std::string(p,size_t(end-p));
}
inline std::string decimal(uint32_t value){return magnitude(value);}
inline std::string signedDecimal(int32_t value){
  return magnitude(value<0?uint32_t(0)-uint32_t(value):uint32_t(value),value<0);
}
inline std::string sizeDecimal(size_t value){
#if SIZE_MAX > UINT32_MAX
  char b[21];char* end=b+sizeof(b);char* p=end;
  do{*--p=char('0'+value%10);value/=10;}while(value);
  return std::string(p,size_t(end-p));
#else
  return magnitude(uint32_t(value));
#endif
}
// tenths of KiB/s, rounded, no float formatting. bytes are uint32 on C6.
inline uint64_t kibPerSecond10(uint32_t bytes,uint32_t ms){
  return ms?(uint64_t(bytes)*10000+uint64_t(ms)*512)/(uint64_t(ms)*1024):0;
}
}
