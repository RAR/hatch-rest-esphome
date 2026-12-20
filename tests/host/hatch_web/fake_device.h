#pragma once
// A pretend Hatch for the web page's API: it keeps what it is told in memory, the way the real one behaves as far as
// the page can see. Used by api_test.cpp and by the simulator the page is tested against (sim_main.cpp).
#include <chrono>
#include "web_api.h"
#include "zone_book.h"
// The Api's own parts (.cpp on the Hatch, where each is built by itself): a test here is one file, so they are
// taken in with the pretend Hatch, and whoever builds a test names that one file as before.
#include "api.cpp"            // NOLINT(bugprone-suspicious-include)
#include "api_state.cpp"      // NOLINT(bugprone-suspicious-include)
#include "api_ops_now.cpp"    // NOLINT(bugprone-suspicious-include)
#include "api_ops_lists.cpp"  // NOLINT(bugprone-suspicious-include)
#include "api_ops_setup.cpp"  // NOLINT(bugprone-suspicious-include)
#include "esphome/components/sd_cache/recordings.h"
#include <map>

namespace esphome::hatch_web {
class FakeDevice : public Device {
 public:
  bool ha{false}, lock{false}, time_valid{true}, fail_save{false};
  bool browser_auth{true}, first_login{false}, setup_network{false};
  std::vector<WifiSeen> seen;
  UpdateNow up;
  int update_checks{0};
  UpdateNow update_now() override { return up; }
  void update_check() override { update_checks++; }
  void update_automatic(bool on) override { up.automatic = on ? 1 : 0; }
  void update_early(bool on) override { up.early = on ? 1 : 0; }
  void update_address(const std::string &url) override { up.address = url; }
  bool installed_older{false};
  bool update_install(bool allow_older) override { if (up.state != 2) return false; up.state = 3; installed_older = allow_older; return true; }
  // A page password someone chose is kept.
  bool page_password{false};
  bool has_browser_password() override { return page_password; }
  TravelNow trip;
  TravelNow travel_now() override { return trip; }
  bool set_travel(bool on) override { if (!trip.supported) return false; trip.on = on; log.push_back(on ? "travel on" : "travel off"); return true; }
  bool wifi_kept{true};
  std::vector<WifiSeen> wifi_seen() override { return seen; }
  bool has_wifi() override { return wifi_kept; }
  LightNow light_now{};
  SoundNow sound_now{};
  ClockNow clock_now{};
  hatch_plus::LocalSettings settings_now{};
  ring::Stores st{};
  hatch_plus::RoutinePlan plans[hatch_plus::ROUTINE_RECORDS]{};
  int playing_step{-1};
  std::string label_text;
  // The real rules (zone_book.h), with US Central as the timezone the firmware was built with. report(): Home
  // Assistant reports a timezone with its time.
  zones::Book book;
  static zones::Tz month_rule_zone(int32_t std_s, int32_t dst_s, int m1, int w1, int32_t t1, int m2, int w2, int32_t t2) {
    zones::Tz tz{};
    tz.std_s = std_s;
    tz.dst_s = dst_s;
    tz.start.type = tz.end.type = zones::RULE_MONTH_WEEK_DAY;
    tz.start.month = static_cast<uint8_t>(m1); tz.start.week = static_cast<uint8_t>(w1); tz.start.time_s = t1;
    tz.end.month = static_cast<uint8_t>(m2); tz.end.week = static_cast<uint8_t>(w2); tz.end.time_s = t2;
    return tz;
  }
  static zones::Tz named_zone(const std::string &name) {
    if (name == "berlin") return month_rule_zone(-3600, -7200, 3, 5, 7200, 10, 5, 10800);
    if (name == "sydney") return month_rule_zone(-36000, -39600, 10, 1, 7200, 4, 1, 10800);
    if (name == "newfoundland") return month_rule_zone(12600, 9000, 3, 2, 7200, 11, 1, 7200);  // on no list of the page's
    if (name == "kathmandu") { zones::Tz tz{}; tz.std_s = tz.dst_s = -20700; return tz; }       // nor this one
    return month_rule_zone(21600, 18000, 3, 2, 7200, 11, 1, 7200);                              // US Central
  }
  void report(const zones::Tz &tz) { book.reported(tz); log.push_back("ha zone " + zones::posix(tz)); }
  int selected{-1};
  uint32_t off_ms{0}, uptime{1234};
  int hour{19}, minute{5}, dow{6};
  std::vector<std::string> log;  // what was asked of it, in order
  std::map<std::string, std::vector<LibraryEntry>> card;

  FakeDevice() {
    book.begin(named_zone("central"), Zone{}, zones::ZoneKept{});
    for (int i = 0; i < 70; i++) {
      char name[40];
      std::snprintf(name, sizeof(name), "Sleep_Track_%02d_20200101.mp3", i);
      card["/Sleep_Sounds"].push_back({name, std::string("hatch-library:///Sleep_Sounds/") + name, false, 1000000u + i});
    }
    card["/Sleep_Sounds"].push_back({"Crashing_Ocean_Waves_20210412.wav", "hatch-library:///Sleep_Sounds/Crashing_Ocean_Waves_20210412.wav", false, 5292044});
    card["/Downloaded"] = {{"BeRIOTYukiTTR_20220608.mp3", "hatch-library:///Downloaded/BeRIOTYukiTTR_20220608.mp3", false, 58561153},
                           {"RIOT_BrownNoise_CGV3_20240115.wav", "hatch-library:///Downloaded/RIOT_BrownNoise_CGV3_20240115.wav", false, 1057664}};
    card["/RestMini_Sounds"] = {{"Lullaby_One_20200115.mp3", "hatch-library:///RestMini_Sounds/Lullaby_One_20200115.mp3", false, 2000000}};
    card["/Restore_Sounds"] = {};
    card["/Recordings"] = {};
    card["/"] = {{"Sleep_Sounds", "/Sleep_Sounds", true, 0}, {"Downloaded", "/Downloaded", true, 0}, {"RestMini_Sounds", "/RestMini_Sounds", true, 0}, {"Restore_Sounds", "/Restore_Sounds", true, 0}};
  }
  std::string name() override { return "Hatch Test"; }
  std::string firmware() override { return "2026.10.0 (pretend)"; }
  bool home_assistant() override { return ha; }
  uint32_t uptime_s() override { return uptime; }
  LightNow light() override { return light_now; }
  bool effects{true};
  bool light_effects() override { return effects; }
  // A Hatch that takes a moment to start a sound (sim: /__sim/lag?ms=N): idle that long after play_sound().
  long sound_lag_ms{0};
  std::chrono::steady_clock::time_point lag_until{};
  SoundNow sound() override {
    if (std::chrono::steady_clock::now() >= lag_until) return sound_now;
    SoundNow idle{}; idle.volume = sound_now.volume; idle.position = -1;
    return idle;
  }
  ClockNow clock() override { return clock_now; }
  TimeNow time() override { return TimeNow{time_valid, hour, minute, dow}; }
  bool set_time(uint32_t epoch) override {
    time_valid = true;
    log.push_back("time " + std::to_string(epoch));
    return true;
  }
  bool set_wifi(const std::string &ssid, const std::string &) override {
    log.push_back("wifi " + ssid);
    return true;
  }
  bool browser_password_enabled() override { return browser_auth; }
  bool first_login_required() override { return first_login; }
  bool set_browser_password(const std::string &) override {
    if (fail_save) return false;
    first_login = false;
    log.emplace_back("browser password saved");
    return true;
  }
  NetNow net() override { return NetNow{"home-wifi", "192.168.1.50", -57}; }
  PowerNow power() override { return PowerNow{87.0f, true, false, true}; }
  bool locked() override {
    return hatch_plus::local_child_lock(settings_now.lock, time_valid ? dow : 0, hour * 60 + minute,
                                       light_now.on || sound_now.state != Playing::IDLE, lock);
  }
  bool manual_lock() override { return lock; }
  hatch_plus::LocalSettings local_settings() override { return settings_now; }
  bool set_local_settings(const hatch_plus::LocalSettings &settings) override {
    if (fail_save) return false;
    settings_now = settings;
    return true;
  }
  int favorite() override { return selected; }
  uint32_t off_in_ms() override { return off_ms; }
  void copy_stores(ring::Stores &out) override { out = st; }
  // The Hatch's own count of the writes of its lists (hatch_plus: stores_revision). `wrote()` is one such write,
  // from wherever (a request here, or the Hatch itself: a schedule that pauses after its one run, a skip used up, an
  // action of Home Assistant's from before these requests). `starts`: how often the Hatch has started; start_again()
  // is a restart, after which the count begins where no earlier one can have been.
  uint32_t starts{0}, rev{1};
  uint32_t stores_revision() override { return rev; }
  void wrote() { rev++; }
  void start_again() { rev = hatch_plus::first_revision(++starts); }
  bool put_stores(const ring::Stores &next) override {
    if (fail_save || !ring::valid(next)) return false;
    st = next;
    wrote();
    log.push_back("stores");
    return true;
  }
  bool routine(const Favorite &favorite, hatch_plus::RoutinePlan &plan) override {
    const int index = hatch_plus::routine_reference(favorite);
    if (index < 0) return false;
    plan = plans[index];
    return hatch_plus::valid_routine_plan(plan, favorite);
  }
  bool put_routine(ring::Stores &next, int slot, const hatch_plus::RoutinePlan &plan) override {
    if (fail_save) return false;
    const bool needed = hatch_plus::needs_routine_record(plan);
    if (needed) {
      const int index = hatch_plus::spare_routine_record(st.favorites);
      if (index < 0) return false;
      plans[index] = plan;
      hatch_plus::set_routine_reference(next.favorites.favorites[slot], index);
    }
    return put_stores(next);
  }
  int routine_step() override { return playing_step; }
  bool next_routine_step() override {
    if (playing_step < 0) return false;
    log.emplace_back("next step");
    ++playing_step;
    return true;
  }
  // A wake-up alarm that is on offers its plan's snooze; snoozed, everything is off until "off" ends it.
  uint8_t alarm_snooze{0}, alarm_snoozed{0};
  uint8_t snooze_minutes() override { return alarm_snooze; }
  uint8_t snoozed_minutes() override { return alarm_snoozed; }
  bool snooze_schedule() override {
    if (alarm_snooze == 0) return false;
    const uint8_t minutes = alarm_snooze;
    all_off();
    log.back() = "snooze";
    alarm_snoozed = minutes;
    return true;
  }
  std::string label() override { return label_text; }
  bool set_label(const std::string &text) override { label_text = text; log.push_back("label " + text); return !fail_save; }
  ZoneNow zone_now() override { return zones::now_of(book); }
  bool set_zone(const Zone &z, bool by_browser) override {
    if (by_browser) book.browser(z);
    else book.choose(z);
    log.push_back(std::string("zone ") + z.label + (by_browser ? " (browser)" : ""));
    return !fail_save;
  }
  bool zone_automatic() override { book.automatic(); log.push_back("zone automatic"); return !fail_save; }
  void set_light(const LightWant &w) override {
    if (w.has_color) { std::memcpy(light_now.rgbw, w.rgbw, 4); light_now.rainbow = false; light_now.effect = 0; if (!w.has_on) light_now.on = true; }
    if (w.has_brightness) light_now.brightness = w.brightness;
    if (w.has_on) light_now.on = w.on;
    if (w.has_effect) { light_now.effect = w.effect; light_now.rainbow = w.effect == esphome::hatch_plus::EFFECT_RAINBOW; if (w.effect) light_now.on = true; }
    if (!light_now.on) { light_now.rainbow = false; light_now.effect = 0; }
    log.push_back("light");
  }
  bool play_sound(const std::string &uri, float volume, bool loop) override {
    if (!hatch_plus::valid_uri(uri) || uri.empty()) return false;
    sound_now.uri = uri; sound_now.volume = volume; sound_now.loop = loop; sound_now.state = Playing::PLAYING; sound_now.muted = false;
    sound_now.position = 0; sound_now.duration = uri.find(".mp3") != std::string::npos ? 600 : 0;
    lag_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(sound_lag_ms);
    log.push_back(std::string(by_hand ? "play by hand " : "play ") + uri);
    return true;
  }
  void stop_sound() override { sound_now.state = Playing::IDLE; sound_now.uri.clear(); sound_now.position = -1; sound_now.duration = 0; log.push_back("stop"); }
  void pause(bool paused) override {
    if (sound_now.state != Playing::IDLE) sound_now.state = paused ? Playing::PAUSED : Playing::PLAYING;
    log.push_back(paused ? "pause" : "resume");
  }
  void set_volume(float v) override { sound_now.volume = v; log.push_back("volume"); }
  void set_muted(bool m) override { sound_now.muted = m; log.push_back(m ? "mute" : "unmute"); }
  void set_loop(bool l) override { sound_now.loop = l; log.push_back("loop"); }
  bool seek(float pos, float) override {
    if (sound_now.state == Playing::IDLE || !(sound_now.duration > 0)) return false;
    sound_now.position = pos; log.push_back("seek");
    return true;
  }
  bool play_favorite(int slot) override {
    if (!hatch_plus::valid_index(slot) || !st.favorites.favorites[slot].used) return false;
    const auto s = hatch_plus::spec_of_favorite(st.favorites.favorites[slot]);
    light_now.on = s.light_on; light_now.rainbow = s.rainbow; light_now.effect = s.effect; light_now.brightness = s.brightness;
    if (s.light_on) std::memcpy(light_now.rgbw, s.rgbw, 4);
    if (!s.uri.empty()) play_sound(s.uri, s.volume, s.repeat); else stop_sound();
    selected = slot;
    hatch_plus::RoutinePlan plan{};
    playing_step = routine(st.favorites.favorites[slot], plan) ? 0 : -1;
    alarm_snooze = playing_step == 0 && plan.wake_alarm ? plan.snooze_minutes : 0;
    alarm_snoozed = 0;
    log.push_back("favorite " + std::to_string(slot));
    return true;
  }
  void all_off() override { light_now.on = false; light_now.rainbow = false; light_now.effect = 0; stop_sound(); off_ms = 0; playing_step = -1; alarm_snooze = alarm_snoozed = 0; log.push_back("off"); }
  void off_after(uint32_t minutes) override { off_ms = minutes * 60000u; log.push_back("timer " + std::to_string(minutes)); }
  void set_locked(bool l) override { lock = l; log.push_back(l ? "lock" : "unlock"); }
  void set_clock(const ClockWant &w) override {
    if (w.has_show) clock_now.show = w.show;
    if (w.has_follow) clock_now.follow = w.follow;
    if (w.has_brightness) { clock_now.brightness = w.brightness; clock_now.follow = false; }
    if (w.has_text && clock_now.has_text) clock_now.text = w.text;
    log.push_back("clock");
  }
  bool capture_night_light() override { log.push_back("night"); return light_now.on; }
  void show_address() override { log.push_back("address"); }
  void restart() override { log.push_back("restart"); }
  // A Hatch without a card (the 1st generation): its own sounds instead, and what needs the card refused.
  bool has_sd{true};
  std::vector<OwnSound> own;
  std::string stock_text;
  std::string stock_favorites(std::string &out) override { if (stock_text.empty()) return "This Hatch has no favourites saved by the Hatch app"; out = stock_text; return ""; }
  LibraryList library(const std::string &directory, int offset, int limit) override {
    LibraryList out;
    if (!has_sd) { out.error = "This Hatch has no card"; return out; }
    const auto it = card.find(directory);
    if (it == card.end() || offset < 0) { out.error = "Directory unavailable"; return out; }
    const auto &all = it->second;
    for (size_t i = static_cast<size_t>(offset); i < all.size() && out.entries.size() < static_cast<size_t>(limit); i++) out.entries.push_back(all[i]);
    out.next = static_cast<uint32_t>(offset + out.entries.size());
    out.more = out.next < all.size();
    return out;
  }
  // Recordings: the card's rules for names (the real ones), the files themselves only as entries of the list.
  bool card_busy{false};
  std::string incoming;
  uint64_t incoming_bytes{0};
  bool on_card(const std::string &path) {
    for (const auto &e : card["/Recordings"]) if (e.uri == "hatch-library://" + path) return true;
    return false;
  }
  bool has_card() override { return has_sd; }
  std::vector<OwnSound> own_sounds() override { return own; }
  std::string recording_begin(const std::string &given, uint64_t bytes) override {
    if (!has_sd) return Device::recording_begin(given, bytes);
    namespace rec = sd_cache::recordings;
    if (card_busy) return rec::refusal({true, true, false, false, true});
    if (!incoming.empty()) return "Another recording is being added";
    std::string name = rec::clean_name(given);
    if (name.empty()) return rec::FORMATS;
    if (bytes <= 44) return "That file is empty";
    if (bytes > rec::MAX_BYTES) return "That file is larger than 50 MB";
    const std::string stem = name.substr(0, name.rfind('.')), ext = name.substr(name.rfind('.'));
    for (int n = 2; on_card(std::string(rec::FOLDER) + "/" + name); n++) name = stem + " " + std::to_string(n) + ext;
    incoming = std::string(rec::FOLDER) + "/" + name;
    incoming_bytes = bytes;
    log.push_back("recording begin " + incoming);
    return "";
  }
  std::string recording_finish(std::string &path) override {
    if (incoming.empty()) return "No recording is being added";
    path = incoming;
    card["/Recordings"].push_back({path.substr(path.rfind('/') + 1), "hatch-library://" + path, false, incoming_bytes});
    incoming.clear();
    log.push_back("recording kept " + path);
    return "";
  }
  void recording_abort() override { if (!incoming.empty()) log.push_back("recording given up " + incoming); incoming.clear(); }
  std::string recording_delete(const std::string &path) override {
    if (!sd_cache::recordings::allowed_path(path)) return "That is not a recording";
    if (sound_now.state != Playing::IDLE && sound_now.uri == "hatch-library://" + path) return "It is playing; stop it first";
    auto &all = card["/Recordings"];
    for (auto it = all.begin(); it != all.end(); ++it)
      if (it->uri == "hatch-library://" + path) { all.erase(it); log.push_back("recording deleted " + path); return ""; }
    return "That recording is not there any more";
  }
  std::string recording_rename(const std::string &path, const std::string &title, std::string &now) override {
    namespace rec = sd_cache::recordings;
    if (!rec::allowed_path(path)) return "That is not a recording";
    if (sound_now.state != Playing::IDLE && sound_now.uri == "hatch-library://" + path) return "It is playing; stop it first";
    const std::string stem = rec::clean_stem(title);
    if (stem.empty()) return "Use letters and numbers for the name";
    now = std::string(rec::FOLDER) + "/" + stem + "." + rec::ending(path);
    if (now == path) return "";
    if (!on_card(path)) return "That recording is not there any more";
    if (on_card(now)) return "There is already a recording with that name";
    for (auto &e : card["/Recordings"]) if (e.uri == "hatch-library://" + path) { e.name = now.substr(now.rfind('/') + 1); e.uri = "hatch-library://" + now; }
    log.push_back("recording renamed " + now);
    return "";
  }
  // The loudest volume, health and Recent: kept here as plain values.
  int loud{100};
  HealthNow healthy{};
  std::vector<hatch_plus::RecentEvent> events;
  std::vector<std::string> sources;
  bool set_sched_skip(int index, int times) override {
    if (index < 0 || index >= static_cast<int>(hatch_plus::SCHEDULE_COUNT) || !st.schedules.entries[index].used) return false;
    if (st.schedules.entries[index].skip != static_cast<uint8_t>(times)) wrote();
    st.schedules.entries[index].skip = static_cast<uint8_t>(times); return true;
  }
  int loudest() override { return loud; }
  bool set_loudest(int percent) override { loud = percent; return true; }
  int depth{80};
  int sound_depth() override { return depth; }
  bool set_sound_depth(int percent) override { if (depth < 0) return false; depth = percent; return true; }
  HealthNow health() override { return healthy; }
  std::vector<hatch_plus::RecentEvent> recent() override { return events; }
  void set_source(const char *who) override { sources.push_back(who != nullptr ? who : "-"); }
  bool by_hand{false};
  void set_by_hand(bool on) override { by_hand = on; }
  std::string ota_pw, parts;
  std::string update_password() override { return ota_pw; }
  std::string partitions() override { return parts; }
};
}  // namespace esphome::hatch_web
