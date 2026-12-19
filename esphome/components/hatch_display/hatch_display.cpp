#include "hatch_display.h"

#include <cstdio>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::hatch_display {

static const char *const TAG = "hatch_display";

#ifndef USE_HATCH_DISPLAY_VK16K33
static const uint8_t FRAME_DIGITS = 0x08, FRAME_BRIGHTNESS = 0x18;
#endif
static const uint8_t MISC_COLON = 0x01;
static const uint8_t SEG_DP = 0x80;
// Stock waits for TX done plus 10 ticks after every frame; 100 ms covers a 100 Hz tick.
static const uint32_t FRAME_GAP_MS = 100;
// How often what is shown is sent again unchanged (see last_brightness_ms_).
static const uint32_t REFRESH_MS = 30000;
static const uint32_t SCROLL_STEP_MS = 500;
static const uint32_t SCROLL_START_PAUSE_MS = 2000;
static const uint32_t SCROLL_END_PAUSE_MS = 2000;

// Stock font, ASCII 0x20..0x7E (firmware table at 0x3f486910).
static const uint8_t FONT[95] = {
    0x00, 0x86, 0x22, 0x7e, 0x6d, 0xd2, 0x46, 0x20, 0x29, 0x0b, 0x21, 0x70, 0x10, 0x40, 0x80, 0x52,  // ' '../
    0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f, 0x09, 0x0d, 0x61, 0x48, 0x43, 0xd3,  // 0..?
    0x5f, 0x77, 0x7c, 0x39, 0x5e, 0x79, 0x71, 0x3d, 0x76, 0x30, 0x1e, 0x75, 0x38, 0x15, 0x37, 0x3f,  // @..O
    0x73, 0x6b, 0x33, 0x6d, 0x78, 0x3e, 0x3e, 0x2a, 0x76, 0x6e, 0x5b, 0x39, 0x64, 0x0f, 0x23, 0x08,  // P.._
    0x02, 0x5f, 0x7c, 0x58, 0x5e, 0x7b, 0x71, 0x6f, 0x74, 0x10, 0x0c, 0x75, 0x30, 0x14, 0x54, 0x5c,  // `..o
    0x73, 0x67, 0x50, 0x6d, 0x78, 0x1c, 0x1c, 0x14, 0x76, 0x6e, 0x5b, 0x46, 0x30, 0x70, 0x01,        // p..~
};
#ifndef USE_HATCH_DISPLAY_VK16K33
// Brightness bytes for level 0..15 (stock table at 0x3f432e0c). Level 0 is brightest, 15 is off.
static const uint8_t BRIGHTNESS[16] = {0xfe, 0x7e, 0xbe, 0x3e, 0xde, 0x5e, 0x9e, 0x1e,
                                       0xee, 0x6e, 0xae, 0x2e, 0xce, 0x4e, 0x8e, 0x0e};

// The 21 steps the stock firmware uses for its clock setting (index = setting x 21 / 65536; table at 0x3f41a9d7,
// read out by the owner), dimmest first. The upper fifteen are the lit levels of the table above.
static const uint8_t BRIGHTNESS_STEP[21] = {0x88, 0x84, 0x8c, 0x82, 0x8a, 0x86, 0x8e, 0x4e, 0xce, 0x2e, 0xae,
                                            0x6e, 0xee, 0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe};
#endif

static uint8_t encode(char c) { return (c >= 0x20 && c <= 0x7e) ? FONT[c - 0x20] : 0x00; }

void HatchDisplay::setup() {
  // The display stays dark until it gets a brightness frame. Blank it first, as stock does.
  this->send_digits_();
  this->set_brightness(this->brightness_);
}

void HatchDisplay::loop() {
  uint32_t now = millis();
#ifdef USE_HATCH_DISPLAY_VK16K33
  if (!this->chip_up_(now))
    return;
  this->poll_keys_(now);
  if (!this->chip_ready_)
    return;  // it stopped answering just now
#endif
  if (this->overlay_active_) {
    if (this->overlay_scrolling_) {
      if (!this->advance_scroll_(this->overlay_scroll_, this->overlay_segs_, now, false))
        this->finish_overlay_();
      else if (this->overlay_scroll_.frame_pending)
        this->overlay_dirty_ = true;
    } else if (this->overlay_duration_ms_ != 0 && now - this->overlay_started_ms_ >= this->overlay_duration_ms_) {
      this->finish_overlay_();
    }
  }
  if (!this->overlay_active_ && this->scrolling_text_) {
    this->advance_scroll_(this->scroll_, this->segs_, now, true);
    if (this->scroll_.frame_pending)
      this->send_digits_();
  }
  // Not while a text scrolls or something is shown over the clock: those send frames of their own all the time.
  if (this->brightness_sent_ && now - this->last_brightness_ms_ >= REFRESH_MS)
    this->brightness_dirty_ = true;
  if (this->digits_sent_ && !this->overlay_active_ && !this->scrolling_text_ && now - this->last_digits_ms_ >= REFRESH_MS)
    this->digits_dirty_ = true;
  bool send_digits = this->overlay_active_ ? this->overlay_dirty_ : this->digits_dirty_;
  if (!send_digits && !this->brightness_dirty_)
    return;
  if (now - this->last_frame_ms_ < FRAME_GAP_MS)
    return;
  // Digits first, so the display is blanked before its first brightness frame lights it at boot. After that, when
  // both wait, the kind that was not sent last goes: a readout that changes with every frame (a held button's
  // number) would otherwise keep a new brightness waiting for as long as the button is held.
  if (send_digits && this->brightness_dirty_ && this->last_was_digits_)
    send_digits = false;
  this->last_was_digits_ = send_digits;
  if (send_digits) {
    const uint8_t *segs = this->overlay_active_ ? this->overlay_segs_ : this->segs_;
    if (!this->write_digits_(segs, uint8_t(this->overlay_active_ ? 0 : (this->misc_ & 0x07))))
      return;
    this->last_digits_ms_ = now;
    this->digits_sent_ = true;
    if (this->overlay_active_)
      this->overlay_dirty_ = false;
    else
      this->digits_dirty_ = false;
    ScrollState &scroll = this->overlay_active_ ? this->overlay_scroll_ : this->scroll_;
    if (scroll.frame_pending && (this->overlay_active_ ? this->overlay_scrolling_ : this->scrolling_text_)) {
      scroll.frame_ms = millis();
      scroll.frame_pending = false;
    }
  } else {
    if (!this->write_brightness_())
      return;
    this->brightness_dirty_ = false;
    this->last_brightness_ms_ = now;
    this->brightness_sent_ = true;
  }
  this->last_frame_ms_ = millis();
}

#ifndef USE_HATCH_DISPLAY_VK16K33
bool HatchDisplay::write_digits_(const uint8_t *segs, uint8_t misc) {
  uint8_t f[6] = {FRAME_DIGITS, segs[0], segs[1], segs[2], segs[3], misc};
  this->write_array(f, sizeof(f));
  // The wait for the bytes to leave (3.4 ms for the longer frame) is not for their order, which the UART keeps by
  // itself: it is so that the pause is counted from the frame's end, as the original counts it.
  this->flush();
  return true;
}

bool HatchDisplay::write_brightness_() {
  uint8_t f[2] = {FRAME_BRIGHTNESS, this->use_step_ ? BRIGHTNESS_STEP[this->step_] : BRIGHTNESS[this->brightness_]};
  this->write_array(f, sizeof(f));
  this->flush();
  return true;
}

void HatchDisplay::dump_config() {
  ESP_LOGCONFIG(TAG, "Hatch clock display:\n  Brightness level: %u (0 = brightest, 15 = off)", this->brightness_);
  this->check_uart_settings(19200, 1, uart::UART_CONFIG_PARITY_ODD, 8);
}
#endif

void HatchDisplay::print(const std::string &text) {
  this->scrolling_text_ = false;
  this->scroll_.frame_pending = false;
  this->set_segs_(text);
  this->send_digits_();
}

void HatchDisplay::show_text(const std::string &text) {
  this->misc_ &= ~MISC_COLON;
  this->print(text);
}

void HatchDisplay::show_scrolling_text(const std::string &text) {
  if (this->scrolling_text_ && this->scroll_text_ == text)
    return;
  this->scrolling_text_ = true;
  this->scroll_text_ = text;
  this->misc_ &= ~MISC_COLON;
  this->init_scroll_(text, this->scroll_, this->segs_);
  this->send_digits_();
}

void HatchDisplay::init_scroll_(const std::string &text, ScrollState &scroll, uint8_t *output) {
  scroll.glyphs.clear();
  for (char c : text) {
    if (c == '.' && !scroll.glyphs.empty())
      scroll.glyphs.back() |= SEG_DP;
    else
      scroll.glyphs.push_back(encode(c));
  }
  scroll.offset = 0;
  set_scroll_frame_(scroll, output);
}

void HatchDisplay::set_scroll_frame_(ScrollState &scroll, uint8_t *output) {
  memset(output, 0, 4);
  size_t count = scroll.glyphs.size() < 4 ? scroll.glyphs.size() : 4;
  for (size_t i = 0; i < count; i++)
    output[4 - count + i] = scroll.glyphs[scroll.offset + i];
  scroll.frame_pending = true;
}

bool HatchDisplay::advance_scroll_(ScrollState &scroll, uint8_t *output, uint32_t now, bool repeat) {
  if (scroll.frame_pending || (repeat && scroll.glyphs.size() <= 4))
    return true;
  bool at_end = scroll.glyphs.size() <= 4 || scroll.offset == scroll.glyphs.size() - 4;
  uint32_t interval = at_end ? SCROLL_END_PAUSE_MS
                             : (scroll.offset == 0 ? SCROLL_START_PAUSE_MS : SCROLL_STEP_MS);
  if (now - scroll.frame_ms < interval)
    return true;
  if (at_end && !repeat)
    return false;
  scroll.offset = at_end ? 0 : scroll.offset + 1;
  set_scroll_frame_(scroll, output);
  return true;
}

void HatchDisplay::show_scrolling_text_once(const std::string &text) {
  this->init_scroll_(text, this->overlay_scroll_, this->overlay_segs_);
  this->overlay_active_ = true;
  this->overlay_scrolling_ = true;
  this->overlay_dirty_ = true;
}

void HatchDisplay::finish_overlay_() {
  this->overlay_active_ = false;
  this->overlay_scrolling_ = false;
  this->overlay_dirty_ = false;
  if (this->scrolling_text_) {
    this->scroll_.offset = 0;
    this->set_scroll_frame_(this->scroll_, this->segs_);
  }
  this->send_digits_();
}

void HatchDisplay::show_text_overlay(const std::string &text, uint32_t duration_ms) {
  this->encode_text_(text, this->overlay_segs_);
  this->overlay_scrolling_ = false;
  this->overlay_started_ms_ = millis();
  this->overlay_duration_ms_ = duration_ms;
  this->overlay_active_ = true;
  this->overlay_dirty_ = true;
}

void HatchDisplay::set_segs_(const std::string &text) {
  this->encode_text_(text, this->segs_);
}

void HatchDisplay::encode_text_(const std::string &text, uint8_t *output) {
  uint8_t segs[4] = {0, 0, 0, 0};
  // Walk backwards so the text is right-aligned and a '.' attaches to the character before it.
  int digit = 3;
  for (int i = int(text.size()) - 1; i >= 0 && digit >= 0; i--) {
    if (text[i] == '.' && i > 0) {
      segs[digit] = encode(text[i - 1]) | SEG_DP;
      i--;
    } else {
      segs[digit] = encode(text[i]);
    }
    digit--;
  }
  memcpy(output, segs, sizeof(segs));
}

void HatchDisplay::show_time(int hour, int minute, bool colon, bool pad_hour) {
  char buf[8];
  snprintf(buf, sizeof(buf), pad_hour ? "%02d%02d" : "%2d%02d", hour % 100, minute % 100);
  this->misc_ = colon ? (this->misc_ | MISC_COLON) : (this->misc_ & ~MISC_COLON);
  this->print(buf);
}

void HatchDisplay::set_colon(bool on) {
  this->misc_ = on ? (this->misc_ | MISC_COLON) : (this->misc_ & ~MISC_COLON);
  this->send_digits_();
}

void HatchDisplay::set_brightness_step(uint8_t step) {
#ifdef USE_HATCH_DISPLAY_VK16K33
  const bool was_lit = this->clock_lit_();
#endif
  this->step_ = step > 20 ? 20 : step;
  this->use_step_ = true;
  this->brightness_dirty_ = true;
#ifdef USE_HATCH_DISPLAY_VK16K33
  if (!was_lit)
    this->digits_dirty_ = true;  // out of "off" (see set_brightness)
#endif
}
void HatchDisplay::set_brightness(uint8_t level) {
#ifdef USE_HATCH_DISPLAY_VK16K33
  const bool was_lit = this->clock_lit_();
#endif
  this->brightness_ = level > 15 ? 15 : level;
  this->use_step_ = false;
  this->brightness_dirty_ = true;
#ifdef USE_HATCH_DISPLAY_VK16K33
  // "Off" blanks the digits where the lights underneath keep the chip on: into or out of it they are written again.
  if (was_lit != this->clock_lit_())
    this->digits_dirty_ = true;
#endif
}

#ifdef USE_HATCH_DISPLAY_VK16K33
// The VK16K33 of the 1st generation Rest+ (I2C 0x70, on the top assembly's rail: GPIO23). Measured on a unit
// (docs/rest-plus-gen1-protocol.md): display RAM bytes 0, 2, 4 and 6 are the four digits left to right, in the same
// segment order as the font above (the original's table at 0x3f40965e is the same glyphs); byte 8 is the colon; byte
// 0x0A holds the four lights underneath. Commands are single bytes; the key-scan bits are register 0x40.
static const uint8_t VK_OSC_ON = 0x21, VK_DISPLAY_ON = 0x81, VK_DISPLAY_OFF = 0x80, VK_DIM = 0xE0;
static const uint8_t VK_KEYS = 0x40;
static const uint8_t VK_DIGIT_AT[4] = {0, 2, 4, 6};
static const uint8_t VK_COLON_AT = 8, VK_INDICATORS_AT = 0x0A, VK_RAM_USED = 11;
// The chip is powered with the rail that GPIO23 switches on; the original waits about 600 ms before it talks to it.
static const uint32_t VK_POWER_UP_MS = 1000;
static const uint32_t VK_RETRY_MS = 1000;
static const uint32_t VK_KEY_POLL_MS = 40;

// Brightness on the chip's own scale (16 duty steps, 0 = 1/16 .. 15 = full). The 2nd generation's levels (0 =
// brightest .. 14 dimmest lit, 15 off) and the original's 21 clock steps (0 dimmest lit .. 20 brightest) are spread
// over it.
static uint8_t vk_dim(bool use_step, uint8_t step, uint8_t level) {
  if (use_step)
    return static_cast<uint8_t>((step * 15u + 10u) / 20u);
  return level >= 15 ? 0 : static_cast<uint8_t>(15 - level);
}

bool HatchDisplay::command_(uint8_t command) { return this->write(&command, 1) == i2c::ERROR_OK; }

void HatchDisplay::chip_lost_() {
  this->bus_errors_++;
  if (this->chip_ready_)
    ESP_LOGW(TAG, "VK16K33 stopped answering; setting it up again");
  this->chip_ready_ = false;
  this->keys_ = 0;
  this->attempt_ms_ = millis() | 1u;
}

bool HatchDisplay::chip_up_(uint32_t now) {
  if (this->chip_ready_)
    return true;
  if (now < VK_POWER_UP_MS || (this->attempt_ms_ != 0 && now - this->attempt_ms_ < VK_RETRY_MS))
    return false;
  this->attempt_ms_ = now | 1u;
  if (!this->command_(VK_OSC_ON)) {
    this->bus_errors_++;
    return false;
  }
  this->chip_ready_ = true;
  ESP_LOGI(TAG, "VK16K33 answering at 0x%02X", this->address_);
  // Everything is written afresh: the chip forgets it all when its rail goes.
  this->digits_dirty_ = true;
  this->brightness_dirty_ = true;
  this->last_frame_ms_ = now - FRAME_GAP_MS;
  return true;
}

void HatchDisplay::poll_keys_(uint32_t now) {
  if (now - this->key_ms_ < VK_KEY_POLL_MS)
    return;
  this->key_ms_ = now;
  uint8_t reg = VK_KEYS, value = 0;
  if (this->write(&reg, 1) != i2c::ERROR_OK || this->read(&value, 1) != i2c::ERROR_OK) {
    this->chip_lost_();
    return;
  }
  // Only the three bits the buttons use; a reading counts once the next one agrees with it.
  value &= 0x07;
  if (value == this->last_keys_read_)
    this->keys_ = value;
  else if (this->last_keys_read_ != this->keys_)
    this->key_disagreements_++;  // the reading before this one was neither confirmed nor what the keys stood at
  this->last_keys_read_ = value;
}

bool HatchDisplay::write_digits_(const uint8_t *segs, uint8_t misc) {
  uint8_t frame[1 + VK_RAM_USED] = {0};  // the RAM address (0), then the RAM from byte 0
  if (this->clock_lit_()) {
    for (int i = 0; i < 4; i++)
      frame[1 + VK_DIGIT_AT[i]] = segs[i];
    frame[1 + VK_COLON_AT] = (misc & MISC_COLON) ? 0xFF : 0x00;
  }
  frame[1 + VK_INDICATORS_AT] = this->indicators_ & 0x0F;
  if (this->write(frame, sizeof(frame)) != i2c::ERROR_OK) {
    this->chip_lost_();
    return false;
  }
  return true;
}

bool HatchDisplay::write_brightness_() {
  const bool lit = this->clock_lit_() || this->indicators_ != 0;
  const bool ok = lit ? this->command_(VK_DIM | vk_dim(this->use_step_, this->step_, this->brightness_)) &&
                            this->command_(VK_DISPLAY_ON)
                      : this->command_(VK_DISPLAY_OFF);
  if (!ok) {
    this->chip_lost_();
    return false;
  }
  return true;
}

void HatchDisplay::set_indicators(uint8_t bits) {
  bits &= 0x0F;
  if (bits == this->indicators_)
    return;
  // From none to some (or back) with the clock off, the chip goes on (or off) with them.
  const bool switches = (bits == 0) != (this->indicators_ == 0);
  this->indicators_ = bits;
  this->digits_dirty_ = true;
  if (switches)
    this->brightness_dirty_ = true;
}

void HatchDisplay::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Hatch clock display (VK16K33, 1st generation Rest+):\n"
                "  Address: 0x%02X\n"
                "  Answering: %s",
                this->address_, this->chip_ready_ ? "yes" : "not yet");
}
#endif

}  // namespace esphome::hatch_display
