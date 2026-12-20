// The Hatch's own web page on the device: the Device its requests are answered from (web_api.h), read from and done
// to the real light, speaker, clock, card and what is kept. All of it runs in the main loop.
#include "hatch_web.h"
#ifdef USE_ESP32

#include "esphome/components/network/util.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/core/time.h"
#include "esphome/core/version.h"
#include "zone_clock.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <cmath>
#include <cstring>
#include <ctime>
#include <sys/time.h>

namespace esphome::hatch_web {
static const char *const TAG = "hatch_web";
// ---------- the Device (main loop) ----------
std::string HatchWeb::name() { return App.get_friendly_name().str(); }
// Put together once: it is in every look at the state.
std::string HatchWeb::firmware() {
  static const std::string text = [] {
#ifdef ESPHOME_PROJECT_VERSION
    // A build that names itself (the release image, the house build) shows that name: it is what an update is compared to.
    return std::string(ESPHOME_PROJECT_VERSION) + " (ESPHome " + ESPHOME_VERSION + ")";
#else
    char built[Application::BUILD_TIME_STR_SIZE];
    App.get_build_time_string(built);
    return std::string(ESPHOME_VERSION) + " (" + built + ")";
#endif
  }();
  return text;
}
uint32_t HatchWeb::uptime_s() { return static_cast<uint32_t>(esp_timer_get_time() / 1000000LL); }

static uint8_t level(float v) { return static_cast<uint8_t>(v <= 0.0f ? 0 : v >= 1.0f ? 255 : static_cast<int>(v * 255.0f + 0.5f)); }

LightNow HatchWeb::light() {
  LightNow now;
  const auto &v = this->light_->remote_values;
  now.on = v.is_on();
  now.rgbw[0] = level(v.get_red() * v.get_color_brightness());
  now.rgbw[1] = level(v.get_green() * v.get_color_brightness());
  now.rgbw[2] = level(v.get_blue() * v.get_color_brightness());
  now.rgbw[3] = level(v.get_white());
  now.brightness = v.get_brightness();
  now.effect = now.on ? this->light_effect_() : 0;
  now.rainbow = now.effect == hatch_plus::EFFECT_RAINBOW;
  return now;
}
SoundNow HatchWeb::sound() {
  SoundNow now;
  const auto state = this->player_->state;
  now.state = state == media_player::MEDIA_PLAYER_STATE_PLAYING || state == media_player::MEDIA_PLAYER_STATE_ANNOUNCING ? Playing::PLAYING
              : state == media_player::MEDIA_PLAYER_STATE_PAUSED ? Playing::PAUSED : Playing::IDLE;
  // The setting, not a fade's passing level: a sound fading in from the floor would otherwise read 2 % at first.
  now.volume = this->controller_ != nullptr ? this->controller_->volume_setting() : this->player_->volume;
  now.muted = this->player_->is_muted();
  now.loop = this->loop_switch_->state;
  if (now.state != Playing::IDLE) {
#ifdef USE_HATCH_WEB_CARD
    now.uri = this->source_->current_uri();
    const int32_t position = this->source_->position_ms();
    if (position >= 0) now.position = position / 1000.0f;
    now.duration = this->source_->duration_ms() / 1000.0f;
#else
    // The Hatch's own sounds play round and round: an address, and no place in a track.
    now.uri = this->controller_->playing_sound_uri();
#endif
  }
  return now;
}
ClockNow HatchWeb::clock() {
  ClockNow now;
  now.show = this->clock_switch_->state;
  now.follow = this->clock_follow_->state;
  now.held = this->controller_->clock_held();
  now.brightness = this->clock_light_->remote_values.get_brightness();
#ifdef USE_TEXT
  if (this->display_text_ != nullptr) {
    now.has_text = true;
    now.text = this->display_text_->state;
  }
#endif
  return now;
}
TimeNow HatchWeb::time() {
  TimeNow now;
  const auto t = ESPTime::from_epoch_local(::time(nullptr));
  // Known only once it has been set since this start (see HatchPlus::clock_set()): before that it can be a time from
  // before a restart, and the page offers to set it from the phone.
  now.valid = t.is_valid() && this->controller_->clock_set();
  now.hour = t.hour;
  now.minute = t.minute;
  now.day_of_week = t.day_of_week;
  return now;
}
bool HatchWeb::set_time(uint32_t epoch) {
  const timeval value{static_cast<time_t>(epoch), 0};
  if (::settimeofday(&value, nullptr) != 0) return false;
  this->controller_->mark_clock_set();
  this->controller_->request_clock_refresh();
  return true;
}
bool HatchWeb::first_login_required() {
  std::lock_guard lock(this->password_mutex_);
  return this->first_login_password_ != nullptr && this->saved_password_.value[0] == 0;
}
bool HatchWeb::set_browser_password(const std::string &password) {
  if (!this->browser_password_enabled() || !internal::valid_browser_password(password)) return false;
  BrowserPassword saved{};
  std::memcpy(saved.value, password.data(), password.size());
  if (!this->password_preference_.save(&saved) || !global_preferences->sync()) return false;
  std::lock_guard lock(this->password_mutex_);
  this->saved_password_ = saved;
  return true;
}
#ifdef USE_HATCH_WEB_UPDATE
UpdateNow HatchWeb::update_now() {
  UpdateNow now;
  if (this->updater_ == nullptr) return now;
  now.supported = true;
  const auto &info = this->updater_->update_info;
  now.current = info.current_version;
#ifdef ESPHOME_PROJECT_VERSION
  if (now.current.empty()) now.current = ESPHOME_PROJECT_VERSION;  // nothing has been looked up yet
#endif
  now.latest = info.latest_version;
  switch (this->updater_->state) {
    case update::UPDATE_STATE_NO_UPDATE: now.state = 1; break;
    case update::UPDATE_STATE_AVAILABLE: now.state = 2; break;
    case update::UPDATE_STATE_INSTALLING: now.state = 3; break;
    default: now.state = 0;
  }
  // The last look at the address failed (no such file, no internet): say so instead of showing the look before it.
  if (now.state != 3 && this->update_component_ != nullptr && this->update_component_->status_has_error()) now.state = 4;
  if (now.state == 3 && info.has_progress) now.progress = static_cast<int>(info.progress);
  if (this->auto_update_ != nullptr) now.automatic = this->auto_update_->state ? 1 : 0;
  if (this->early_update_ != nullptr) now.early = this->early_update_->state ? 1 : 0;
#ifdef USE_TEXT
  if (this->update_address_ != nullptr) { now.has_address = true; now.address = this->update_address_->state; }
#endif
  now.trial = this->update_on_trial_;
  now.unchecked = this->update_unchecked_;
  now.older = this->update_older_ && now.state == 2;
  now.refused = this->update_refused_;
  return now;
}
bool HatchWeb::update_install(bool allow_older) {
  if (this->update_on_trial_) return false;
  if (this->updater_ == nullptr || this->updater_->state != update::UPDATE_STATE_AVAILABLE) return false;
  // (The entity's "force" is "although it is older": the entity itself refuses an older version without it.)
  this->updater_->perform(allow_older);
  return true;
}
#endif
bool HatchWeb::has_browser_password() {
  std::lock_guard lock(this->password_mutex_);
  return this->saved_password_.value[0] != 0;
}
bool HatchWeb::has_wifi() {
#ifdef USE_HATCH_WEB_TRAVEL
  if (this->travel_.on()) return !this->home_ssid_.empty();
#endif
  return wifi::global_wifi_component != nullptr && wifi::global_wifi_component->has_sta();
}
bool HatchWeb::forget_browser_password() {
  if (!this->browser_password_enabled()) return false;
  BrowserPassword none{};   // an empty value is not a valid password, so nothing is loaded from it at the next start
  if (!this->password_preference_.save(&none) || !global_preferences->sync()) return false;
  std::lock_guard lock(this->password_mutex_);
  this->saved_password_ = none;
  return true;
}
#ifdef USE_HATCH_WEB_OTA_PASSWORD
void HatchWeb::make_ota_password_() {
  if (this->ota_ == nullptr) return;
  auto pref = global_preferences->make_preference<OtaPassword>(OTA_PASSWORD_KEY);
  OtaPassword saved{};
  const auto ok_char = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  bool good = pref.load(&saved) && saved.version == 1 && saved.value[16] == 0;
  for (int i = 0; good && i < 16; i++) good = ok_char(saved.value[i]);
  if (!good) {
    static constexpr char SET[] = "abcdefghjkmnpqrstuvwxyzABCDEFGHJKMNPQRSTUVWXYZ23456789";
    saved = OtaPassword{};
    for (int i = 0; i < 16; i++) saved.value[i] = SET[esp_random() % (sizeof(SET) - 1)];
    if (!(pref.save(&saved) && global_preferences->sync())) {
      ESP_LOGW(TAG, "The update password could not be kept: the one in the firmware stays");
      return;
    }
  }
  std::memcpy(this->ota_password_, saved.value, sizeof(this->ota_password_));
  this->ota_->set_auth_password(this->ota_password_);
  ESP_LOGI(TAG, "Updates without Home Assistant's key need this unit's own password (on its page, after sign-in)");
}
#endif
std::string HatchWeb::partitions() {
  std::string out;
  const esp_partition_t *running = esp_ota_get_running_partition();
  esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
  for (; it != nullptr; it = esp_partition_next(it)) {
    const esp_partition_t *p = esp_partition_get(it);
    char line[64];
    snprintf(line, sizeof(line), "%s%s %02x/%02x @%06x +%06x; ", p == running ? "*" : "", p->label, static_cast<unsigned>(p->type),
             static_cast<unsigned>(p->subtype), static_cast<unsigned>(p->address), static_cast<unsigned>(p->size));
    out += line;
  }
  if (it != nullptr) esp_partition_iterator_release(it);
  return out;
}
NetNow HatchWeb::net() {
  NetNow now;
  if (wifi::global_wifi_component == nullptr) return now;
  char ssid[wifi::SSID_BUFFER_SIZE];
  now.ssid = wifi::global_wifi_component->wifi_ssid_to(ssid);
  now.rssi = wifi::global_wifi_component->wifi_rssi();
  for (auto &address : wifi::global_wifi_component->get_ip_addresses()) {
    if (!address.is_set() || !address.is_ip4()) continue;
    char text[network::IP_ADDRESS_BUFFER_SIZE];
    address.str_to(text);
    now.ip = text;
    break;
  }
  return now;
}
PowerNow HatchWeb::power() {
  PowerNow now;
  if (this->battery_ != nullptr && this->battery_->has_state() && std::isfinite(this->battery_->state)) now.battery = this->battery_->state;
  now.external = this->external_power_ != nullptr && this->external_power_->state;
  now.wireless = this->wireless_power_ != nullptr && this->wireless_power_->state;
  now.charging = (now.external || now.wireless) && this->charging_ != nullptr && this->charging_->state;
  return now;
}

bool HatchWeb::set_sched_skip(int index, int times) { return this->controller_->set_schedule_skip(index, times); }
int HatchWeb::loudest() {
  if (this->volume_limit_ == nullptr || !this->volume_limit_->has_state() || !std::isfinite(this->volume_limit_->state)) return 100;
  return static_cast<int>(std::lround(this->volume_limit_->state));
}
bool HatchWeb::set_loudest(int percent) {
  if (this->volume_limit_ == nullptr || percent < 10 || percent > 100) return false;
  this->volume_limit_->make_call().set_value(static_cast<float>(percent)).perform();
  return true;
}
int HatchWeb::sound_depth() {
  if (this->pulse_strength_ == nullptr) return -1;
  if (!this->pulse_strength_->has_state() || !std::isfinite(this->pulse_strength_->state)) return 80;
  return static_cast<int>(std::lround(this->pulse_strength_->state));
}
bool HatchWeb::set_sound_depth(int percent) {
  if (this->pulse_strength_ == nullptr || percent < 0 || percent > 100) return false;
  this->pulse_strength_->make_call().set_value(static_cast<float>(percent)).perform();
  return true;
}
HealthNow HatchWeb::health() {
  HealthNow h;
#ifdef USE_HATCH_WEB_CARD
  h.card_problem = this->source_->card_problem();
  h.sound_stuck = this->source_->task_stuck();
  h.reconnecting = this->source_->reconnecting();
#endif
  h.amp_problem = this->amplifier_problem_ != nullptr && this->amplifier_problem_->state;
  if (this->restart_reason_ != nullptr && this->restart_reason_->has_state()) h.restart_reason = this->restart_reason_->state;
  if (this->start_count_ != nullptr && this->start_count_->has_state() && std::isfinite(this->start_count_->state))
    h.starts = static_cast<int>(std::lround(this->start_count_->state));
  return h;
}
std::vector<hatch_plus::RecentEvent> HatchWeb::recent() { return this->controller_->recent(); }
void HatchWeb::set_source(const char *who) { this->controller_->next_change_by(who); }
bool HatchWeb::save_() { return this->preference_.save(&this->saved_) && global_preferences->sync(); }
bool HatchWeb::set_label(const std::string &label) {
  if (label.size() >= sizeof(this->saved_.label)) return false;
  std::memset(this->saved_.label, 0, sizeof(this->saved_.label));
  std::memcpy(this->saved_.label, label.data(), label.size());
  return this->save_();
}
// ---------- the timezone (zone_book.h, zone_clock.h) ----------
// At every start, the page off or not: the schedules run by the clock.
void HatchWeb::zone_begin_() {
  Saved stored{};
  auto choice = global_preferences->make_preference<Saved>(SAVED_KEY);
  const bool has_choice = choice.load(&stored) && stored.version == 1 && std::memchr(stored.label, 0, sizeof(stored.label)) != nullptr &&
                          stored.zone.set && valid_zone(stored.zone);
  this->zone_preference_ = global_preferences->make_preference<zones::ZoneKept>(zones::ZONE_KEPT_KEY);
  zones::ZoneKept kept{};
  if (!this->zone_preference_.load(&kept)) kept = zones::ZoneKept{};
  this->zone_.begin(has_choice ? stored.zone : Zone{}, kept);
  this->controller_->set_before_clock([this]() { this->zone_.watch(); });
  ESP_LOGI(TAG, "Timezone: %s", zones::told(this->zone_.book()).c_str());
}
void HatchWeb::zone_watch() { this->zone_.watch(); }
bool HatchWeb::keep_zone(const zones::ZoneKept &kept) { return this->zone_preference_.save(&kept) && global_preferences->sync(); }
bool HatchWeb::keep_choice(const Zone &chosen) {
  this->saved_.zone = chosen;
  return this->save_();
}
bool HatchWeb::set_zone(const Zone &zone, bool by_browser) {
  if (!valid_zone(zone)) return false;
  return by_browser ? this->zone_.browser(zone) : this->zone_.choose(zone);
}
bool HatchWeb::zone_automatic() { return this->zone_.automatic(); }
ZoneNow HatchWeb::zone_now() { return zones::now_of(this->zone_.book()); }
void HatchWeb::zone_publish_() {
  if (this->zone_sensor_ == nullptr || !this->zone_.begun()) return;
  std::string text = zones::told(this->zone_.book());
  if (text == this->zone_told_) return;
  ESP_LOGI(TAG, "Timezone: %s", text.c_str());
  this->zone_sensor_->publish_state(text);
  this->zone_told_ = std::move(text);
}

void HatchWeb::set_light(const LightWant &want) {
  const bool turning_off = want.has_on && !want.on;
  const bool starting = want.has_effect && want.effect != hatch_plus::EFFECT_NONE && !turning_off;
  // The rainbow (or another effect) ends with another colour, with "no effect" and with the light going off.
  if (this->light_effect_() != hatch_plus::EFFECT_NONE && (want.has_color || turning_off || (want.has_effect && want.effect == hatch_plus::EFFECT_NONE)))
    this->set_light_effect_(hatch_plus::EFFECT_NONE);
  auto call = this->light_->make_call();
  call.set_transition_length(300);
  if (want.has_color) {
    const int top = std::max(want.rgbw[0], std::max(want.rgbw[1], want.rgbw[2]));
    // As the light holds a colour: the three colours scaled so the strongest is 1, their strength beside them.
    call.set_color_mode_if_supported(light::ColorMode::RGB_WHITE).set_effect(static_cast<uint32_t>(0));
    call.set_rgb(top ? static_cast<float>(want.rgbw[0]) / top : 1.0f, top ? static_cast<float>(want.rgbw[1]) / top : 1.0f, top ? static_cast<float>(want.rgbw[2]) / top : 1.0f);
    call.set_color_brightness(top / 255.0f).set_white(want.rgbw[3] / 255.0f);
    if (!want.has_on) call.set_state(true);
  }
  if (want.has_brightness) call.set_brightness(want.brightness);
  if (want.has_on) call.set_state(want.on);
  if (starting) call.set_state(true);
  call.perform();
  // After the light has its colour: a rainbow (or another effect) begins from it.
  if (starting && this->light_effect_() != want.effect) this->set_light_effect_(want.effect);
}
// Through the controller when its build has the light's effect select; else the rainbow switch alone.
uint8_t HatchWeb::light_effect_() {
  if (this->controller_->can_light_effect(hatch_plus::EFFECT_CANDLE)) return this->controller_->light_effect();
  return this->rainbow_->state ? hatch_plus::EFFECT_RAINBOW : hatch_plus::EFFECT_NONE;
}
void HatchWeb::set_light_effect_(uint8_t effect) {
  if (this->controller_->can_light_effect(hatch_plus::EFFECT_CANDLE)) {
    this->controller_->set_light_effect(effect);
    return;
  }
  if (effect == hatch_plus::EFFECT_RAINBOW) this->rainbow_->turn_on();
  else if (this->rainbow_->state) this->rainbow_->turn_off();
}
bool HatchWeb::light_effects() { return this->controller_->can_light_effect(hatch_plus::EFFECT_CANDLE); }

void HatchWeb::pause(bool paused) {
  this->player_->make_call().set_command(paused ? media_player::MEDIA_PLAYER_COMMAND_PAUSE : media_player::MEDIA_PLAYER_COMMAND_PLAY).perform();
}
void HatchWeb::set_muted(bool muted) {
  this->player_->make_call().set_command(muted ? media_player::MEDIA_PLAYER_COMMAND_MUTE : media_player::MEDIA_PLAYER_COMMAND_UNMUTE).perform();
}
void HatchWeb::set_loop(bool loop) {
  // The switch tells the player, and Home Assistant sees it change.
  if (loop) this->loop_switch_->turn_on(); else this->loop_switch_->turn_off();
}
bool HatchWeb::seek(float position_s, float duration_s) {
#ifdef USE_HATCH_WEB_CARD
  return this->source_->seek(static_cast<uint32_t>(position_s * 1000.0f), static_cast<uint32_t>(duration_s * 1000.0f));
#else
  (void) position_s;
  (void) duration_s;
  return false;
#endif
}
void HatchWeb::set_locked(bool locked) {
  if (locked) this->lock_switch_->turn_on(); else this->lock_switch_->turn_off();
}
void HatchWeb::set_clock(const ClockWant &want) {
  if (want.has_show) { if (want.show) this->clock_switch_->turn_on(); else this->clock_switch_->turn_off(); }
  if (want.has_brightness) {
    // A level set by hand: the clock stops following the light.
    if (this->clock_follow_->state) this->clock_follow_->turn_off();
    this->clock_light_->make_call().set_state(true).set_brightness(want.brightness).perform();
  }
  if (want.has_follow) { if (want.follow) this->clock_follow_->turn_on(); else this->clock_follow_->turn_off(); }
#ifdef USE_TEXT
  // The same text Home Assistant has as "Display Text": kept by that entity, shown while the clock is off.
  if (want.has_text && this->display_text_ != nullptr) this->display_text_->make_call().set_value(want.text).perform();
#endif
}
void HatchWeb::show_address() {
  const std::string ip = this->net().ip;
  if (!ip.empty()) this->display_->show_scrolling_text_once(ip);
}
#ifndef USE_HATCH_WEB_CARD
static const char *const NO_CARD = "This Hatch has no card";
std::string HatchWeb::stock_favorites(std::string &out) { (void) out; return NO_CARD; }
LibraryList HatchWeb::library(const std::string &directory, int offset, int limit) {
  (void) directory;
  (void) offset;
  (void) limit;
  LibraryList out;
  out.error = NO_CARD;
  return out;
}
#else
std::string HatchWeb::stock_favorites(std::string &out) { return this->source_->stock_routines(out); }
LibraryList HatchWeb::library(const std::string &directory, int offset, int limit) {
  LibraryList out;
  const auto page = this->source_->library_page(directory, offset, limit);
  out.error = page.error;
  out.next = page.next_offset;
  out.more = page.has_more;
  out.entries.reserve(page.entries.size());
  for (const auto &e : page.entries) out.entries.push_back(LibraryEntry{e.name, e.uri, e.is_directory, e.size_bytes});
  return out;
}
#endif
}  // namespace esphome::hatch_web
#endif  // USE_ESP32
