#pragma once
#include <vector>
#include <utility>
// The Hatch's own web page, on the device: serves the page (page_gz.h) and answers its requests (web_api.h) from the
// real light, speaker, clock and stored favourites.
//
// ESPHome's web server calls a handler on its own task, with a small stack. Nothing of the Hatch is touched there:
// a request is handed to the main loop, which answers it the next time round (as it answers Home Assistant's
// actions), and the server's task only waits for that answer and sends it.
//
// hatch_web.cpp is the start and the main loop; hatch_web_http.cpp the web server's task; hatch_web_device.cpp the
// Device; hatch_web_setup.cpp the Hatch's own Wi-Fi and the first set-up; hatch_web_travel.cpp travel mode;
// hatch_web_kept.h what is kept through restarts.
#include "esphome/core/defines.h"
#ifdef USE_ESP32

#include "boot_guard.h"
#include "hatch_web_kept.h"
#include "zone_clock.h"
#include "web_api.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/hatch_display/hatch_display.h"
#include "esphome/components/hatch_plus/hatch_plus.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/media_player/media_player.h"
// The card's sound source (sd_cache), where the Hatch has a card (source_id given: USE_HATCH_WEB_CARD).
#ifdef USE_HATCH_WEB_CARD
#include "esphome/components/sd_cache/sd_cache_media_source.h"
#endif
#include "esphome/components/sensor/sensor.h"
#ifdef USE_HATCH_WEB_OTA_PASSWORD
#include "esphome/components/esphome/ota/ota_esphome.h"
#endif
#include "esphome/components/number/number.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/switch/switch.h"
#ifdef USE_TEXT
#include "esphome/components/text/text.h"
#endif
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#ifdef USE_HATCH_WEB_UPDATE
#include "esphome/components/update/update_entity.h"
#endif

#ifdef USE_HATCH_WEB_TRAVEL
#include "travel.h"
#include "esphome/components/hatch_plus_power/hatch_plus_power.h"
#endif

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <atomic>
#include <mutex>

namespace esphome::wifi {
class WiFiComponent;
}  // namespace esphome::wifi

namespace esphome::hatch_web {

class HatchWeb final : public Component, public AsyncWebHandler, public Device, private zones::KeeperPort {
 public:
  explicit HatchWeb(web_server_base::WebServerBase *base) : base_(base) {}
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  void set_controller(hatch_plus::HatchPlus *v) { controller_ = v; }
  void set_light(light::LightState *v) { light_ = v; }
  void set_media_player(media_player::MediaPlayer *v) { player_ = v; }
#ifdef USE_HATCH_WEB_CARD
  void set_source(sd_cache::SdCacheMediaSource *v) { source_ = v; }
#endif
  // A sound the Hatch has of its own, for the page (in the order given): see OwnSound.
  void add_own_sound(const char *name, const char *uri, uint8_t kind) { own_.push_back(OwnSound{name, uri, kind}); }
  void set_clock_light(light::LightState *v) { clock_light_ = v; }
  void set_display(hatch_display::HatchDisplay *v) { display_ = v; }
  void set_loop_switch(switch_::Switch *v) { loop_switch_ = v; }
  void set_clock_switch(switch_::Switch *v) { clock_switch_ = v; }
  void set_clock_follow_switch(switch_::Switch *v) { clock_follow_ = v; }
  void set_lock_switch(switch_::Switch *v) { lock_switch_ = v; }
  void set_rainbow_switch(switch_::Switch *v) { rainbow_ = v; }
  void set_battery(sensor::Sensor *v) { battery_ = v; }
  void set_external_power(binary_sensor::BinarySensor *v) { external_power_ = v; }
  void set_charging(binary_sensor::BinarySensor *v) { charging_ = v; }
  void set_wireless_power(binary_sensor::BinarySensor *v) { wireless_power_ = v; }
  void set_volume_limit(number::Number *v) { volume_limit_ = v; }
  void set_pulse_strength(number::Number *v) { pulse_strength_ = v; }
  void set_amplifier_problem(binary_sensor::BinarySensor *v) { amplifier_problem_ = v; }
  void set_restart_reason(text_sensor::TextSensor *v) { restart_reason_ = v; }
  void set_start_count(sensor::Sensor *v) { start_count_ = v; }
  // Where the timezone in use and who said it are told to Home Assistant ("Central (Chicago), chosen on the page").
  void set_time_zone(text_sensor::TextSensor *v) { zone_sensor_ = v; }
  // The clock's timezone is looked at: written by anyone but this component since it was last put there, that was
  // Home Assistant's report (ESPHome writes it into the clock with every time Home Assistant gives). It is kept,
  // and the clock gets the timezone in use again (zone_book.h). Cheap, and called before every reading of the local
  // clock that matters (the controller's, see HatchPlus::set_before_clock()) and in every pass of the main loop.
  // Main loop only.
  void zone_watch();
  void set_show_address_at_start(bool v) { address_at_start_ = v; }
  void set_generate_ap_password(bool v) { generate_ap_password_ = v; }
#ifdef USE_HATCH_WEB_OTA_PASSWORD
  void set_ota(esphome::ESPHomeOTAComponent *ota) { ota_ = ota; }
#endif
  void set_password(const char *password) { password_ = password; }
  void set_first_login_password(const char *password) { first_login_password_ = password; }

  // Home Assistant's actions hatch_request and hatch_items (the main loop): the page's own requests and its read of
  // the touch ring and the schedules, answered into the action's reply (web_api.h: ha_request, ha_items).
  void ha_request(const std::string &body, JsonObject out) { this->api_.ha_request(body, out); }
  void ha_items(int offset, JsonObject out) { this->api_.ha_items(offset, out); }
  void ha_stock(int offset, JsonObject out) { this->api_.ha_stock(offset, out); }

  // AsyncWebHandler (the web server's task).
  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;
  void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) override;
  bool isRequestHandlerTrivial() const override { return false; }

  // Device (the main loop).
  std::string name() override;
  std::string firmware() override;
  bool home_assistant() override { return ha_seen_; }
  // Whether a request to the page has gone to the main loop and been answered since this start (the web server's
  // task, the main loop and the network all work): what a firmware on trial needs to be reached by its page.
  bool page_answered() const { return page_answered_; }
  uint32_t uptime_s() override;
  LightNow light() override;
  SoundNow sound() override;
  ClockNow clock() override;
  TimeNow time() override;
  bool set_time(uint32_t epoch) override;
  bool set_wifi(const std::string &ssid, const std::string &password) override;
  bool browser_password_enabled() override { return password_ != nullptr || first_login_password_ != nullptr || optional_password_; }
  void set_optional_password(bool v) { optional_password_ = v; }
  void set_forget_stock_data(bool v) { forget_stock_ = v; }
  void set_voice(bool v) { voice_ = v; }
  void set_starter_ring(bool v) { starter_ring_ = v; }
#ifdef USE_TEXT
  // The text the clock scrolls while "Show the clock" is off: a build with or without the page's updates has it.
  void set_display_text(text::Text *t) { display_text_ = t; }
#endif
#ifdef USE_HATCH_WEB_UPDATE
  void set_update(update::UpdateEntity *u) { updater_ = u; }
  void set_update_component(Component *c) { update_component_ = c; }
  void set_auto_update(switch_::Switch *s) { auto_update_ = s; }
  void set_early_update(switch_::Switch *s) { early_update_ = s; }
#ifdef USE_TEXT
  void set_update_address(text::Text *t) { update_address_ = t; }
  void update_address(const std::string &url) override { if (update_address_ != nullptr) update_address_->make_call().set_value(url).perform(); }
#endif
  void update_automatic(bool on) override { if (auto_update_ != nullptr) { if (on) auto_update_->turn_on(); else auto_update_->turn_off(); } }
  void update_early(bool on) override { if (early_update_ != nullptr) { if (on) early_update_->turn_on(); else early_update_->turn_off(); } }
  UpdateNow update_now() override;
  void update_check() override { if (updater_ != nullptr) updater_->check(); }
  bool update_install(bool allow_older) override;
#endif
  // The running firmware has not proven itself yet (told by the config, from hatch_fallback): nothing is installed
  // over it from the page.
  void set_update_on_trial(bool v) { update_on_trial_ = v; }
  // Whether updates are checked against the publisher's signature, and why the last one was not installed ("" if it
  // was, or none was asked for): told by the config from the update entity.
  // What the update entity offers is older than the firmware running (told by the config).
  void set_update_older(bool v) { update_older_ = v; }
  void set_update_check(bool checked, const std::string &refused) {
    update_unchecked_ = !checked;
    if (update_refused_ != refused) update_refused_ = refused;
  }
  bool has_wifi() override;
  // Something else has the radio until the next start (the Bluetooth speaker, components/hatch_bluetooth): the Wi-Fi
  // is off and stays off, so travel mode's looks for home, its page network and the set-up network all stand still.
  void set_radio_taken(bool taken) { radio_taken_ = taken; }
  bool radio_taken() const { return radio_taken_; }
#ifdef USE_HATCH_WEB_TRAVEL
  // Travel mode (travel.h). The generated set-up code calls travel_early() before anything is set up: a Hatch that
  // was left in travel mode does not start its Wi-Fi at all.
  void travel_early(wifi::WiFiComponent *wifi);
  void set_travel_power(hatch_plus_power::HatchPlusPower *v) { travel_power_ = v; }
  void set_travel_button(binary_sensor::BinarySensor *v) { travel_button_ = v; }
  bool travel() const { return travel_.on(); }
  TravelNow travel_now() override;
  bool set_travel(bool on) override;
#endif
#ifdef USE_HATCH_WEB_SETUP
  std::vector<WifiSeen> wifi_seen() override { return seen_; }
  void wifi_scan() override { scan_at_ = millis() | 1u; }
  std::string join_failed() override { return join_failed_; }
#endif
  bool has_browser_password() override;
  bool clear_browser_password() override { return optional_password_ && forget_browser_password(); }
  std::string partitions() override;
  bool stock_identity() override;
  // Forgets everything kept on the Hatch and restarts it as new (the two-button hold; Home Assistant's action).
  void start_over();
  bool start_over_now() override { if (!optional_password_) return false; start_over(); return true; }
  bool first_login_required() override;
  bool set_browser_password(const std::string &password) override;
  // For Home Assistant (its own key guards the call): forget the password someone set on the page, so the one the
  // firmware was built with (or the first-login one) is asked for again. The way back in when it was forgotten.
  bool forget_browser_password();
  // Two presses of the bottom button. On the Hatch's own network: its password and address on the clock, and the
  // window in which a Hatch that has a home Wi-Fi takes requests there (access.h). Else: its address on the clock.
  void open_setup();
  NetNow net() override;
  PowerNow power() override;
  bool locked() override { return controller_->get_child_lock(); }
  bool manual_lock() override { return controller_->manual_child_lock(); }
  hatch_plus::LocalSettings local_settings() override { return controller_->local_settings(); }
  bool set_local_settings(const hatch_plus::LocalSettings &settings) override {
    return controller_->set_local_settings(settings);
  }
  int favorite() override { return controller_->current_favorite(); }
  uint32_t off_in_ms() override { return controller_->off_in_ms(); }
  void copy_stores(ring::Stores &out) override {
    out.favorites = controller_->favorite_store();
    out.schedules = controller_->schedule_store();
  }
  bool put_stores(const ring::Stores &stores) override { return controller_->replace_stores(stores.favorites, stores.schedules); }
  uint32_t stores_revision() override { return controller_->stores_revision(); }
  bool routine(const Favorite &favorite, hatch_plus::RoutinePlan &plan) override {
    return controller_->load_routine(favorite, plan);
  }
  bool put_routine(ring::Stores &stores, int slot, const hatch_plus::RoutinePlan &plan) override {
    return controller_->replace_routine(stores.favorites, stores.schedules, slot, plan);
  }
  int routine_step() override { return controller_->routine_step(); }
  bool next_routine_step() override { return controller_->next_routine_step(); }
  uint8_t snooze_minutes() override { return controller_->snooze_minutes(); }
  uint8_t snoozed_minutes() override { return controller_->snoozed_minutes(); }
  bool snooze_schedule() override { return controller_->snooze_schedule(); }
  std::string label() override { return saved_.label; }
  bool set_label(const std::string &label) override;
  ZoneNow zone_now() override;
  bool set_zone(const Zone &zone, bool by_browser) override;
  bool zone_automatic() override;
  void set_light(const LightWant &want) override;
  bool light_effects() override;
  bool play_sound(const std::string &uri, float volume, bool loop) override { return controller_->play_sound(uri, volume, loop); }
  void stop_sound() override { controller_->stop_sound(); }
  void pause(bool paused) override;
  void set_volume(float volume) override { player_->make_call().set_volume(volume).perform(); }
  void set_muted(bool muted) override;
  void set_loop(bool loop) override;
  bool seek(float position_s, float duration_s) override;
  bool play_favorite(int slot) override { return controller_->play(slot); }
  void all_off() override { controller_->stop(); }
  void off_after(uint32_t minutes) override { controller_->off_after(minutes); }
  void set_locked(bool locked) override;
  void set_clock(const ClockWant &want) override;
  bool capture_night_light() override { return controller_->capture_night_light(); }
  void show_address() override;
  void restart() override { restart_at_ = (millis() + 700) | 1u; }  // never 0: that means "none asked for"
  LibraryList library(const std::string &directory, int offset, int limit) override;
#ifdef USE_HATCH_WEB_CARD
  bool has_card() override { return true; }
#else
  bool has_card() override { return false; }
#endif
  std::vector<OwnSound> own_sounds() override { return own_; }
  std::string stock_favorites(std::string &out) override;
  bool set_sched_skip(int index, int times) override;
  int loudest() override;
  bool set_loudest(int percent) override;
  int sound_depth() override;
  bool set_sound_depth(int percent) override;
  HealthNow health() override;
  std::vector<hatch_plus::RecentEvent> recent() override;
  void set_source(const char *who) override;
  void set_by_hand(bool on) override { this->controller_->set_by_hand(on); }
  std::string update_password() override { return this->ota_password_; }
#ifdef USE_HATCH_WEB_CARD
  std::string recording_begin(const std::string &name, uint64_t bytes) override { return this->source_->recording_begin(name, bytes); }
  std::string recording_finish(std::string &path) override { return this->source_->recording_finish(path); }
  void recording_abort() override { this->source_->recording_abort_page(); }
  std::string recording_delete(const std::string &path) override { return this->source_->recording_delete(path); }
  std::string recording_rename(const std::string &path, const std::string &title, std::string &new_path) override {
    return this->source_->recording_rename(path, title, new_path);
  }
#endif

 protected:
  // One request on its way from the web server's task to the main loop and back. Whoever loses the race for
  // `state` frees it: the loop when the server's task gave up waiting, the server's task otherwise.
  struct Job {
    Request request;
    Reply reply;
    SemaphoreHandle_t done{nullptr};
    std::atomic<uint8_t> state{0};  // 0 waiting, 1 answered, 2 given up
    ~Job() { if (done != nullptr) vSemaphoreDelete(done); }
  };
  // A recording coming in (POST /api/upload), on the web server's task. The file is far too large to hold: each
  // piece is written to the card as it arrives (the one thing of the Hatch this task touches itself, see
  // take_upload_()); the start and the end go through the main loop like every other request.
  enum class Up : uint8_t { NONE, TAKING, REFUSED, FAILED };
  Up up_{Up::NONE};
  Reply up_reply_;
  uint64_t up_received_{0}, up_total_{0};
  std::atomic<uint32_t> up_stack_left_{0};
  Reply ask_(Request &&request);
  // What every request is asked before anything is answered or taken: that it names the Hatch itself (access.h:
  // host_allowed), and the page's password where there is one.
  enum class Auth : uint8_t { OK, WRONG_HOST, SET_UP_NETWORK_FIRST, SIGN_IN };
  // `signed_in` (may be nullptr): set when a page password is kept and this request gave it.
  Auth auth_(AsyncWebServerRequest *request, bool on_ap, bool *signed_in = nullptr);
  void take_upload_(AsyncWebServerRequest *request, const uint8_t *data, size_t len, size_t index, size_t total);
  void answer_upload_(AsyncWebServerRequest *request);
  void zone_begin_();
  void zone_publish_();
  // What the timezone's Keeper asks of the Hatch (zone_clock.h).
  bool keep_zone(const zones::ZoneKept &kept) override;
  bool keep_choice(const Zone &chosen) override;
  void zone_moved_clock() override { controller_->clock_moved(); }
  time_t zone_epoch() override { return ::time(nullptr); }
  uint8_t light_effect_();
  void set_light_effect_(uint8_t effect);
  bool save_();

  web_server_base::WebServerBase *base_;
  hatch_plus::HatchPlus *controller_{nullptr};
  light::LightState *light_{nullptr}, *clock_light_{nullptr};
  media_player::MediaPlayer *player_{nullptr};
#ifdef USE_HATCH_WEB_CARD
  sd_cache::SdCacheMediaSource *source_{nullptr};
#endif
  std::vector<OwnSound> own_;
  hatch_display::HatchDisplay *display_{nullptr};
  switch_::Switch *loop_switch_{nullptr}, *clock_switch_{nullptr}, *clock_follow_{nullptr}, *lock_switch_{nullptr}, *rainbow_{nullptr};
  sensor::Sensor *battery_{nullptr};
  binary_sensor::BinarySensor *external_power_{nullptr}, *wireless_power_{nullptr}, *charging_{nullptr};
  number::Number *volume_limit_{nullptr};
  number::Number *pulse_strength_{nullptr};
  bool generate_ap_password_{false};
  char ap_password_[9]{};
  void make_ap_password_();
  char ota_password_[17]{};
#ifdef USE_HATCH_WEB_OTA_PASSWORD
  esphome::ESPHomeOTAComponent *ota_{nullptr};
  void make_ota_password_();
#endif
  binary_sensor::BinarySensor *amplifier_problem_{nullptr};
  text_sensor::TextSensor *restart_reason_{nullptr}, *zone_sensor_{nullptr};
  // The timezone: who said which (zone_book.h), what was last put into the clock, and where the part of it that is
  // not the page's own choice is kept.
  zones::Keeper zone_{*this};
  std::string zone_told_;
  ESPPreferenceObject zone_preference_;
  sensor::Sensor *start_count_{nullptr};
  Api api_{*this};
  Saved saved_{};
  ESPPreferenceObject preference_;
  QueueHandle_t queue_{nullptr};
  std::string body_;  // of the request being received (the web server takes them one at a time)
  bool body_too_long_{false};
  bool ha_seen_{false}, address_at_start_{true}, page_answered_{false};
  const char *password_{nullptr};
  const char *first_login_password_{nullptr};
  ESPPreferenceObject password_preference_;
  std::mutex password_mutex_;
  BrowserPassword saved_password_{};
  std::string address_shown_;  // the address last scrolled across the clock
  uint32_t address_checked_{0}, connected_since_{0};
  // Off for this start: the Hatch did not stay up the last three times (see boot_guard.h).
  bool off_{false}, survived_{false}, radio_taken_{false};
  uint32_t restart_at_{0};
  uint32_t start_over_at_{0};
  bool optional_password_{false}, forget_stock_{false}, voice_{false};
  bool starter_ring_{false}, starter_checked_{false};
  bool update_on_trial_{false};
  bool update_unchecked_{false};
  bool update_older_{false};
  std::string update_refused_;
  // The bottom button's window for requests over the Hatch's own network (main loop only).
  access::Window window_;
  // A spoken prompt (hatch-voice://<name>), only while nothing else is playing.
  // keep_volume: the volume goes back to what it was once the words are out (a Hatch in use, not one being set up).
  void say_(const char *name, bool keep_volume = false);
  void starter_ring_once_();
  void forget_stock_data_();
#ifdef USE_HATCH_WEB_UPDATE
  update::UpdateEntity *updater_{nullptr};
  Component *update_component_{nullptr};
  switch_::Switch *auto_update_{nullptr};
  switch_::Switch *early_update_{nullptr};
#ifdef USE_TEXT
  text::Text *update_address_{nullptr};
#endif
#endif
#ifdef USE_TEXT
  text::Text *display_text_{nullptr};
#endif
#ifdef USE_HATCH_WEB_SETUP
  uint32_t wifi_apply_at_{0};
  uint32_t ready_at_{0};
  // While the Hatch offers its own Wi-Fi, every name asked of it is the Hatch (a phone that joins then opens the
  // set-up page by itself, the way a hotel's Wi-Fi does).
  int dns_fd_{-1};
  void answer_names_();
  void setup_loop_();
  // The networks around, for the set-up screen's list: looked for a few seconds after a start without a home Wi-Fi,
  // and again when the page asks.
  std::vector<WifiSeen> seen_;
  uint32_t scan_at_{0};
  void scan_networks_();
  // The first try at a network given on the set-up screen: when it cannot be joined within a minute and a quarter,
  // the Hatch forgets it and goes back to its set-up Wi-Fi, where the page says so.
  struct JoinTry { uint8_t version; uint8_t pending; char ssid[33]; };
  ESPPreferenceObject join_preference_;
  std::string join_failed_;
  bool join_pending_{false};
  // What two presses of the two-arrow button show, one card at a time (PASS, the password four digits at a time,
  // twice), then the address scrolled; empty when nothing is being shown.
  std::vector<std::pair<std::string, uint32_t>> setup_cards_;
  size_t setup_card_{0};
  uint32_t setup_card_at_{0};
  std::string setup_address_;
  void show_setup_cards_();
  std::string pending_ssid_, pending_password_;
#endif
#ifdef USE_HATCH_WEB_TRAVEL
  travel::Travel travel_;
  ESPPreferenceObject travel_preference_;
  hatch_plus_power::HatchPlusPower *travel_power_{nullptr};
  binary_sensor::BinarySensor *travel_button_{nullptr};
  // The name of the home network kept on the Hatch ("" for none): what a look for home looks for, and what
  // has_wifi() answers from while travel mode has taken the network away from ESPHome's Wi-Fi.
  std::string home_ssid_;
  bool travel_button_was_{false};
  uint32_t travel_show_at_{0}, volume_back_at_{0};
  float volume_back_{0};
  void read_home_();
  void travel_begin_();
  void travel_loop_();
  void travel_do_(const travel::Acts &acts);
  void travel_radio_off_();
  void travel_radio_on_();
  void travel_page_open_();
  bool travel_look_();
#endif
};
}  // namespace esphome::hatch_web
#endif  // USE_ESP32
