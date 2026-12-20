#pragma once
// The 1st generation Rest+'s sleep program for the coprocessor (ulp_sleep.c).
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Loads the program at the start of the RTC slow memory and clears its note at `armed_word` (a word index, past the
/// program, inside the memory reserved for the coprocessor). It reads ADC1 channel `adc_channel`.
esp_err_t hatch_gen1_ulp_load(uint16_t low, uint16_t high, uint32_t armed_word, uint32_t adc_channel);

#ifdef __cplusplus
}
#endif
