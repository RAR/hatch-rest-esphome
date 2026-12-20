#pragma once
// The 1st generation Rest+'s battery, as the original firmware (3.1.375, board version 3) reads it, worked out from its
// image (docs/gen1-status.md, "Power"):
//
//   GPIO39 (ADC1 channel 3)  the battery through a divider: the calibrated voltage x 5/3, averaged over 64 readings.
//   GPIO36 (ADC1 channel 0)  three levels on one line: external power pulls it above 2650 mV, Volume - pulls it to the
//                            ground (raw 399 or below), and on battery alone it sits between (the original's sleep
//                            program counts on it being between raw 666 and 2933 there).
//   Percent                  (V - 3050 mV) / 10.5, to the nearest 5 between 6 and 94; 100 above 4099 mV, 0 at 3049.
//   Critical                 3000 mV or below, on battery: the original turns itself off (a deep sleep it wakes from
//                            when Volume - is pressed or the power comes back).
//
// Arithmetic only (no ESPHome), for the host test.
#include <cstddef>
#include <cstdint>

namespace esphome::hatch_gen1_power {

// GPIO36, raw (12-bit, 12 dB): Volume - is held at or below the original's 399; it is let go above ours, 500, which
// is still below the lowest the line rests at on battery (the original's 666).
static constexpr uint16_t BUTTON_PRESSED_RAW = 399;
static constexpr uint16_t BUTTON_RELEASED_RAW = 500;
// GPIO36, calibrated: above this, the Hatch is on external power.
static constexpr uint32_t EXTERNAL_MV = 2650;
// The original's sleep program: wake below the low mark (Volume -), or above the high one (the power is back) once it
// has seen the line between the two (on battery).
static constexpr uint16_t WAKE_LOW_RAW = 666;
static constexpr uint16_t WAKE_HIGH_RAW = 2933;

static constexpr uint32_t FULL_MV = 4099;
static constexpr uint32_t EMPTY_MV = 3049;
static constexpr uint32_t CRITICAL_MV = 3000;
// A reading below this is not a battery (none fitted, or the divider not read): never a reason to turn off.
static constexpr uint32_t PLAUSIBLE_MV = 2500;

/// The battery from the divider's calibrated voltage (the original: 25 v / 15, whole millivolts).
inline uint32_t battery_mv(uint32_t pin_mv) { return pin_mv * 5 / 3; }

/// The original's percent from the averaged battery voltage.
inline uint8_t battery_percent(uint32_t mv) {
  if (mv > FULL_MV)
    return 100;
  if (mv <= EMPTY_MV)
    return 0;
  uint32_t percent = (100 * mv - 305000) / 1050;
  if (percent >= 6 && percent <= 94)
    percent = (percent + 2) / 5 * 5;
  return static_cast<uint8_t>(percent);
}

/// The last 64 battery readings and their mean, as the original keeps them: the first reading fills it.
class BatteryAverage {
 public:
  static constexpr size_t SIZE = 64;
  void add(uint32_t mv) {
    if (this->count_ == 0) {
      for (auto &slot : this->slots_)
        slot = mv;
      this->sum_ = mv * SIZE;
    } else {
      this->sum_ += mv - this->slots_[this->next_];
      this->slots_[this->next_] = mv;
      this->next_ = (this->next_ + 1) % SIZE;
    }
    if (this->count_ < SIZE)
      this->count_++;
  }
  bool empty() const { return this->count_ == 0; }
  /// Whether every slot holds a reading of its own (not just the first one copied).
  bool full() const { return this->count_ >= SIZE; }
  uint32_t mean() const { return this->sum_ / SIZE; }

 protected:
  uint32_t slots_[SIZE]{};
  uint32_t sum_{0};
  size_t next_{0};
  size_t count_{0};
};

/// GPIO36 read every few milliseconds: Volume - and the external power. A reading low enough to be Volume - says
/// nothing of the power; the power is taken as gone only when the battery level has held for `gone_after_ms` (the
/// line passes through it for a moment when Volume - is pressed on external power), and as back at once.
class PowerSense {
 public:
  explicit PowerSense(uint32_t gone_after_ms = 1000) : gone_after_ms_(gone_after_ms) {}

  void update(uint16_t raw, uint32_t mv, uint32_t now_ms) {
    if (raw <= BUTTON_PRESSED_RAW) {
      this->button_ = true;
    } else if (raw > BUTTON_RELEASED_RAW) {
      this->button_ = false;
    }
    if (raw <= BUTTON_RELEASED_RAW) {
      this->battery_since_valid_ = false;  // Volume - (or on its way): no news of the power
      return;
    }
    if (mv > EXTERNAL_MV) {
      this->external_ = true;
      this->known_ = true;
      this->battery_since_valid_ = false;
      return;
    }
    if (!this->battery_since_valid_) {
      this->battery_since_valid_ = true;
      this->battery_since_ms_ = now_ms;
    }
    if (!this->known_ || now_ms - this->battery_since_ms_ >= this->gone_after_ms_) {
      this->external_ = false;
      this->known_ = true;
    }
  }

  bool button() const { return this->button_; }
  bool external() const { return this->external_; }
  /// Whether the power has been read yet (Volume - held from the start leaves it unknown).
  bool known() const { return this->known_; }

 protected:
  uint32_t gone_after_ms_;
  bool button_{false};
  bool external_{false};
  bool known_{false};
  bool battery_since_valid_{false};
  uint32_t battery_since_ms_{0};
};

/// After the timer has woken a Hatch that was off: it stays off when the line is at the battery level (no external
/// power, Volume - not pressed). The timer is there only in case the sleep program missed the power coming back.
inline bool stays_off(uint16_t raw, uint32_t mv) { return raw > BUTTON_RELEASED_RAW && mv <= EXTERNAL_MV; }

/// When to turn off for the battery: on battery, the average at or below the critical voltage (and a battery's at
/// all), held for `hold_ms`, with the average made of readings of its own, and not in the first `settle_ms` after a
/// start (an update is confirmed in the first minute; turning off before would undo it).
class CriticalWatch {
 public:
  CriticalWatch(uint32_t critical_mv = CRITICAL_MV, uint32_t hold_ms = 10000, uint32_t settle_ms = 70000)
      : critical_mv_(critical_mv), hold_ms_(hold_ms), settle_ms_(settle_ms) {}

  bool update(bool power_known, bool external, bool average_full, uint32_t mean_mv, uint32_t now_ms) {
    const bool low = power_known && !external && average_full && mean_mv <= this->critical_mv_ &&
                     mean_mv >= PLAUSIBLE_MV;
    if (!low) {
      this->low_since_valid_ = false;
      return false;
    }
    if (!this->low_since_valid_) {
      this->low_since_valid_ = true;
      this->low_since_ms_ = now_ms;
    }
    return now_ms >= this->settle_ms_ && now_ms - this->low_since_ms_ >= this->hold_ms_;
  }

 protected:
  uint32_t critical_mv_;
  uint32_t hold_ms_;
  uint32_t settle_ms_;
  bool low_since_valid_{false};
  uint32_t low_since_ms_{0};
};

}  // namespace esphome::hatch_gen1_power
