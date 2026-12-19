#pragma once

#include <string>
#include <vector>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
// The clock is one of two parts, chosen when the firmware is built (hatch_display's `bus:`):
//   - the display's own MCU, sent frames over UART1 (2nd generation Rest+ and Rest), or
//   - a VK16K33 (HT16K33-compatible) LED driver on I2C (1st generation Rest+, HBRESTPLUS). The same chip carries the
//     four lights underneath and scans three of the buttons; both are here too (set_indicators(), key()).
#ifdef USE_HATCH_DISPLAY_VK16K33
#include "esphome/components/i2c/i2c.h"
#else
#include "esphome/components/uart/uart.h"
#endif
#include "esphome/core/component.h"

namespace esphome::hatch_display {

#ifdef USE_HATCH_DISPLAY_VK16K33
using DisplayLink = i2c::I2CDevice;
#else
using DisplayLink = uart::UARTDevice;
#endif

class HatchDisplay : public Component, public DisplayLink {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_initial_brightness(uint8_t level) { this->brightness_ = level; }

  /// Show up to 4 characters, right-aligned ('.' after a character lights that digit's decimal point).
  void print(const std::string &text);
  /// Show text (as print()) with the colon off.
  void show_text(const std::string &text);
  /// Show static text over the latest base content. A zero duration holds it until replaced or cleared.
  void show_text_overlay(const std::string &text, uint32_t duration_ms = 3000);
  void clear_overlay() { if (this->overlay_active_) this->finish_overlay_(); }
  /// Temporarily scroll text once over the underlying display, then restore its latest content.
  /// Hold the first and last frames for 2000 ms each, with 500 ms steps; <=4 glyphs show for 2000 ms total.
  /// A new overlay replaces any previous overlay. Timings start when each frame is sent.
  void show_scrolling_text_once(const std::string &text);
  /// Slide text longer than four glyphs every 500 ms; hold the first and final frames for 2000 ms, then repeat.
  /// Decimal points attach to the preceding glyph. Repeating the same input preserves its position.
  void show_scrolling_text(const std::string &text);
  /// Show HH:MM (or H:MM) with the colon.
  void show_time(int hour, int minute, bool colon = true, bool pad_hour = false);
  void clear() { this->print(""); }
  void set_colon(bool on);
  /// 0 = brightest, 15 = off.
  void set_brightness(uint8_t level);
  uint8_t get_brightness() const { return this->brightness_; }
  /// The original firmware's own scale: 21 steps, 0 = dimmest (still lit), 20 = brightest. Its six lowest steps are
  /// dimmer than anything set_brightness() can give.
  void set_brightness_step(uint8_t step);
  /// The step last set with set_brightness_step(), or -1 when set_brightness() was used since.
  int get_brightness_step() const { return this->use_step_ ? this->step_ : -1; }

#ifdef USE_HATCH_DISPLAY_VK16K33
  /// The four lights under a 1st generation Rest+ (VK16K33 RAM byte 0x0A): bit 0 Wi-Fi, 1 battery, 2 lock, 3 mic.
  /// They share the chip, and so the clock's brightness; with the clock off they stay lit at its lowest level.
  void set_indicators(uint8_t bits);
  uint8_t get_indicators() const { return this->indicators_; }
  /// A key-scan bit of the chip (register 0x40): bit 0 Brightness -, 1 Brightness +, 2 Volume +. A bit counts once two
  /// reads in a row agree. All up while the chip has not answered.
  bool key(uint8_t bit) const { return (this->keys_ >> bit) & 1u; }
  /// The chip set up and answering. It is set up again by itself after it stops answering (its rail, a glitch).
  bool online() const { return this->chip_ready_; }
  /// Transactions with the chip that failed, since the start (a write of what is shown, a command, a key read).
  uint32_t bus_errors() const { return this->bus_errors_; }
  /// Key reads that did not agree with the one before (the last agreed state is kept meanwhile).
  uint32_t key_disagreements() const { return this->key_disagreements_; }
#endif

 protected:
  void set_segs_(const std::string &text);
  static void encode_text_(const std::string &text, uint8_t *output);
  struct ScrollState {
    std::vector<uint8_t> glyphs;
    size_t offset{0};
    uint32_t frame_ms{0};
    bool frame_pending{false};
  };
  static void init_scroll_(const std::string &text, ScrollState &scroll, uint8_t *output);
  static void set_scroll_frame_(ScrollState &scroll, uint8_t *output);
  /// Return false when a one-shot has finished; advance at most one frame per call.
  static bool advance_scroll_(ScrollState &scroll, uint8_t *output, uint32_t now, bool repeat);
  void finish_overlay_();
  void send_digits_() { this->digits_dirty_ = true; }
  /// Put one frame on the wire; false when it did not go (the VK16K33 not answering): it is sent again later.
  bool write_digits_(const uint8_t *segs, uint8_t misc);
  bool write_brightness_();
#ifdef USE_HATCH_DISPLAY_VK16K33
  bool chip_up_(uint32_t now);
  void poll_keys_(uint32_t now);
  bool command_(uint8_t command);
  void chip_lost_();
  /// Lit at all: a clock level other than "off", or a light underneath that is on.
  bool clock_lit_() const { return this->use_step_ || this->brightness_ < 15; }
  uint8_t indicators_{0};
  uint8_t keys_{0}, last_keys_read_{0};
  bool chip_ready_{false};
  uint32_t attempt_ms_{0}, key_ms_{0};
  uint32_t bus_errors_{0}, key_disagreements_{0};
#endif

  uint8_t segs_[4]{0, 0, 0, 0};
  uint8_t misc_{0};
  uint8_t brightness_{4};
  uint8_t step_{0};
  bool use_step_{false};
  // Frames are queued and sent from loop(), at most one per FRAME_GAP_MS: the display MCU drops a frame that
  // follows another too closely. Only the latest digits / brightness are sent.
  bool digits_dirty_{false};
  bool brightness_dirty_{false};
  bool last_was_digits_{false};  // the kind of the last frame sent: when both wait, the other kind goes next
  uint32_t last_frame_ms_{0};
  // The link to the display is one way: a frame it lost (it drops one that comes too soon after another, and a
  // line can glitch) is not known of. What is shown is therefore sent again now and then, the same as it is: a lost
  // brightness frame left the clock dark until the level next changed (blind-spot map, row 8).
  uint32_t last_brightness_ms_{0}, last_digits_ms_{0};
  bool brightness_sent_{false}, digits_sent_{false};
  bool scrolling_text_{false};
  std::string scroll_text_;
  ScrollState scroll_;
  ScrollState overlay_scroll_;
  bool overlay_scrolling_{false};
  bool overlay_active_{false};
  bool overlay_dirty_{false};
  uint8_t overlay_segs_[4]{0, 0, 0, 0};
  uint32_t overlay_started_ms_{0};
  uint32_t overlay_duration_ms_{0};
};

}  // namespace esphome::hatch_display
