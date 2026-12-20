// The sleep program for the 1st generation Rest+'s coprocessor (in C: ESP-IDF's ULP macros are designated
// initializers out of declaration order, which C++ does not take). See hatch_gen1_power.cpp.
#include "sdkconfig.h"

#ifdef CONFIG_ULP_COPROC_TYPE_FSM

#include <stdint.h>

#include "esp32/ulp.h"
#include "soc/rtc_cntl_reg.h"

#include "ulp_sleep.h"

esp_err_t hatch_gen1_ulp_load(uint16_t low, uint16_t high, uint32_t armed_word, uint32_t adc_channel) {
  // The original's: the line (ADC1 `adc_channel`) averaged over four readings; below `low` (Volume -) wake; between
  // `low` and `high` (on battery) note it in `armed_word`; above `high` (the power) wake, if it was noted.
  enum { AVERAGE = 1, HIGH, WAKE, DONE };
  const ulp_insn_t program[] = {
      I_MOVI(R0, 0),
      I_STAGE_RST(),
      M_LABEL(AVERAGE),
      I_ADC(R1, 0, adc_channel),
      I_ADDR(R0, R0, R1),
      I_STAGE_INC(1),
      M_BSLT(AVERAGE, 4),
      I_RSHI(R0, R0, 2),
      M_BL(WAKE, low),
      M_BGE(HIGH, high),
      I_MOVI(R3, armed_word),
      I_MOVI(R2, 1),
      I_ST(R2, R3, 0),
      I_HALT(),
      M_LABEL(HIGH),
      I_MOVI(R3, armed_word),
      I_LD(R0, R3, 0),
      M_BL(DONE, 1),
      M_LABEL(WAKE),
      I_RD_REG(RTC_CNTL_LOW_POWER_ST_REG, RTC_CNTL_RDY_FOR_WAKEUP_S, RTC_CNTL_RDY_FOR_WAKEUP_S),
      I_ANDI(R0, R0, 1),
      M_BXZ(DONE),  // the chip not ready to be woken yet: the next run tries again
      I_WAKE(),
      I_END(),
      M_LABEL(DONE),
      I_HALT(),
  };
  RTC_SLOW_MEM[armed_word] = 0;
  size_t size = sizeof(program) / sizeof(ulp_insn_t);
  return ulp_process_macros_and_load(0, program, &size);
}

#endif  // CONFIG_ULP_COPROC_TYPE_FSM
