// The Hatch's own web page on the device, as a whole: what is set up at the start and what the main loop does each
// pass. Its parts: hatch_web_http.cpp (the web server's task), hatch_web_device.cpp (the Device the requests are
// answered from), hatch_web_setup.cpp (the Hatch's own Wi-Fi and the first set-up), hatch_web_travel.cpp (travel mode).
#include "hatch_web.h"
#include "restart_gate.h"
#ifdef USE_ESP32

#include "page_gz.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#include <esp_attr.h>
#include <esp_system.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <algorithm>
#include <cstring>

namespace esphome::hatch_web {
static const char *const TAG = "hatch_web";
static constexpr uint32_t ADDRESS_AT_MS = 30000;
// A recording that is coming in and has brought nothing for this long: its phone went away (the web server itself
// gives a silent connection up after 5 s, and tells nobody).
static constexpr uint32_t UPLOAD_QUIET_MS = 20000;
// Kept through a restart, lost in a power cut. Not initialised: see boot_guard.h.
static RTC_NOINIT_ATTR BootGuard rtc_boot_guard;

void HatchWeb::setup() {
  // First of all, before anything of this component that could bring the Hatch down.
  if (!guard_begin(rtc_boot_guard, esp_reset_reason() == ESP_RST_POWERON)) {
    this->off_ = true;
    // The clock keeps its timezone on such a start too: the schedules run by it.
    this->zone_begin_();
    ESP_LOGE(TAG, "The Hatch did not stay up the last %u starts: the web page is off for this one", static_cast<unsigned>(GUARD_LIMIT));
#ifdef USE_HATCH_WEB_TRAVEL
    this->travel_begin_();   // the button must still bring the Wi-Fi back
#endif
    return;
  }
  this->preference_ = global_preferences->make_preference<Saved>(SAVED_KEY);
  Saved stored{};
  if (this->preference_.load(&stored) && stored.version == 1 && std::memchr(stored.label, 0, sizeof(stored.label)) != nullptr &&
      (!stored.zone.set || valid_zone(stored.zone))) {
    this->saved_ = stored;
  }
  if (this->browser_password_enabled()) {
    this->password_preference_ = global_preferences->make_preference<BrowserPassword>(BROWSER_PASSWORD_KEY);
    BrowserPassword saved{};
    if (this->password_preference_.load(&saved) && saved.version == 1 &&
        std::memchr(saved.value, 0, sizeof(saved.value)) != nullptr && internal::valid_browser_password(saved.value)) {
      this->saved_password_ = saved;
    }
  }
  this->zone_begin_();
#ifdef USE_HATCH_WEB_SETUP
  if (this->generate_ap_password_) this->make_ap_password_();
  // A network given on the set-up screen is on trial for its first start (see loop()).
  this->join_preference_ = global_preferences->make_preference<JoinTry>(JOIN_KEY);
  JoinTry tried{};
  if (this->join_preference_.load(&tried) && tried.version == 1 && std::memchr(tried.ssid, 0, sizeof(tried.ssid)) != nullptr) {
    if (tried.pending == 1) this->join_pending_ = true;
    else if (tried.pending == 2) this->join_failed_ = tried.ssid;
  }
  this->scan_at_ = (millis() + 5000u) | 1u;
#endif
#ifdef USE_HATCH_WEB_TRAVEL
  this->travel_begin_();
#endif
#ifdef USE_HATCH_WEB_OTA_PASSWORD
  this->make_ota_password_();
#endif
  this->queue_ = xQueueCreate(4, sizeof(Job *));
  if (this->queue_ == nullptr) {
    ESP_LOGE(TAG, "No memory for the request queue");
    this->mark_failed();
    return;
  }
  this->base_->init();
  this->base_->add_handler(this);
}

void HatchWeb::dump_config() {
  if (this->off_) {
    ESP_LOGCONFIG(TAG, "Hatch web page: OFF for this start (the Hatch did not stay up the last starts)");
    return;
  }
  const ZoneNow zone = this->zone_now();
  ESP_LOGCONFIG(TAG, "Hatch web page: %u bytes gzipped, port %u, timezone %s %s (from: %s)", static_cast<unsigned>(PAGE_GZ_SIZE),
                static_cast<unsigned>(this->base_->get_port()), zone.name.c_str(), zone.rule.c_str(), zone.from.c_str());
}

void HatchWeb::loop() {
  this->zone_watch();
  this->zone_publish_();
  if (!this->survived_ && millis() > GUARD_SURVIVED_MS) {
    this->survived_ = true;
    guard_survived(rtc_boot_guard);
  }
#ifdef USE_HATCH_WEB_TRAVEL
  this->travel_loop_();
#endif
  // A restart that was asked for happens on every kind of start: starting over (the button hold, Home Assistant)
  // and leaving travel mode work on a start where the page is off, too.
  // Not with the bottom button still down: the original bootloader would start its maker's recovery program instead
  // of this firmware (restart_gate.h).
#ifdef USE_HATCH_WEB_TRAVEL
  const bool button_down = this->travel_button_ != nullptr && this->travel_button_->state;
#else
  const bool button_down = false;
#endif
  if (this->start_over_at_ != 0 && restart_now(millis(), this->start_over_at_, button_down)) {
    this->start_over_at_ = 0;
    App.safe_reboot();
  }
  if (this->restart_at_ != 0 && restart_now(millis(), this->restart_at_, button_down)) {
    this->restart_at_ = 0;
    App.safe_reboot();
  }
  if (this->off_) return;
  // The button's window is for the Hatch's own network: back on the home Wi-Fi it is shut.
  if (wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected()) this->window_.close();
#ifdef USE_HATCH_WEB_SETUP
  if (this->setup_card_at_ != 0 && static_cast<int32_t>(millis() - this->setup_card_at_) >= 0) this->show_setup_cards_();
#endif
#ifdef USE_API
  // Once a Home Assistant (or anything else that speaks its protocol) has connected, the ring and the schedules are
  // its to keep until the next start.
  if (!this->ha_seen_ && api::global_api_server != nullptr && api::global_api_server->is_connected()) this->ha_seen_ = true;
#endif
  // One request a pass: two in one (a page load asks for its state and its items together) made this the longest
  // thing the main loop did, 100 ms. The second waits one pass, about 16 ms.
  Job *job = nullptr;
  if (xQueueReceive(this->queue_, &job, 0) == pdTRUE) {
    if (job->request.setup) {
      // Over the Hatch's own network: whether the button's window is open, which a request keeps open (access.h).
      const uint32_t now = millis();
      job->request.window = this->window_.is_open(now);
      this->window_.request(now);
#ifdef USE_HATCH_WEB_TRAVEL
      // In travel mode the Hatch's own network stays open five minutes from the last thing a phone on it asked.
      this->travel_.request(now);
#endif
    }
    job->reply = this->api_.handle(job->request);
    uint8_t waiting = 0;
    if (job->state.compare_exchange_strong(waiting, 1)) {
      xSemaphoreGive(job->done);
      this->page_answered_ = true;
    } else {
      delete job;  // nobody is waiting for it any more
    }
  }
#ifdef USE_HATCH_WEB_CARD
  if (this->source_->recording_active() && this->source_->recording_idle_ms() > UPLOAD_QUIET_MS) this->source_->recording_abort_page();
#endif
  if (const uint32_t left = this->up_stack_left_.exchange(0); left != 0)
    ESP_LOGD(TAG, "A recording was taken; the web server's task had %u bytes of stack to spare", static_cast<unsigned>(left));
#ifdef USE_HATCH_WEB_SETUP
  this->setup_loop_();
#endif
  if (this->starter_ring_ && !this->starter_checked_ && millis() > 12000u) this->starter_ring_once_();
  // The address on the clock, for a Hatch nobody's Home Assistant looks after: once it has been on the Wi-Fi for ten
  // seconds (not before half a minute after the start), and again whenever the address is another one. A Hatch
  // that is given its Wi-Fi on the set-up page joins minutes after it started: it shows the address then.
  if (this->address_at_start_ && !this->ha_seen_ && static_cast<uint32_t>(millis() - this->address_checked_) >= 2000) {
    this->address_checked_ = millis();
    const bool connected = wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected();
    if (!connected) {
      this->connected_since_ = 0;
    } else if (this->connected_since_ == 0) {
      this->connected_since_ = millis() | 1;
    } else if (millis() > ADDRESS_AT_MS && static_cast<uint32_t>(millis() - this->connected_since_) >= 10000) {
      const std::string ip = this->net().ip;
      if (!ip.empty() && ip != this->address_shown_) {
        this->address_shown_ = ip;
        this->display_->show_scrolling_text_once(ip);
      }
    }
  }
}

// Through the page's own request code, so what is kept is exactly what the page would have saved.
void HatchWeb::starter_ring_once_() {
  this->starter_checked_ = true;
  auto marker = global_preferences->make_preference<uint8_t>(STARTER_KEY);
  uint8_t done = 0;
  if (marker.load(&done) && done == 1) return;
  if (this->controller_->ring_count() == 0 && !this->ha_seen_) {
    static const char *const ITEMS[] = {
        R"({"op":"ring_save","name":"White noise","step":{"on":true,"rgbw":[255,169,0,0],"b":20,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/003_pinknoise16.wav"}})",
        R"({"op":"ring_save","name":"Ocean","step":{"on":true,"rgbw":[0,235,255,0],"b":20,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/005_oceanwaves16.wav"}})",
        R"({"op":"ring_save","name":"Lullaby","step":{"on":true,"rgbw":[255,0,0,0],"b":10,"vol":25,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"}})",
        R"({"op":"ring_save","name":"Night light","step":{"on":true,"rgbw":[0,0,0,255],"b":40,"vol":0,"uri":""}})",
    };
    int kept = 0;
    for (const char *item : ITEMS) kept += this->api_.handle(Request{true, "/api/do", "", item, false}).status == 200;
    ESP_LOGI(TAG, "A new Hatch: %d starter items on the touch ring", kept);
  }
  done = 1;
  marker.save(&done);
}
void HatchWeb::say_(const char *name, bool keep_volume) {
  if (!this->voice_ || this->player_ == nullptr) return;
  if (this->player_->state == media_player::MEDIA_PLAYER_STATE_PLAYING) return;
  // Once, at a volume that is heard without startling: a Hatch that is being set up has no volume of its people's yet.
  this->player_->make_call().set_command(media_player::MEDIA_PLAYER_COMMAND_REPEAT_OFF).perform();
  if (this->player_->volume < 0.3f || this->player_->volume > 0.6f) {
#ifdef USE_HATCH_WEB_TRAVEL
    if (keep_volume && this->volume_back_at_ == 0) {
      this->volume_back_ = this->player_->volume;
      this->volume_back_at_ = (millis() + 3500u) | 1u;
    }
#else
    (void) keep_volume;
#endif
    this->player_->make_call().set_volume(0.45f).perform();
  }
  this->player_->make_call().set_media_url(std::string("hatch-voice://") + name).perform();
}
void HatchWeb::start_over() {
  if (this->start_over_at_ != 0) return;
  // Forgotten at once: with the power button held, the power chip cuts the power by itself a few seconds on (the
  // rc4 hold said "starting over" and then came back with everything still there). The words and the restart follow.
  global_preferences->reset();
  if (this->forget_stock_) this->forget_stock_data_();
#ifdef USE_HATCH_WEB_TRAVEL
  this->travel_.forget();   // (the restart brings the Wi-Fi back up)
#endif
  this->say_("new");
  ESP_LOGW(TAG, "Forgetting everything kept on this Hatch and starting as new");
  this->display_->show_text_overlay("nEW", 0);
  this->start_over_at_ = (millis() + (this->voice_ ? 2500u : 1500u)) | 1u;
}
// Starting over also forgets what the original firmware kept in the settings store (its Wi-Fi name and password, its
// settings): a Hatch handed on carries nobody's network. NOT the original's namespace NVSC: it holds nothing of a
// household's, and nothing here can make it again. Nothing of the original's is touched at an ordinary start.
static constexpr const char *STOCK_IDENTITY = "NVSC";
bool HatchWeb::stock_identity() {
  nvs_iterator_t it = nullptr;
  const bool there = nvs_entry_find(NVS_DEFAULT_PART_NAME, STOCK_IDENTITY, NVS_TYPE_ANY, &it) == ESP_OK;
  nvs_release_iterator(it);
  return there;
}
void HatchWeb::forget_stock_data_() {
  std::vector<std::string> names;
  nvs_iterator_t it = nullptr;
  esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, nullptr, NVS_TYPE_ANY, &it);
  while (err == ESP_OK) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    const std::string ns = info.namespace_name;
    if (ns != "esphome" && ns != "phy" && ns != STOCK_IDENTITY && std::find(names.begin(), names.end(), ns) == names.end()) names.push_back(ns);
    err = nvs_entry_next(&it);
  }
  nvs_release_iterator(it);
  for (const auto &ns : names) {
    nvs_handle_t handle;
    if (nvs_open(ns.c_str(), NVS_READWRITE, &handle) != ESP_OK) continue;
    nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
    ESP_LOGW(TAG, "Erased what an earlier firmware kept under '%s'", ns.c_str());
  }
}
}  // namespace esphome::hatch_web
#endif  // USE_ESP32
