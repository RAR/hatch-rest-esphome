#pragma once
// What the Hatch's page and the Hatch say to each other, as plain data: what is on now, what a request wants, and
// the `Device` a request is answered from (HatchWeb on the Hatch, a pretend one in the tests). See web_api.h.
#include "esphome/components/hatch_plus/ring_model.h"
#include "esphome/components/hatch_plus/local_settings.h"
#include "esphome/components/hatch_plus/routine.h"
// On the Hatch the JSON library comes through ESPHome's own header, with ESPHome's settings for it.
#if __has_include("esphome/components/json/json_util.h")
#include "esphome/components/json/json_util.h"
#else
#include <ArduinoJson.h>
#include <algorithm>
#endif
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace esphome::hatch_web {
using hatch_plus::Favorite;
using hatch_plus::FavoriteSpec;
namespace ring = hatch_plus::ring;

struct LightNow {
  bool on{false}, rainbow{false};
  uint8_t rgbw[4]{0, 0, 0, 255};
  float brightness{0.3f};
  uint8_t effect{0};  // hatch_plus::EFFECT_...; `rainbow` is true when it is the rainbow
};
// What a request wants of the light: only what it names is changed.
struct LightWant {
  bool has_on{false}, on{false}, has_color{false}, has_brightness{false};
  uint8_t rgbw[4]{0, 0, 0, 255};
  float brightness{0.3f};
  // The effect to play (hatch_plus::EFFECT_...; none ends whatever plays). A request that says only "rainbow",
  // as the page did before there were others, comes here as the rainbow or none.
  bool has_effect{false};
  uint8_t effect{0};
};
// An effect as a request names it: "effect" (a name) when it is there, else the "rainbow" yes/no from before.
// False when the name is not an effect. `given` says whether the request named either.
inline bool effect_from(JsonVariantConst effect, JsonVariantConst rainbow, bool &given, uint8_t &out) {
  given = false;
  if (!effect.isNull()) {
    if (!effect.is<const char *>()) return false;
    const int e = hatch_plus::effect_of_name(effect.as<const char *>());
    if (e < 0) return false;
    given = true;
    out = static_cast<uint8_t>(e);
  } else if (!rainbow.isNull()) {
    given = true;
    out = (rainbow | false) ? hatch_plus::EFFECT_RAINBOW : hatch_plus::EFFECT_NONE;
  }
  return true;
}
enum class Playing : uint8_t { IDLE, PLAYING, PAUSED };
struct SoundNow {
  Playing state{Playing::IDLE};
  float volume{0.3f};
  bool muted{false}, loop{true};
  std::string uri;           // what the Hatch's own player is playing ("" for nothing, or something sent from elsewhere)
  float position{-1}, duration{0};  // seconds; -1 and 0 when not known
};
constexpr size_t CLOCK_TEXT_MAX = 128;  // as Home Assistant's "Display Text"
struct ClockNow {
  bool show{true}, follow{true}, held{false};
  float brightness{0.3f};
  // What the clock shows in place of the time while "show" is off (where the unit has such a text).
  bool has_text{false};
  std::string text;
};
struct ClockWant {
  bool has_show{false}, show{false}, has_follow{false}, follow{false}, has_brightness{false};
  float brightness{0.3f};
  bool has_text{false};
  std::string text;
};
struct TimeNow {
  bool valid{false};
  int hour{0}, minute{0}, day_of_week{1};  // 1 = Sunday
};
struct NetNow {
  std::string ssid, ip;
  int rssi{0};
};
// What the page shows where there is no Home Assistant to send alerts: problems the unit reports about itself.
struct HealthNow {
  bool card_problem{false}, amp_problem{false}, sound_stuck{false}, reconnecting{false};
  std::string restart_reason;
  int starts{-1};
};
struct WifiSeen {
  std::string ssid;
  int rssi{0};
  bool secure{true};
};
struct UpdateNow {
  bool supported{false};
  std::string current, latest;
  int state{0};         // 0 not known yet, 1 up to date, 2 a newer one is there, 3 installing, 4 could not look
  int automatic{-1};    // installing by itself in the night: -1 this build has no such choice, 0 off, 1 on
  int early{-1};        // taking new versions before everyone else: the same three
  bool has_address{false};  // the address it looks at can be changed
  std::string address;      // one set by hand ("" = the firmware's own)
  int progress{-1};     // percent while installing, when known
  bool trial{false};    // the firmware running now has not proven itself yet: nothing is installed over it
  bool unchecked{false};    // this build installs updates without checking who signed them
  bool older{false};        // what is offered is older than the firmware running: a way back, not an update
  std::string refused;      // why the last install did not happen ("" when none was refused)
};
// Travel mode (travel.h), where the build and the board have it.
struct TravelNow {
  bool supported{false};
  bool on{false};
  uint32_t page_s{0};   // how long the Hatch's own network stays open for the page; 0 when it is not open
};
struct PowerNow {
  float battery{-1};  // percent; -1 when not known
  bool external{false}, wireless{false};
  bool charging{false};  // on power, and the charger says it is charging
};
// A timezone as the clock needs it: seconds west of UTC for standard and summer time, and when summer time starts
// and ends ("the w-th d-day of month m at t seconds", w 5 = the last). start[0] == 0: no summer time.
struct Zone {
  char label[40]{};
  int32_t std_s{0}, dst_s{0};
  int32_t start[4]{0, 0, 0, 0}, end[4]{0, 0, 0, 0};
  bool set{false};
};
// The timezone in use, for the page: its name where it came with one ("" otherwise), its rule as a POSIX TZ text
// (zone_book.h: posix()), who said it ("page": chosen there, "ha": Home Assistant, "browser": the phone it was set
// up from, "built": the firmware's own), and the rule Home Assistant reported last ("" when it never did).
struct ZoneNow {
  std::string name, rule, from, ha;
};
inline bool valid_zone(const Zone &z) {
  if (std::memchr(z.label, 0, sizeof(z.label)) == nullptr) return false;
  if (z.std_s < -14 * 3600 || z.std_s > 12 * 3600 || z.dst_s < -15 * 3600 || z.dst_s > 12 * 3600) return false;
  if (z.start[0] == 0) return true;
  for (const auto *r : {z.start, z.end})
    if (r[0] < 1 || r[0] > 12 || r[1] < 1 || r[1] > 5 || r[2] < 0 || r[2] > 6 || r[3] < -86400 || r[3] > 2 * 86400) return false;
  return true;
}
struct LibraryEntry {
  std::string name, uri;
  bool directory{false};
  uint64_t size{0};
};
struct LibraryList {
  std::vector<LibraryEntry> entries;
  uint32_t next{0};
  bool more{false};
  std::string error;
};
// A sound the Hatch has of its own, where there is no card to read (the 1st generation: the original's sounds on its
// flash chip, and noise made on the Hatch): its name as people know it, where it is played from, and the page's group
// it is shown in (catalog.json's "kinds": 0 Basics, 3 Music).
struct OwnSound {
  std::string name, uri;
  uint8_t kind{0};
};

class Device {
 public:
  virtual ~Device() = default;
  virtual std::string name() = 0;        // as built ("Hatch Test1 2a5d3c")
  virtual std::string firmware() = 0;
  virtual bool home_assistant() = 0;     // one is connected: the time is its
  virtual uint32_t uptime_s() = 0;
  virtual LightNow light() = 0;
  virtual SoundNow sound() = 0;
  virtual ClockNow clock() = 0;
  virtual TimeNow time() = 0;
  virtual bool set_time(uint32_t epoch) = 0;
  virtual bool set_wifi(const std::string &ssid, const std::string &password) = 0;
  virtual bool browser_password_enabled() = 0;
  virtual bool first_login_required() = 0;
  virtual bool set_browser_password(const std::string &password) = 0;
  virtual NetNow net() = 0;
  virtual PowerNow power() = 0;
  virtual bool locked() = 0;
  virtual bool manual_lock() = 0;
  virtual hatch_plus::LocalSettings local_settings() = 0;
  virtual bool set_local_settings(const hatch_plus::LocalSettings &settings) = 0;
  virtual int favorite() = 0;            // the slot last started; -1 for none
  virtual uint32_t off_in_ms() = 0;      // "everything off" still to come; 0 for none
  virtual void copy_stores(ring::Stores &out) = 0;
  // A number that changes with every write of the touch ring, the schedules or their options, whoever made it (a
  // request here, a button on the Hatch, a schedule pausing itself after its one run, a skip used up), and that a
  // restart never gives again for other contents. Never 0.
  virtual uint32_t stores_revision() = 0;
  virtual bool put_stores(const ring::Stores &stores) = 0;
  virtual bool routine(const Favorite &favorite, hatch_plus::RoutinePlan &plan) = 0;
  virtual bool put_routine(ring::Stores &stores, int slot, const hatch_plus::RoutinePlan &plan) = 0;
  virtual int routine_step() = 0;
  virtual bool next_routine_step() = 0;
  virtual uint8_t snooze_minutes() = 0;
  virtual uint8_t snoozed_minutes() = 0;  // until the snoozed alarm is back, rounded up (0: none is snoozed)
  virtual bool snooze_schedule() = 0;
  virtual std::string label() = 0;       // the name its people gave it ("" for none)
  virtual bool set_label(const std::string &label) = 0;
  virtual ZoneNow zone_now() = 0;
  // `by_browser`: not chosen by anyone, the page sent its phone's own by itself. Kept apart from a choice, and used
  // only where neither a choice nor Home Assistant says otherwise.
  virtual bool set_zone(const Zone &zone, bool by_browser) = 0;
  // The choice made on the page is taken off: Home Assistant's timezone (or whatever else is known) is used again.
  virtual bool zone_automatic() = 0;
  virtual void set_light(const LightWant &want) = 0;
  virtual bool play_sound(const std::string &uri, float volume, bool loop) = 0;
  virtual void stop_sound() = 0;
  virtual void pause(bool paused) = 0;
  virtual void set_volume(float volume) = 0;
  virtual void set_muted(bool muted) = 0;
  virtual void set_loop(bool loop) = 0;
  virtual bool seek(float position_s, float duration_s) = 0;
  virtual bool play_favorite(int slot) = 0;
  virtual void all_off() = 0;
  virtual void off_after(uint32_t minutes) = 0;
  virtual void set_locked(bool locked) = 0;
  virtual void set_clock(const ClockWant &want) = 0;
  virtual bool capture_night_light() = 0;
  virtual void show_address() = 0;
  virtual void restart() = 0;
  virtual LibraryList library(const std::string &directory, int offset, int limit) = 0;
  // A Hatch with no card (the 1st generation): no sound files, recordings or Hatch app favourites to read. The sounds
  // it has instead (none where it has only the card's).
  virtual bool has_card() { return true; }
  virtual std::vector<OwnSound> own_sounds() { return {}; }
  // The favourites Hatch's own app saved on the card (one JSON text): "" and the text, or why there is none.
  virtual std::string stock_favorites(std::string &out) = 0;
  virtual bool set_sched_skip(int index, int times) = 0;
  virtual int loudest() = 0;  // percent, 10-100
  virtual bool set_loudest(int percent) = 0;
  // How far the light swings in "With the sound": percent, 0-100; -1 where the unit has no such setting.
  virtual int sound_depth() = 0;
  virtual bool set_sound_depth(int percent) = 0;
  virtual HealthNow health() = 0;
  virtual std::vector<hatch_plus::RecentEvent> recent() = 0;
  // Who the changes that follow are by, for the unit's "Recent" (nullptr: back to "an app").
  virtual void set_source(const char *who) = 0;
  // A request is being answered (true) or is done (false): what it starts or stops by hand fades in and out quickly.
  virtual void set_by_hand(bool on) { (void) on; }
  // This unit's own update password ("" when the build has none of its own): shown on the page after sign-in.
  virtual std::string update_password() = 0;
  // For the set-up screen: whether a home Wi-Fi is kept, the networks seen around (strongest first), a new look
  // around, and whether the last network given could not be joined (its name; "" when not).
  // The light plays the candle, the ocean, breathing and with the sound as well as the rainbow.
  virtual bool light_effects() { return false; }
  virtual bool has_wifi() { return true; }
  virtual std::vector<WifiSeen> wifi_seen() { return {}; }
  virtual void wifi_scan() {}
  virtual std::string join_failed() { return ""; }
  // A page password someone chose is there; and taking it off again (only where the build lets the page go without).
  virtual bool has_browser_password() { return false; }
  virtual bool clear_browser_password() { return false; }
  // What the flash is divided into, for whoever looks after the firmware.
  virtual std::string partitions() { return ""; }
  // The original firmware's namespace NVSC is still in the settings store.
  virtual bool stock_identity() { return false; }
  // Forget everything kept on the Hatch and restart it as new (only where the build offers it).
  virtual bool start_over_now() { return false; }
  // The firmware's own updates (where the build has them): what is known, look again, install the newer one.
  virtual UpdateNow update_now() { return {}; }
  virtual void update_check() {}
  // `allow_older`: the person asking chose the offered version although it is older than the one running.
  virtual bool update_install(bool allow_older) { (void) allow_older; return false; }
  virtual void update_automatic(bool) {}
  virtual void update_early(bool) {}
  virtual void update_address(const std::string &) {}
  // Travel mode: whether it is on, and switching it (false where there is none).
  virtual TravelNow travel_now() { return {}; }
  virtual bool set_travel(bool) { return false; }
  // A person's own recordings on the card (sd_cache/recordings.h). Each answers "" when it went well, else what to
  // tell the person. Between a begin and a finish the bytes go to the card without passing through here.
  virtual std::string recording_begin(const std::string &, uint64_t) { return "This Hatch cannot take recordings"; }
  virtual std::string recording_finish(std::string &) { return "This Hatch cannot take recordings"; }
  virtual void recording_abort() {}
  virtual std::string recording_delete(const std::string &) { return "This Hatch cannot take recordings"; }
  virtual std::string recording_rename(const std::string &, const std::string &, std::string &) { return "This Hatch cannot take recordings"; }
};

// Where an upload is (POST /api/upload): the file is about to come, it is all there, or it was given up.
enum class UploadStep : uint8_t { NONE, BEGIN, FINISH, GIVE_UP };
struct Request {
  bool post{false};
  std::string path, query, body;
  bool setup{false};
  UploadStep upload{UploadStep::NONE};
  uint64_t upload_bytes{0};  // BEGIN: how long the file is said to be
  bool window{false};        // over the Hatch's own network: the bottom button's window is open (access.h)
  bool ha{false};            // from Home Assistant, over its own connection (access.h: from_home_assistant)
  bool signed_in{false};     // a page password is set and this request gave it
};
struct Reply {
  int status{200};
  std::string body;           // sent by its length: it may hold any bytes
  const char *type{nullptr};  // its kind where it is not JSON
};
}  // namespace esphome::hatch_web
