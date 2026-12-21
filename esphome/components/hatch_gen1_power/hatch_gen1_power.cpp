#include "hatch_gen1_power.h"

#ifdef USE_ESP32

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_idf_version.h>
#include <esp_sleep.h>

#include "ulp_adc.h"
#include "ulp_common.h"
#include "ulp_fsm_common.h"
#include "ulp_sleep.h"

namespace esphome::hatch_gen1_power {

static const char *const TAG = "hatch_gen1_power";

static constexpr adc_channel_t SENSE_CHANNEL = ADC_CHANNEL_0;    // GPIO36: external power and Volume -
static constexpr adc_channel_t BATTERY_CHANNEL = ADC_CHANNEL_3;  // GPIO39: the battery through its divider
static constexpr adc_atten_t ATTEN = ADC_ATTEN_DB_12;            // the original's 11 dB
static constexpr adc_bitwidth_t WIDTH = ADC_BITWIDTH_12;

static constexpr uint32_t SENSE_EVERY_MS = 20;      // Volume -: a press is seen within a reading or two
static constexpr uint32_t BATTERY_EVERY_MS = 500;   // 64 of them: the average is of the last 32 s
static constexpr uint32_t REPORT_EVERY_MS = 30000;  // the voltages to Home Assistant
static constexpr uint32_t TEARDOWN_MS = 1000;
static constexpr uint32_t ULP_PERIOD_US = 20000;  // the original's: the line read 50 times a second while asleep
// Where the sleep program keeps whether it has seen the line at the battery level (in the RTC slow memory reserved
// for the coprocessor, past the program).
static constexpr uint32_t ULP_ARMED_WORD = 100;

// The amplifier's enable and the top assembly's rail: off before the sleep, as the original does.
static constexpr gpio_num_t AMP_ENABLE = GPIO_NUM_22;
static constexpr gpio_num_t TOP_RAIL = GPIO_NUM_23;
// Pads isolated for the sleep so nothing leaks through them, as the original does: the module's 12, and 15 (the sounds
// chip's select: hatch_stock_sounds takes it back after a wake). The original isolates the bus's 0 and 2 as well; they
// are left alone, as a hold left on them after a wake would take the clock's bus.
static constexpr gpio_num_t ISOLATED[] = {GPIO_NUM_12, GPIO_NUM_15};

// What started this run. ESP-IDF 6 reports every source that fired as BIT(cause); the sleep arms only the coprocessor
// and the timer, so those two are what matter (the coprocessor first, as it is the reason to stay up).
static int wake_cause() {
#if ESP_IDF_VERSION_MAJOR >= 6
  const uint32_t causes = esp_sleep_get_wakeup_causes();
  if (causes & BIT(ESP_SLEEP_WAKEUP_ULP))
    return ESP_SLEEP_WAKEUP_ULP;
  if (causes & BIT(ESP_SLEEP_WAKEUP_TIMER))
    return ESP_SLEEP_WAKEUP_TIMER;
  return causes != 0 ? __builtin_ctz(causes) : static_cast<int>(ESP_SLEEP_WAKEUP_UNDEFINED);
#else
  return static_cast<int>(esp_sleep_get_wakeup_cause());
#endif
}

void HatchGen1Power::setup() {
  this->wake_cause_ = wake_cause();
  if (this->wake_cause_ == ESP_SLEEP_WAKEUP_ULP || this->wake_cause_ == ESP_SLEEP_WAKEUP_TIMER)
    this->wake_note_ = RTC_SLOW_MEM[ULP_ARMED_WORD] & 0xFFFF;  // whether the sleep saw the line at the battery level
  // After a timer wake the coprocessor is still being started every 20 ms, and would take the ADC from under us.
  ulp_timer_stop();
  for (gpio_num_t pad : ISOLATED)
    rtc_gpio_hold_dis(pad);

  adc_oneshot_unit_init_cfg_t unit{};
  unit.unit_id = ADC_UNIT_1;
  unit.ulp_mode = ADC_ULP_MODE_DISABLE;
  if (adc_oneshot_new_unit(&unit, &this->adc_) != ESP_OK) {
    ESP_LOGE(TAG, "ADC1 is taken: no battery or power readings");
    this->mark_failed();
    return;
  }
  adc_oneshot_chan_cfg_t channel{};
  channel.atten = ATTEN;
  channel.bitwidth = WIDTH;
  adc_oneshot_config_channel(this->adc_, SENSE_CHANNEL, &channel);
  adc_oneshot_config_channel(this->adc_, BATTERY_CHANNEL, &channel);
  // The original's calibration: the factory's two points (or its reference) from the eFuses.
  adc_cali_line_fitting_config_t cali{};
  cali.unit_id = ADC_UNIT_1;
  cali.atten = ATTEN;
  cali.bitwidth = WIDTH;
  cali.default_vref = 1100;
  this->calibrated_ = adc_cali_create_scheme_line_fitting(&cali, &this->cali_) == ESP_OK;
  if (!this->calibrated_)
    ESP_LOGW(TAG, "No ADC calibration: voltages are estimates");

  // Off, and woken by the timer: back to sleep at once (before the Wi-Fi starts) if still on battery. The timer only
  // checks that the sleep program did not miss the power coming back.
  if (this->wake_cause_ == ESP_SLEEP_WAKEUP_TIMER && this->still_off_()) {
    ESP_LOGI(TAG, "Woken by the timer, still on battery: back to sleep");
    App.run_safe_shutdown_hooks();  // the safe mode's count of starts (and an update's confirmation)
    this->enter_sleep_(WAKE_LOW_RAW, WAKE_HIGH_RAW, this->wake_interval_s_);
  }

  int raw, mv;
  if (this->read_(BATTERY_CHANNEL, raw, mv))
    this->average_.add(hatch_gen1_power::battery_mv(mv));
  if (this->read_(SENSE_CHANNEL, raw, mv)) {
    this->sense_.update(raw, mv, millis());
    this->last_sense_mv_ = mv;
  }
  this->publish_();
}

bool HatchGen1Power::still_off_() {
  uint32_t raw_sum = 0, mv_sum = 0;
  for (int i = 0; i < 4; i++) {
    int raw, mv;
    if (!this->read_(SENSE_CHANNEL, raw, mv))
      return false;
    raw_sum += raw;
    mv_sum += mv;
  }
  return stays_off(raw_sum / 4, mv_sum / 4);
}

bool HatchGen1Power::read_(adc_channel_t channel, int &raw, int &mv) {
  if (adc_oneshot_read(this->adc_, channel, &raw) != ESP_OK) {
    this->read_errors_++;
    return false;
  }
  if (!this->calibrated_ || adc_cali_raw_to_voltage(this->cali_, raw, &mv) != ESP_OK)
    mv = raw * 3300 / 4095;  // not calibrated: near enough to tell the three levels apart
  return true;
}

void HatchGen1Power::loop() {
  const uint32_t now = millis();
  int raw, mv;
  if (now - this->sense_ms_ >= SENSE_EVERY_MS) {
    this->sense_ms_ = now;
    if (this->read_(SENSE_CHANNEL, raw, mv)) {
      this->sense_.update(raw, mv, now);
      this->last_sense_mv_ = mv;
      // Only changes: a binary sensor's delayed_on starts its wait again with every value it is given.
      const int button = this->sense_.button();
      if (this->volume_down_ != nullptr && button != this->last_button_) {
        this->last_button_ = button;
        this->volume_down_->publish_state(button);
      }
      const int external = this->sense_.known() ? this->sense_.external() : -1;
      if (this->external_ != nullptr && external >= 0 && external != this->last_external_) {
        this->last_external_ = external;
        this->external_->publish_state(external);
      }
      const int charging = this->sense_.known() && this->battery_known() ? this->charging() : -1;
      if (this->charging_ != nullptr && charging >= 0 && charging != this->last_charging_) {
        this->last_charging_ = charging;
        this->charging_->publish_state(charging);
      }
    }
  }
  if (now - this->battery_ms_ >= BATTERY_EVERY_MS) {
    this->battery_ms_ = now;
    if (this->read_(BATTERY_CHANNEL, raw, mv))
      this->average_.add(hatch_gen1_power::battery_mv(mv));
    const int percent = this->battery_percent();
    if (this->battery_level_ != nullptr && percent != this->last_percent_) {
      this->last_percent_ = percent;
      this->battery_level_->publish_state(percent);
    }
    if (this->critical_.update(this->sense_.known(), this->sense_.external(), this->average_.full(),
                               this->average_.mean(), now) &&
        !this->off_requested_) {
      ESP_LOGW(TAG, "Battery critical: %u mV on average, on battery", (unsigned) this->average_.mean());
      this->off_requested_ = true;
      this->off_reason_ = "the battery is critical";
    }
  }
  if (now - this->report_ms_ >= REPORT_EVERY_MS) {
    this->report_ms_ = now;
    this->publish_();
  }
  // Turning off: not in the first 70 s after a start (time to see the start in the log, or to update it).
  if (this->off_requested_ && now >= 70000)
    this->sleep_(this->off_reason_);
}

void HatchGen1Power::publish_() {
  if (this->battery_voltage_ != nullptr && this->battery_known())
    this->battery_voltage_->publish_state(this->average_.mean() / 1000.0f);
  if (this->sense_voltage_ != nullptr)
    this->sense_voltage_->publish_state(this->last_sense_mv_ / 1000.0f);
}

bool HatchGen1Power::power_off() {
  if (!this->sense_.known() || this->sense_.external()) {
    ESP_LOGW(TAG, "Not turning off on external power (only Volume - or the timer would wake it)");
    return false;
  }
  ESP_LOGW(TAG, "Turning off when asked");
  this->off_requested_ = true;
  this->off_reason_ = "asked to";
  return true;
}

void HatchGen1Power::sleep_(const char *why) {
  ESP_LOGW(TAG, "Turning off (%s): battery %u mV; waking on Volume - or the power", why,
           (unsigned) this->average_.mean());
  App.run_safe_shutdown_hooks();
  App.teardown_components(TEARDOWN_MS);
  App.run_powerdown_hooks();
  this->enter_sleep_(WAKE_LOW_RAW, WAKE_HIGH_RAW, this->wake_interval_s_);
}

void HatchGen1Power::enter_sleep_(uint16_t low, uint16_t high, uint32_t wake_after_s) {
  gpio_set_level(AMP_ENABLE, 0);
  gpio_set_level(TOP_RAIL, 0);

  // ADC1 to the coprocessor, on the power line.
  if (this->calibrated_)
    adc_cali_delete_scheme_line_fitting(this->cali_);
  adc_oneshot_del_unit(this->adc_);
  ulp_adc_cfg_t adc{};
  adc.adc_n = ADC_UNIT_1;
  adc.channel = SENSE_CHANNEL;
  adc.atten = ATTEN;
  adc.width = WIDTH;
  adc.ulp_mode = ADC_ULP_MODE_FSM;
  const bool adc_ok = ulp_adc_init(&adc) == ESP_OK;

  const bool loaded = adc_ok && hatch_gen1_ulp_load(low, high, ULP_ARMED_WORD, SENSE_CHANNEL) == ESP_OK;
  if (loaded) {
    ulp_set_wakeup_period(0, ULP_PERIOD_US);
    esp_sleep_enable_ulp_wakeup();
  } else {
    // Not woken by the line: the timer, at most a minute away, so the Hatch is not left off.
    ESP_LOGE(TAG, "The sleep program did not load: waking on the timer only");
    wake_after_s = wake_after_s == 0 || wake_after_s > 60 ? 60 : wake_after_s;
  }
  if (wake_after_s > 0)
    esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(wake_after_s) * 1000000ULL);
  for (gpio_num_t pad : ISOLATED)
    rtc_gpio_isolate(pad);
  if (loaded)
    ulp_run(0);
  esp_deep_sleep_start();
}

void HatchGen1Power::dump_config() {
  ESP_LOGCONFIG(TAG,
                "1st generation power: battery on GPIO39 (x5/3), power and Volume - on GPIO36%s\n"
                "  Turns off at %u mV on battery; wakes on Volume - or the power (and checks every %u s)\n"
                "  Woken by: %s",
                this->calibrated_ ? "" : " (not calibrated)", (unsigned) this->critical_mv_,
                (unsigned) this->wake_interval_s_,
                this->wake_cause_ == ESP_SLEEP_WAKEUP_ULP     ? "the sleep program (Volume - or the power)"
                : this->wake_cause_ == ESP_SLEEP_WAKEUP_TIMER ? "the timer"
                                                              : "a start (not a sleep)");
  if (this->wake_note_ >= 0)
    ESP_LOGCONFIG(TAG, "  The sleep saw the line at the battery level: %s", this->wake_note_ ? "yes" : "no");
  if (this->read_errors_ != 0)
    ESP_LOGCONFIG(TAG, "  ADC read errors: %u", (unsigned) this->read_errors_);
}

}  // namespace esphome::hatch_gen1_power

#endif  // USE_ESP32
