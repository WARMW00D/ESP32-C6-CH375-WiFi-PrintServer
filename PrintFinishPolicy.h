#pragma once
// CH375 OUT is synchronous: every data packet is acknowledged before the
// caller returns. No pending queue needs an extra zero-length packet.
// Only for A/B compatibility testing; not used for EP0 or PJL/EWS.
#ifndef CH375_PRINT_ZLP
#define CH375_PRINT_ZLP 0
#endif
namespace printfinish {
constexpr bool autoZlp = CH375_PRINT_ZLP != 0;
template<class SendZlp>
bool finish(bool ready, SendZlp sendZlp) {
  if (!ready) return false;
  return !autoZlp || sendZlp();
}
}
