#pragma once

#ifdef USE_ESP32

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"

#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_oneshot.h>

#include "power_math.h"

namespace esphome::hatch_gen1_power {

/// The 1st generation Rest+'s battery and power line (power_math.h), on ADC1, which this owns: the battery's voltage
/// and percent, external power, Volume - (on the same line as the power: a plain digital input cannot tell it from
/// the level the line rests at on battery), and the original's turning off at a critical battery: a deep sleep that
/// the ULP coprocessor wakes from when Volume - is pressed or the power comes back, and a timer as a safety net.
class HatchGen1Power : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  // Before the switches that hold the rails up (a timer wake leaves the coprocessor running: it is stopped first).
  float get_setup_priority() const override { return setup_priority::HARDWARE + 1.0f; }

  void set_battery_level_sensor(sensor::Sensor *sensor) { this->battery_level_ = sensor; }
  void set_battery_voltage_sensor(sensor::Sensor *sensor) { this->battery_voltage_ = sensor; }
  void set_power_sense_voltage_sensor(sensor::Sensor *sensor) { this->sense_voltage_ = sensor; }
  void set_external_power_binary_sensor(binary_sensor::BinarySensor *sensor) { this->external_ = sensor; }
  void set_charging_binary_sensor(binary_sensor::BinarySensor *sensor) { this->charging_ = sensor; }
  void set_volume_down_binary_sensor(binary_sensor::BinarySensor *sensor) { this->volume_down_ = sensor; }
  void set_critical_mv(uint32_t mv) { this->critical_ = CriticalWatch(mv); this->critical_mv_ = mv; }
  void set_wake_interval_s(uint32_t seconds) { this->wake_interval_s_ = seconds; }

  /// Turns the Hatch off as the original does on battery: woken by Volume - or the power coming back (the timer
  /// checks every wake interval that the power was not missed, and lets it sleep on if not). Refused on external
  /// power, as the original's. Done from the loop, and not in the first 70 s after a start.
  bool power_off();

  bool on_external_power() const { return this->sense_.known() && this->sense_.external(); }
  bool battery_known() const { return !this->average_.empty(); }
  uint8_t battery_percent() const { return hatch_gen1_power::battery_percent(this->average_.mean()); }
  uint32_t battery_mv() const { return this->average_.mean(); }
  bool charging() const { return this->on_external_power() && this->battery_known() && this->battery_percent() < 100; }

 protected:
  bool read_(adc_channel_t channel, int &raw, int &mv);
  /// Whether the line is still at the battery level (after a timer wake).
  bool still_off_();
  void sleep_(const char *why);
  /// The sleep itself: ADC1 to the coprocessor's program (power_math.h's levels), the timer, the deep sleep.
  [[noreturn]] void enter_sleep_(uint16_t low, uint16_t high, uint32_t wake_after_s);
  void publish_();

  sensor::Sensor *battery_level_{nullptr};
  sensor::Sensor *battery_voltage_{nullptr};
  sensor::Sensor *sense_voltage_{nullptr};
  binary_sensor::BinarySensor *external_{nullptr};
  binary_sensor::BinarySensor *charging_{nullptr};
  binary_sensor::BinarySensor *volume_down_{nullptr};

  adc_oneshot_unit_handle_t adc_{nullptr};
  adc_cali_handle_t cali_{nullptr};
  bool calibrated_{false};
  uint32_t read_errors_{0};

  PowerSense sense_;
  BatteryAverage average_;
  CriticalWatch critical_;
  uint32_t critical_mv_{CRITICAL_MV};
  uint32_t wake_interval_s_{3600};
  int last_sense_mv_{0};

  uint32_t sense_ms_{0};
  uint32_t battery_ms_{0};
  uint32_t report_ms_{0};
  int last_percent_{-1};
  int last_button_{-1}, last_external_{-1}, last_charging_{-1};

  bool off_requested_{false};
  const char *off_reason_{nullptr};
  int wake_cause_{0};
  int wake_note_{-1};
};

}  // namespace esphome::hatch_gen1_power

#endif  // USE_ESP32
