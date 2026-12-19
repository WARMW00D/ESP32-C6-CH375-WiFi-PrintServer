#pragma once
// Wait relative to the actual strobe edge, using wrap-safe CPU cycle arithmetic.
// A longer interruption only widens the pulse; no interrupts are disabled.
static inline __attribute__((always_inline)) void ch375WaitCycles(uint32_t count) {
  const uint32_t start=esp_cpu_get_cycle_count();
  while(uint32_t(esp_cpu_get_cycle_count()-start)<count) {}
}

static inline __attribute__((always_inline)) void ch375FastWritePulse(uint8_t value,const ch375fast::Timing& timing,uint32_t gap) {
  const uint32_t mask=ch375DataSetMask[value];
  REG_WRITE(GPIO_OUT_W1TC_REG,ch375DataPinsMask & ~mask);
  REG_WRITE(GPIO_OUT_W1TS_REG,mask);
  ch375WaitCycles(timing.setup);
  REG_WRITE(GPIO_OUT_W1TC_REG,1UL << CH375_WR_PIN);
  ch375WaitCycles(timing.pulse);
  REG_WRITE(GPIO_OUT_W1TS_REG,1UL << CH375_WR_PIN);
  ch375WaitCycles(gap);
}

static inline __attribute__((always_inline)) uint8_t ch375FastReadPulse(const ch375fast::Timing& timing) {
  REG_WRITE(GPIO_OUT_W1TC_REG,1UL << CH375_RD_PIN);
  ch375WaitCycles(timing.pulse); // data valid <=30 ns; RD low >=250 ns
  const uint8_t data=ch375BusRead();
  REG_WRITE(GPIO_OUT_W1TS_REG,1UL << CH375_RD_PIN);
  ch375WaitCycles(timing.dataGap);
  return data;
}
