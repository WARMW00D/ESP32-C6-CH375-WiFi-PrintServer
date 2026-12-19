#pragma once
#include <stdint.h>

// CH375DS1 v3E, section 7, page 14:
// TSX/TSC >= 1.5 us, TSD >= 0.6 us, RD/WR low >= 60 ns,
// TAS/TIH/TAH >= 5 ns, TON <= 30 ns, TE3 <= 4 us.
// Deliberate margins in mode 3; timings are not validated
// electrically on every wiring/module. CPU clock is read before each burst.
namespace ch375fast {
constexpr uint32_t setupNs = 250;
constexpr uint32_t pulseNs = 250;
constexpr uint32_t dataGapNs = 800;
constexpr uint32_t commandGapNs = 2000;
constexpr uint32_t endpointDelayUs = 6;
constexpr uint32_t shortResponseUs = 5;
constexpr uint32_t cycles(uint32_t mhz, uint32_t ns) {
    return (mhz * ns + 999u) / 1000u;
}
struct Timing {
    uint32_t setup, pulse, dataGap, commandGap;
};
inline Timing timing(uint32_t mhz) {
    return {cycles(mhz,setupNs),cycles(mhz,pulseNs),
            cycles(mhz,dataGapNs),cycles(mhz,commandGapNs)};
}
}
