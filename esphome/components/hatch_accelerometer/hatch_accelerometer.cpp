#include "hatch_accelerometer.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::hatch_accelerometer {
static const char *const TAG = "hatch_accelerometer";
void HatchAccelerometer::update() {
  if (stopped_ || !expander_) return;
  if (allow_initialization_) {
    if (!initialized_) {
      part_=nullptr;
      for (const auto &part : PARTS) {
        uint8_t id;
        if (expander_->read_device_registers(part.address, 0x01, &id, 1) && id == PART_ID) { part_=&part; break; }
      }
      if (part_ == nullptr) {
        invalidate_();
        ESP_LOGW(TAG, "No DA213 at 0x27 or MSA311 at 0x62 (ID unavailable or unsupported); no initialization writes");
        return;
      }
      // Reset where the stock sequence is known, then the contiguous RANGE/ODR_AXIS/MODE_BW write (see da213.h).
      if ((part_->soft_reset && !expander_->write_device_register(part_->address,0x00,0x24)) ||
          !expander_->write_device_registers(part_->address,0x0f,part_->config,3)) {
        invalidate_();
        return;
      }
      ESP_LOGI(TAG, "%s at 0x%02X configured", part_->name, part_->address);
      initialized_=true;
      return;  // First sample on next poll, not before the sensor can settle.
    }
    uint8_t raw[6];
    if (!expander_->read_device_registers(part_->address,0x02,raw,6)) { invalidate_(); return; }
    acceleration_=decode_da213(raw);
    valid_=true;
    // Axes are published as the part reports them; only "which way is up" differs between the parts.
    const int up=up_sign_();
    for (unsigned i=0;i<3;i++) if (axes_[i]) axes_[i]->publish_state(acceleration_.g(i));
    if (tilt_) tilt_->publish_state(acceleration_.tilt_degrees(up));
    if (upright_) upright_->publish_state(acceleration_.upright(up));
    if (not_upright_) not_upright_->publish_state(!acceleration_.upright(up));
    return;
  }
  // Main-loop shared owner, never a second I2C master on GPIO0/22.
  uint8_t id;
  if (expander_->read_device_registers(0x27, 0x01, &id, 1))
    ESP_LOGI(TAG, "Discovery 0x27 register 0x01: 0x%02X (DA213 candidate ID 0x13)", id);
  else
    ESP_LOGW(TAG, "Discovery 0x27 register 0x01: unavailable");
  const bool at26 = expander_->probe_device(0x26);
  const bool at62 = expander_->probe_device(0x62);
  ESP_LOGI(TAG, "Discovery ACK: 0x26=%s 0x62=%s", at26 ? "yes" : "no", at62 ? "yes" : "no");
  if (at62) {
    if (expander_->read_device_registers(0x62, 0x11, &id, 1))
      ESP_LOGI(TAG, "Discovery 0x62 register 0x11: 0x%02X (stock 0xDE selects MSA321)", id);
    else
      ESP_LOGW(TAG, "Discovery 0x62 register 0x11: unavailable");
  }
}
void HatchAccelerometer::loop() {
  if (!shake_enabled_ || shake_callbacks_.empty() || stopped_ || !allow_initialization_ || !initialized_ || part_ == nullptr) return;
  const uint32_t now = millis();
  // Signed: after a failed read the next one is put a second ahead. Only a NEAR future is waited for: the time of
  // the last read stands still while shaking is switched off, and once it is 24.9 days old the millisecond clock
  // makes it look like one still to come (shaking switched on then did nothing until the clock wrapped).
  const int32_t since = static_cast<int32_t>(now - shake_read_at_);
  if (since < static_cast<int32_t>(SHAKE_READ_MS) && since > -static_cast<int32_t>(SHAKE_BACKOFF_MS)) return;
  shake_read_at_ = now;
  uint8_t raw[6];
  // A failed read is update()'s to report (once a second). Here it means these readings are not compared, and the
  // part is left alone for a second: a part that has stopped answering costs the loop tens of milliseconds a try.
  if (!expander_->read_device_registers(part_->address, 0x02, raw, 6)) {
    shake_.skip();
    shake_read_at_ = now + SHAKE_BACKOFF_MS - SHAKE_READ_MS;
    return;
  }
  const Acceleration reading = decode_da213(raw);
  if (ShakeDetector::no_reading(reading)) { shake_.skip(); return; }
  // This bus now and then returns a wrong byte without saying so. One wrong reading would count as two hard ones
  // (it, and the good one after it), so a reading that would count is taken a second time, and counts only if the
  // second says the same.
  if (shake_.would_be_hard(reading, now)) {
    uint8_t again[6];
    if (!expander_->read_device_registers(part_->address, 0x02, again, 6) || !ShakeDetector::same_reading(reading, decode_da213(again))) {
      shake_.skip();
      return;
    }
  }
  const bool shaken = shake_.feed(reading, now);
  if (shake_.hard() >= 2) ESP_LOGD(TAG, "Motion: %d of the last %d readings hard (%.2f %.2f %.2f g)", shake_.hard(), ShakeDetector::WINDOW, reading.g(0), reading.g(1), reading.g(2));
  if (!shaken) return;
  ESP_LOGI(TAG, "Shaken");
  for (auto &callback : shake_callbacks_) callback();
}
void HatchAccelerometer::invalidate_() {
  valid_=false;
  for (auto *axis:axes_) if (axis) axis->publish_state(NAN);
  if (tilt_) tilt_->publish_state(NAN);
  if (upright_) upright_->invalidate_state();
  if (not_upright_) not_upright_->invalidate_state();
}
void HatchAccelerometer::dump_config() {
#ifdef USE_HATCH_ACCELEROMETER_I2C
  static constexpr const char *BUS = "the ESP32's I2C bus";
#else
  static constexpr const char *BUS = "shared expander bus";
#endif
  ESP_LOGCONFIG(TAG, "Hatch accelerometer (DA213 or MSA311) via %s; initialization=%s; part: %s", BUS,
                allow_initialization_ ? "enabled" : "disabled (read-only discovery)",
                initialized_ ? part_->name : "none configured");
}
}  // namespace esphome::hatch_accelerometer
