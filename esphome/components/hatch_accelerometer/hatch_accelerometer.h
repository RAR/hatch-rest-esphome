#pragma once
#include "esphome/core/component.h"
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef USE_HATCH_ACCELEROMETER_I2C
#include "esphome/components/i2c/i2c_bus.h"
#else
#include "esphome/components/hatch_expander/hatch_expander.h"
#endif
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "da213.h"
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
namespace esphome::hatch_accelerometer {
#ifdef USE_HATCH_ACCELEROMETER_I2C
// The 1st generation Rest+: the part sits on the ESP32's own I2C bus (GPIO0/GPIO2, with the clock's VK16K33), not
// behind the 2nd generation's expander. The same four calls, on that bus.
class I2CRegisters {
 public:
  void set_bus(i2c::I2CBus *bus) { bus_=bus; }
  bool read_device_registers(uint8_t address, uint8_t reg, uint8_t *data, size_t len) {
    return bus_ && bus_->write_readv(address, &reg, 1, data, len) == i2c::ERROR_OK;
  }
  bool write_device_register(uint8_t address, uint8_t reg, uint8_t value) {
    return write_device_registers(address, reg, &value, 1);
  }
  bool write_device_registers(uint8_t address, uint8_t reg, const uint8_t *data, size_t len) {
    uint8_t buffer[8];
    if (!bus_ || len + 1 > sizeof(buffer)) return false;
    buffer[0]=reg;
    for (size_t i=0;i<len;i++) buffer[i+1]=data[i];
    return bus_->write_readv(address, buffer, len + 1, nullptr, 0) == i2c::ERROR_OK;
  }
  bool probe_device(uint8_t address) { return bus_ && bus_->write_readv(address, nullptr, 0, nullptr, 0) == i2c::ERROR_OK; }
 private:
  i2c::I2CBus *bus_{nullptr};
};
using Registers = I2CRegisters;
#else
using Registers = hatch_expander::HatchExpander;
#endif
class HatchAccelerometer : public PollingComponent {
 public:
#ifdef USE_HATCH_ACCELEROMETER_I2C
  void set_i2c_bus(i2c::I2CBus *bus) { i2c_.set_bus(bus); expander_=&i2c_; }
#else
  void set_expander(hatch_expander::HatchExpander *v) { expander_=v; }
#endif
  /// Which way the part sees "up" where the board is mounted differently from the 2nd generation's (+1 or -1; 0
  /// keeps the part's own, see PARTS in da213.h).
  void set_up_sign(int sign) { up_sign_override_=sign; }
  void set_allow_initialization(bool v) { allow_initialization_=v; }
  void set_acceleration_x(sensor::Sensor *v) { axes_[0]=v; }
  void set_acceleration_y(sensor::Sensor *v) { axes_[1]=v; }
  void set_acceleration_z(sensor::Sensor *v) { axes_[2]=v; }
  void set_tilt_angle(sensor::Sensor *v) { tilt_=v; }
  void set_upright(binary_sensor::BinarySensor *v) { upright_=v; }
  void set_not_upright(binary_sensor::BinarySensor *v) { not_upright_=v; }
  bool valid() const { return valid_; }
  // Which part answered and was set up ("DA213 at 0x27" on most boards, "MSA311 at 0x62" on hardware 8.0.1), "none"
  // until one has. It was only in the start-up log.
  std::string part_text() const {
    if (part_ == nullptr) return "none";
    char text[32];
    snprintf(text, sizeof(text), "%s at 0x%02X", part_->name, part_->address);
    return text;
  }
  bool is_upright() const { return acceleration_.upright(up_sign_()); }
  void update() override;
  void loop() override;
  void dump_config() override;
  // A shake (see ShakeDetector in da213.h). Looked for only while it is switched on and something wants to know:
  // it reads the part several times a second, which nothing else here needs.
  void add_on_shake_callback(std::function<void()> &&callback) { shake_callbacks_.push_back(std::move(callback)); }
  void set_shake_enabled(bool enabled) { shake_enabled_=enabled; shake_=ShakeDetector{}; }
  bool shake_enabled() const { return shake_enabled_; }
  void on_shutdown() override { stopped_=true; invalidate_(); }
 protected:
  void invalidate_();
  int up_sign_() const { return up_sign_override_ != 0 ? up_sign_override_ : part_ ? part_->up_sign : -1; }
#ifdef USE_HATCH_ACCELEROMETER_I2C
  I2CRegisters i2c_;
#endif
  Registers *expander_{nullptr};
  int up_sign_override_{0};
  sensor::Sensor *axes_[3]{}, *tilt_{nullptr};
  binary_sensor::BinarySensor *upright_{nullptr}, *not_upright_{nullptr};
  Acceleration acceleration_{};
  const Part *part_{nullptr};
  bool stopped_{false}, allow_initialization_{false}, initialized_{false}, valid_{false};
  // A little slower than the part's own 7.8 readings a second, so the same reading is never taken twice.
  static constexpr uint32_t SHAKE_READ_MS = 140, SHAKE_BACKOFF_MS = 1000;
  std::vector<std::function<void()>> shake_callbacks_;
  ShakeDetector shake_{};
  uint32_t shake_read_at_{0};
  bool shake_enabled_{false};
};
}
