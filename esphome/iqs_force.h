#pragma once
// IQS269A (Azoteq) RDY-line handling for the Hatch gen1 touch ring.
// RDY/INT is on GPIO33, active-low: the device holds it LOW when it is ready for I2C comms.
// Mirrors the stock firmware's force-communication routine (disasm FUNC 400f3898): drive RDY low
// as an output to request a window, release to input, then poll until the device holds it low.
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "soc/rtc.h"

extern "C" {
void esp_rom_delay_us(uint32_t us);
}

namespace iqs269 {

// Free GPIO33 from its RTC / touch-pad (XTAL_32K) function so it works as a plain digital RDY pin.
// GPIO33 == RTC_GPIO8 / TOUCH8; its pad defaults can route to the RTC mux, in which case the digital
// GPIO matrix never reaches the pad (our set_level/get_level do nothing). Stock ts_init clears bit 18
// of RTC_IO register 0x3ff4848c (mask 0xfffbffff) before using the pin — mirror that exactly.
inline void init_rdy_pin(int rdy_gpio) {
  // GPIO32/33 are the 32.768 kHz crystal pads (RTC_IO_XTAL_32K_PAD_REG @ 0x3ff4848c). Out of reset they are
  // in the analog XTAL32K function, so the digital GPIO matrix never reaches the pad. Disable the 32k
  // oscillator and hand the pad back to digital IO. (ESPHome sources the RTC slow clock from the internal
  // RC, so turning off the 32k crystal is safe here.)
  rtc_clk_32k_enable(false);
  rtc_gpio_deinit((gpio_num_t) rdy_gpio);
  volatile uint32_t *rtc_io = (volatile uint32_t *) 0x3ff4848c;
  *rtc_io &= 0xfffbffffu;                      // mirror stock ts_init's explicit X32N bit-18 clear
  gpio_set_direction((gpio_num_t) rdy_gpio, GPIO_MODE_INPUT);
  gpio_set_pull_mode((gpio_num_t) rdy_gpio, GPIO_PULLUP_ONLY);
}

// Loopback self-test: drive the pad low then high as output and read it back, to prove digital control.
// Returns true if the pad follows our output (rb_low==0 && rb_high==1).
inline bool pad_loopback_ok(int rdy_gpio, int &rb_low, int &rb_high, int &idle_pullup) {
  // INPUT_OUTPUT keeps the input buffer enabled while driving, so the readback is meaningful.
  gpio_set_direction((gpio_num_t) rdy_gpio, GPIO_MODE_INPUT_OUTPUT);
  gpio_set_level((gpio_num_t) rdy_gpio, 0); esp_rom_delay_us(80); rb_low = gpio_get_level((gpio_num_t) rdy_gpio);
  gpio_set_level((gpio_num_t) rdy_gpio, 1); esp_rom_delay_us(80); rb_high = gpio_get_level((gpio_num_t) rdy_gpio);
  gpio_set_direction((gpio_num_t) rdy_gpio, GPIO_MODE_INPUT);
  gpio_set_pull_mode((gpio_num_t) rdy_gpio, GPIO_PULLUP_ONLY);
  esp_rom_delay_us(80); idle_pullup = gpio_get_level((gpio_num_t) rdy_gpio);
  return rb_low == 0 && rb_high == 1;
}

// Request a communication window: pull RDY low briefly (output), then release to input (with pull-up).
inline void force_comms(int rdy_gpio) {
  gpio_set_direction((gpio_num_t) rdy_gpio, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t) rdy_gpio, 0);
  esp_rom_delay_us(2000);
  gpio_set_direction((gpio_num_t) rdy_gpio, GPIO_MODE_INPUT);
  gpio_set_pull_mode((gpio_num_t) rdy_gpio, GPIO_PULLUP_ONLY);
}

// Poll RDY until the device holds it low (ready). Returns true if ready within `tries` * 300us.
inline bool wait_ready(int rdy_gpio, int tries) {
  for (int i = 0; i < tries; i++) {
    if (gpio_get_level((gpio_num_t) rdy_gpio) == 0) return true;
    esp_rom_delay_us(300);
  }
  return false;
}

}  // namespace iqs269
