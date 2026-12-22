#pragma once
#include <stdint.h>

// WCH CH375DS1, 5.4/5.9/7.3: RESET_ALL=05h, max TE1=40 ms;
// SET_USB_MODE 06h=host with SOF, 07h=bus reset.
// Margins are conservative test values, not a CH375 bus-speed change.
namespace ch375startup {
constexpr uint8_t resetAllCommand=0x05;
constexpr uint8_t hostMode=0x06;
constexpr uint8_t hostResetMode=0x07;
constexpr uint32_t chipResetMs=200;
constexpr uint32_t connectSettleMs=100;
constexpr uint32_t busResetMs=30;
constexpr uint32_t resetRecoveryMs=100;
constexpr uint32_t descriptorSettleMs=300;
enum class Stage : uint8_t { Done, ChipCheck, StaleIRQ, HostMode, Attach, BusReset, HostRestore, Reattach };
template<class IO>
Stage resetController(IO& io) {
  // RESET_ALL has no result byte. Wait before any new CH375 command.
  io.command(resetAllCommand);
  io.pause(chipResetMs);
  if (!io.check(0x5A) || !io.check(0xA5)) return Stage::ChipCheck;
  // Controller is in default disabled device mode; discard only stale IRQs
  // before enabling host, never a valid attach IRQ in host mode.
  for (uint8_t i=0;i<4 && io.irqPending();++i)io.clearIrq();
  return io.irqPending()?Stage::StaleIRQ:Stage::Done;
}
template<class IO>
Stage prepareAttachedDevice(IO& io) {
  if(!io.mode(hostMode))return Stage::HostMode;
  if(!io.waitConnect())return Stage::Attach;
  io.pause(connectSettleMs);
  if(!io.mode(hostResetMode))return Stage::BusReset;
  io.pause(busResetMs);
  if(!io.mode(hostMode))return Stage::HostRestore;
  io.pause(resetRecoveryMs);
  if(!io.waitConnect())return Stage::Reattach;
  io.pause(descriptorSettleMs);
  return Stage::Done;
}
}
