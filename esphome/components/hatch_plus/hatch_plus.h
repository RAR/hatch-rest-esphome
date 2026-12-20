#pragma once
#include <ctime>
#include "decisions.h"
#include "favorites.h"
#include "input.h"
#include "light_sound.h"
#include "light_snapshot.h"
#include "local_settings.h"
#include "recent_log.h"
#include "routine.h"
#include "routine_runner.h"
#include "scheduler.h"
#include "schedules.h"
#include "stores.h"
#include "timers.h"
#include "time_anchor.h"
#include "esphome/components/light/light_state.h"
#ifdef USE_HATCH_PLUS_PRESETS
#include "esphome/components/select/select.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text/text.h"
#include "esphome/components/hatch_display/hatch_display.h"
#endif
#include "esphome/components/media_player/media_player.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include <functional>
#include <vector>

namespace esphome {
namespace select { class Select; }
namespace switch_ { class Switch; }
namespace text { class Text; }
namespace hatch_display { class HatchDisplay; }
namespace hatch_night_light { class HatchNightLight; }
}
namespace esphome::hatch_plus {
// Who a change is by, for as long as one call lasts.
struct WhoScope {
  const char *&slot;
  const char *before;
  WhoScope(const char *&s, const char *who) : slot(s), before(s) { slot = who; }
  ~WhoScope() { slot = before; }
};
// The ESPHome component. It owns the parts (the Scheduler, the plan's runner, the buttons' Input, LightSound, the
// Recent log, the stores) and wires them to the light, the player and the display; hatch_plus_*.cpp hold its work by
// subject. It is also what each part acts through (Actuator, RoutineHost, InputHost, Outputs).
class HatchPlus : public Component, private Actuator, private RoutineHost, private InputHost, private Outputs {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  void set_light(light::LightState *light) { light_ = light; }
  void set_media_player(media_player::MediaPlayer *player) { player_ = player; }
  void set_hold_ms(uint32_t ms) { input_.set_hold_ms(ms); }
  // The original firmware's way with the buttons and the sound (see input.h and light_sound.h): taps on the top are
  // counted and start half a second after the last one, volume and brightness buttons move 1 % and ramp while held,
  // a sound fades out and in for a time that depends on the volume, a locked top shows " Loc" and the night-light
  // button is not locked.
  void set_stock_interaction(bool on) {
    stock_ = on;
    input_.set_stock(on);
    light_sound_.set_stock(on);
  }
  // How long after the last tap on the top the favourite starts (0: at once, as without stock interaction).
  void set_tap_start_ms(uint32_t ms) { input_.set_tap_start_ms(ms); }
  // How long a volume or brightness button is held before it starts to repeat. 0: as long as a hold (hold_ms).
  void set_repeat_delay_ms(uint32_t ms) { input_.set_repeat_delay_ms(ms); }
  // The brightness the night-light button's own light starts with (white), until one is saved on the device.
  void set_night_light_brightness(float brightness) { night_default_ = brightness; }
  // The light as it is now becomes what the night-light button turns on. False when the light is off.
  bool capture_night_light();
  // The same, given as values (each 0..1; no colour at all means white alone): for an app that sets the button's light
  // without lighting the Hatch. If the button's light is on, it changes at once.
  bool set_night_light(float red, float green, float blue, float white, float brightness);
  // What the button turns on, as "red,green,blue,white,brightness" (the first four 0..255, the last in per cent).
  std::string night_light_text() const;
  // What a tap on the night-light button does (see LightSound::night_button()), for Home Assistant.
  void night_light_toggle() {
    touched_ = true;
    scheduler_.hand_at_start();
    light_sound_.night_button();
  }
  void set_multi_click_ms(uint32_t ms) { input_.set_multi_click_ms(ms); }
  // The loudest the volume can be set (0.1 to 1), as the player has it: the buttons stop there and show that.
  void set_volume_limit(float limit) { light_sound_.set_volume_limit(limit); }
  void set_allow_when_locked(bool allow) { input_.set_allow_when_locked(allow); }
  void set_child_lock(bool locked);
  bool get_child_lock() const { return input_.locked(); }
  bool manual_child_lock() const { return manual_child_lock_; }
  const LocalSettings &local_settings() const { return local_settings_; }
  bool set_local_settings(const LocalSettings &settings);
  // Day 0 indicates a clock that has not synchronized yet.
  bool refresh_local_settings(int day, int minute);
  bool clock_policy_visible() const { return clock_policy_visible_; }
  void request_clock_refresh() { clock_policy_dirty_ = true; }
  void add_button(const std::string &name, const std::string &tap, const std::string &hold) {
    input_.add_button(name, tap, hold);
  }
  void add_button_trigger(Trigger<std::string, std::string> *trigger) { triggers_.push_back(trigger); }
  void set_stock_sound(select::Select *value) { stock_sound_ = value; }
  void set_loop_switch(switch_::Switch *value) { loop_switch_ = value; }
  void set_clock_switch(switch_::Switch *value) { clock_switch_ = value; }
  void set_clock_light(light::LightState *value) { clock_light_ = value; }
  // Optional. While this switch is on, the clock is kept as bright as the night light.
  void set_clock_follow_switch(switch_::Switch *value) { clock_follow_ = value; }
  // Optional. The night light's rainbow switch, for a light that has only that: a favourite then remembers whether
  // the rainbow was playing, and puts it back (or ends it) when it is applied, on the Hatch itself.
  void set_rainbow_switch(switch_::Switch *value) { rainbow_ = value; }
  // Optional. The night light itself (components/hatch_night_light), which plays the effects (none, the rainbow, a
  // candle, the ocean, breathing, with the sound): a favourite then remembers which was playing and starts it again. The effect is
  // read from the light and given to it as its number; the light's "Light Effect" select and "Rainbow" switch show
  // the same thing and are not needed here.
  void set_night_light(hatch_night_light::HatchNightLight *value) { night_light_ = value; }
  // The effect the night light is playing now (EFFECT_...), and whether this build can play each of them.
  uint8_t light_effect() const;
  bool can_light_effect(uint8_t effect) const { return effect == EFFECT_NONE || (night_light_ != nullptr ? effect < LIGHT_EFFECT_COUNT : effect == EFFECT_RAINBOW && rainbow_ != nullptr); }
  // Starts it (the light must have its colour first), or ends whatever plays with EFFECT_NONE.
  void set_light_effect(uint8_t effect);
  // Optional. After a restart that was not a power cut, go back to the light and the card sound that were on (see
  // ResumeRecord). `uri` says what is playing now ("" when nothing that can be started again).
  void set_resume_uri(std::function<std::string()> &&uri) { resume_uri_ = std::move(uri); }
  // What that says is playing now ("" without it): for a page that has no card source to ask (hatch_web).
  std::string playing_sound_uri() const { return resume_uri_ ? resume_uri_() : std::string(); }
  // Where the note is kept. On the device this is set in setup(); a test gives its own.
  void set_resume_store(ResumeRecord *store) { resume_ = store; }
  void set_routine_resume_store(RoutineResume *store) { routine_resume_ = store; }
  void set_minute_mark_store(MinuteMark *store) { scheduler_.set_minute_mark_store(store); }
  void set_note_time_store(NoteTime *store) { note_time_ = store; }
  void set_schedule_note_store(ScheduleNote *store) { scheduler_.set_schedule_note_store(store); }
  void set_decision_store(DecisionNote *store) { scheduler_.set_decision_store(store); }
  void set_run_note_store(RunNote *store) { scheduler_.set_run_store(store); }
  // What was decided about a schedule since the last call (decisions.h), oldest first, one line a call. False
  // when there is nothing new. After a restart the last line from before it is given once more.
  bool next_schedule_decision(std::string &text);
  // The wall clock, in milliseconds since 1970 (below WALL_CLOCK_VALID_MS while it is not known). On the device the
  // system clock, which the time components set; a test gives its own.
  void set_wall_clock(std::function<uint64_t()> &&wall) { wall_clock_ = std::move(wall); }
  // Called before the local clock is read here (clock_now(), clock_tick()): whoever owns the timezone puts it right
  // first, should something else have set another since (see hatch_web's zone_watch()). settle_clock() is the same
  // for a reader outside (a configuration's lambda that reads a time component itself).
  void set_before_clock(std::function<void()> &&before) { before_clock_ = std::move(before); }
  void settle_clock() const {
    if (before_clock_) before_clock_();
  }
  // The timezone was changed: see Scheduler::clock_moved().
  void clock_moved() {
    scheduler_.clock_moved();
    note_("the Hatch", "Timezone changed");
  }
  // The minute ticks wait for this after a start: until what was on has been gone back to (see resume_loop_()), a
  // tick could start the schedule of the minute the restart fell in a second time, from its start. And while the
  // clock is only kept (see clock_kept()) they wait a little for a time source: the minutes that pass meanwhile are
  // gone through at the first tick like any minutes a restart covered, each schedule once.
  bool ticks_ready() const { return (resume_ == nullptr || resume_decided_) && !waiting_for_source_(); }
  // The clock has been set since this start: by Home Assistant or the internet (the time components' on_time_sync;
  // for the internet's see internet_time_arrived()), or by hand from the unit's page. Until the clock is set or
  // kept (clock_kept()), the schedules, the clock on the display and the wall clock wait.
  void mark_clock_set() {
    const bool before = clock_confirmed_;
    clock_set_ = clock_confirmed_ = true;
    if (!before) note_("the Hatch", "Clock set");
  }
  // The clock was kept through the restart (see time_anchor.h): it reads the time the Hatch itself carried over, to
  // a fraction of a second, but no time source has said so since this start. It is used at once for the display,
  // "Recent" and the length of the restart; what could not be taken back if it were wrong waits for a time source:
  // the minute ticks for KEPT_CLOCK_WAIT_MS, and a restart length that would end what is on or is longer than a
  // restart takes until a source confirms it (see correct_restart_gap_()). On the device the start calls this; a
  // test says so.
  void clock_kept() {
    if (clock_set_) return;
    clock_set_ = true;
    note_("the Hatch", "Clock kept through the restart");
  }
  // Set by a time source (or by hand) since this start, not only kept.
  bool clock_confirmed() const { return clock_confirmed_; }
  static constexpr uint32_t KEPT_CLOCK_WAIT_MS = 40000;
  // By a kept clock a restart is believed to have taken this long at most (the anchor is no older: time_anchor.h),
  // and a time source's word moves the end only when it differs by this much.
  static constexpr uint32_t KEPT_GAP_MAX_MS = TIME_ANCHOR_MAX_GAP_MS, KEPT_GAP_TOLERANCE_MS = 1000;
  // "Recent" (see RecentEvent), newest first. `by`: who asks for what follows (the unit's page says "the page");
  // what nobody names was asked for through Home Assistant, "an app".
  std::vector<RecentEvent> recent() const;
  void next_change_by(const char *who) { who_ = who; }
  // A request from an app or the Hatch's page is being answered: the sounds it starts or stops by hand fade quickly
  // (LightSound::set_quick). Set for the request's length and cleared after it.
  void set_by_hand(bool on) { light_sound_.set_quick(on); }
  // The same for one call from Home Assistant's own actions: `auto by = id(hatch_controller).by_hand();`.
  struct ByHand {
    HatchPlus &hatch;
    bool before;
    ~ByHand() { hatch.light_sound_.set_quick(before); }
  };
  ByHand by_hand() {
    const bool before = light_sound_.quick();
    light_sound_.set_quick(true);
    return ByHand{*this, before};
  }
  // A line for "Recent" from outside the controller (the firmware's updates).
  void note(const char *who, const char *what) override { note_(who != nullptr ? who : who_now_(), "%s", what); }
  // The options as earlier builds' records hold them (see older_records_of): the same values as the book's.
  const ScheduleFades &schedule_fades() const { return stores_.older().fades; }
  bool clock_set() const { return clock_set_; }
  void set_resume_position(std::function<int32_t()> &&position) { resume_position_ = std::move(position); }
  // An orderly restart (an update, the Restart button): the note also goes to flash, for a program that keeps it
  // in another place (see ResumeCarry). On the device the start finds out by itself whether the restart was one; a
  // test says so.
  void on_shutdown() override;
  void set_orderly_restart(bool orderly) { orderly_restart_ = orderly; }
  void set_power_lost(bool lost) { power_lost_ = lost; }
  void set_resume_seek(std::function<bool(uint32_t)> &&seek) { resume_seek_ = std::move(seek); }
  void set_text(text::Text *value) { text_ = value; }
  void set_display(hatch_display::HatchDisplay *value) { display_ = value; }
  bool store_preset(int index, const std::string &name);
  bool apply_preset(int index);
  bool configure_favorite(int index, const std::string &uri, bool repeat);
  bool capture(int index);
  bool save_current() { return capture(store_.selected); }
  bool play(int index);
  bool next();
  bool previous();
  bool erase(int index);
  int current_favorite() const { return store_.selected; }
  // On-device schedules and the size of the touch ring (see schedules.h). A schedule is one record, and this stores
  // one: all of it is checked, and it is written once, with everything else the book holds. False, and nothing
  // changed, for an entry that is not there, a record that is not used (clear_schedule() takes one out) or a value
  // out of range. Nothing is done on the side: the schedule is paused exactly when the record says so, and its
  // options are the record's.
  bool put_schedule(int index, const Schedule &schedule) { return scheduler_.put_schedule(index, schedule); }
  // The setters from before the record was one, for the apps and automations that call them. Each reads the entry,
  // changes its own fields and stores it with put_schedule().
  // - set_schedule: an entry that holds a schedule keeps what this call does not name (paused or not, the starts
  //   to leave out, "once", the slow light and sound, the sunrise), also at other days or another time; an empty
  //   entry gets a schedule without options that is not paused. Nothing here ever takes a pause off.
  // - the others need a schedule in the entry (false without one): the slow light at either end (minutes, 0-60),
  //   the slow sound (0-60) and "once", the starts to leave out (0-60), the colours of a sunrise, paused or not.
  bool set_schedule(int index, int days, int hour, int minute, int slot, int minutes) {
    return scheduler_.set_schedule(index, days, hour, minute, slot, minutes);
  }
  bool set_schedule_fades(int index, int in_minutes, int out_minutes) { return scheduler_.set_schedule_fades(index, in_minutes, out_minutes); }
  bool set_schedule_options(int index, int sound_in_minutes, bool once) { return scheduler_.set_schedule_options(index, sound_in_minutes, once); }
  bool set_schedule_skip(int index, int times) { return scheduler_.set_schedule_skip(index, times); }
  bool set_schedule_sunrise(int index, bool sunrise) { return scheduler_.set_schedule_sunrise(index, sunrise); }
  bool set_schedule_paused(int index, bool paused) { return scheduler_.set_schedule_paused(index, paused); }
  bool schedule_sunrise(int index) const { return valid_schedule_index(index) && schedules_.entries[index].sunrise != 0; }
  // A schedule as a wake-up alarm that the top snoozes (Home Assistant's action schedule_alarm). Three things in
  // the plan of the schedule's favourite are set, and nothing else in it is touched: wake_alarm, snooze_minutes
  // (0-60; 0: no snooze), and what a tap on the top does in each step where it either snoozed or did what a tap
  // always does (it snoozes there with a snooze, and does the usual without one). A plan made on the Hatch's own
  // page keeps its further steps, its Child Lock, its "wait while something plays" and the steps whose tap goes on
  // to the next step or does nothing. A favourite without a plan gets one of a single step that stays on. Unlike
  // the options above this is not part of the schedule's record (see schedules.h for why): it is the plan's, the
  // page stores it there too, and the plan is kept with the favourite: storing the favourite anew
  // (favorite_configure, store_preset, favorite_erase) takes it off, so it is sent after schedule_set like the
  // others. False: no schedule in that entry, minutes out of range, or a favourite that cannot have a plan (a
  // named preset).
  bool set_schedule_alarm(int index, bool wake_alarm, int snooze_minutes);
  const ScheduleExtras &schedule_extras() const { return stores_.older().extras; }
  int schedule_fade_in(int index) const { return valid_schedule_index(index) ? schedules_.entries[index].fade_in : 0; }
  // "Bedtime now": the schedule that would start next (within the next six hours) is started now, and ends when
  // it would have ended anyway, so whatever follows it still follows. Its own minute then does not start it again.
  // False when the clock is not known or nothing is due in that time.
  bool start_next_schedule() { return scheduler_.start_next_schedule(); }
  // The schedule that starts next (Scheduler::next_start()): its entry and the moment, in ms since 1970. False:
  // there is none, or the time is not known.
  bool next_schedule(int &index, uint64_t &at_ms);
  // That start is left out, once more than it already is. False: there is none.
  bool skip_next_schedule();
  // "A little longer": the end that is coming (a schedule's, a favourite's own length, a timer) is put off by so
  // many minutes; or, when everything is off, the favourite that was last on comes back for that long. False when
  // something is on that has no end.
  bool more_time(int minutes);
  int schedule_fade_out(int index) const { return valid_schedule_index(index) ? schedules_.entries[index].fade_out : 0; }
  bool clear_schedule(int index) { return scheduler_.clear_schedule(index); }
  bool set_ring_count(int count);
  int ring_count() const { return schedules_.ring_count; }
  int schedule_count() const;
  // Called once a minute with the local time while the clock is valid. day_of_week: 1 = Sunday ... 7 = Saturday.
  void minute_tick(int day_of_week, int hour, int minute, uint32_t local_date = 0);
  // The clock the schedules run by. On the device a time component (set_time()); a test gives its own readings.
  void set_clock_source(std::function<ClockReading()> &&source) { clock_source_ = std::move(source); }
  template<typename Clock> void set_time(Clock *clock) {
    set_clock_source([clock]() {
      const auto t = clock->now();
      ClockReading now;
      now.valid = t.is_valid();
      now.day_of_week = t.day_of_week;
      now.hour = t.hour;
      now.minute = t.minute;
      now.local_date = t.year * 512u + t.day_of_year;
      return now;
    });
    set_local_minute_at([clock](uint64_t wall_ms) {
      const auto t = decltype(clock->now())::from_epoch_local(static_cast<time_t>(wall_ms / 1000u));
      return t.is_valid() ? static_cast<int>(t.hour) * 60 + static_cast<int>(t.minute) : -1;
    });
  }
  // The local minute of the day at a moment of the wall clock (milliseconds since 1970; -1: not known): how the
  // schedules tell the minutes before a change of the clock (summer time) from those after it.
  void set_local_minute_at(std::function<int(uint64_t)> &&at) { local_minute_at_ = std::move(at); }
  // The clock as the schedules may use it: not valid until it has been set since this start (see mark_clock_set()).
  ClockReading clock_now() const;
  // Once a second (the configuration's 1 s interval). The schedules look at a minute once each time the minute
  // changes (not on a timer of the time component's: after the clock is set back that fires nothing until the clock
  // has caught up again, which would miss schedules for minutes after a restart); what a minute skipped or seen twice
  // means is minute_tick()'s to say. The local settings follow the clock, and what Home Assistant shows of the
  // schedules is published where it changed (see set_favorite_sensor() and the others). True when the clock on the
  // display is to be drawn again: the minute changed, or whether the clock shows did.
  bool clock_tick();
  // Where clock_tick() publishes, each only when it changed: the selected favourite (-1: none), the step of the
  // routine that is on (-1: none), the minutes a snooze would give the alarm that is on (0: nothing to snooze), the
  // whole minutes until a snoozed alarm is back (0: none is snoozed), and
  // the decisions about schedules (decisions.h), one line a tick.
  template<typename Sensor> void set_favorite_sensor(Sensor *sensor) { publish_favorite_ = [sensor](int value) { sensor->publish_state(value); }; }
  template<typename Sensor> void set_routine_step_sensor(Sensor *sensor) { publish_step_ = [sensor](int value) { sensor->publish_state(value); }; }
  template<typename Sensor> void set_snooze_sensor(Sensor *sensor) { publish_snooze_ = [sensor](int value) { sensor->publish_state(value); }; }
  template<typename Sensor> void set_snoozed_sensor(Sensor *sensor) { publish_snoozed_ = [sensor](int value) { sensor->publish_state(value); }; }
  template<typename Sensor> void set_decision_sensor(Sensor *sensor) { publish_decision_ = [sensor](const std::string &line) { sensor->publish_state(line); }; }
  // Told as moments ("2026-12-11T12:00:00+00:00"; nothing: there is none): when the next schedule starts, with the
  // name of what it starts, and when what is on now turns off (a schedule's length, a favourite's own, a timer).
  template<typename Sensor> void set_next_schedule_sensor(Sensor *sensor) { publish_next_ = [sensor](const std::string &text) { sensor->publish_state(text); }; }
  template<typename Sensor> void set_next_schedule_name_sensor(Sensor *sensor) { publish_next_name_ = [sensor](const std::string &text) { sensor->publish_state(text); }; }
  template<typename Sensor> void set_turns_off_sensor(Sensor *sensor) { publish_turns_off_ = [sensor](const std::string &text) { sensor->publish_state(text); }; }
  void stop();
  void button_event(const std::string &name, bool pressed) { input_.button_event(name, pressed); }
  // The clock for one favourite: while that favourite is on, the clock is held at `brightness` (the clock light's
  // own 0-1) instead of being as bright as the night light. 0 or less: the favourite leaves the clock to the Hatch.
  bool set_favorite_clock(int index, float brightness);
  // What an editor calls a favourite (the Hatch's own page lists it by this). On the touch ring it is a label
  // only: a tap still shows the favourite's place there (see favorite_label_).
  bool set_favorite_name(int index, const std::string &name);
  // A length of the favourite's own: everything off so many minutes after it is started by hand (a tap, an app),
  // counted on the Hatch as a schedule's length is (0: it stays on; see length_code for what is kept). A schedule
  // that starts the favourite uses the schedule's length when it has one, and this one when it has none. False for a favourite with a plan: it ends as the plan says.
  bool set_favorite_timer(int index, int minutes);
  // The same hold, now, for a routine that Home Assistant runs step by step. 0 or less lets the clock go again.
  void hold_clock(float brightness);
  bool clock_held() const { return clock_held_; }
  // The volume the sound is set to: during a fade in or out, where it is heading, not where the ramp is now.
  float volume_setting() const { return light_sound_.volume_heading(); }
  // For an editor that works on a copy of the favourites and schedules (the web page the Hatch serves; see
  // ring_model.h). replace_stores() puts both back at once: false, and nothing changed, when either is not valid.
  const FavoriteStore &favorite_store() const { return store_; }
  const ScheduleBook &schedule_store() const { return schedules_; }
  // Changes with every write of the favourites or the schedule book (see RevisionSeed), and is never 0. The first
  // call after a start is what counts that start (one small write): a Hatch nobody reads writes nothing for it.
  uint32_t stores_revision() { return stores_.revision(); }
  bool replace_stores(const FavoriteStore &favorites, const ScheduleBook &schedules);
  bool load_routine(const Favorite &favorite, RoutinePlan &plan);
  bool replace_routine(FavoriteStore &favorites, const ScheduleBook &schedules, int slot, const RoutinePlan &plan);
  bool next_routine_step() { return runner_.next_step(); }
  // How long a tap snoozes the wake alarm that is on (0: nothing to snooze). The alarm is the one of the schedule
  // that started it, for as long as it is on: also one that ran "once" and has paused itself since.
  uint8_t snooze_minutes() const { return scheduler_.snooze_minutes(); }
  // The whole minutes until the snoozed alarm is back, rounded up (0: none is snoozed).
  uint8_t snoozed_minutes() const { return scheduler_.snoozed_minutes_left(); }
  // Everything off, and the alarm back after snooze_minutes() as the alarm it was: the same step of its plan, its
  // light and its sound as they are set (no slow start a second time), its own end where it was.
  bool snooze_schedule() { return scheduler_.snooze(); }
  int routine_step() const { return runner_.step(); }
  int routine_slot() const { return runner_.slot(); }
  // A sound started from an app, with the fade a favourite gets: `uri` is a card file or a web address. One that is
  // already playing is not started again; only its volume moves.
  bool play_sound(const std::string &uri, float volume, bool repeat);
  // The sound fades out and stops; the light stays.
  void stop_sound();
  // Everything off after so many minutes, as at the end of a schedule's length (0: not any more). A tap on the
  // top, another favourite or a stop cancels it.
  void off_after(uint32_t minutes) { scheduler_.off_after(minutes); }
  uint32_t off_in_ms() const { return scheduler_.off_in_ms(); }
  // The Scheduler, to read (what is on, what is winding down).
  const Scheduler &scheduler() const { return scheduler_; }
 protected:
  // What is kept in flash, and how (stores.h). The three below are what is in use, to read: every change goes
  // through `stores_`.
  Stores stores_;
  const FavoriteStore &store_{stores_.favorites()};
  const ScheduleBook &schedules_{stores_.book()};
  const NightLightStore &night_{stores_.night_light()};
  // When things start and end (scheduler.h), and what it asks of the Hatch.
  Scheduler scheduler_{*this, schedules_, store_};
  uint32_t now_ms() const override;
  uint64_t wall_clock() const override;
  bool clock_firm() const override;
  uint32_t started_ms() const override;
  bool settled() const override;
  bool may_catch_up() const override;
  bool on_by_hand() const override;
  uint8_t utc_offset_at(uint64_t wall_ms) const override;
  void minute_begins(uint32_t local_date, int minute_of_day) override;
  bool apply_favorite(int slot, const StartHow &how) override;
  void stop(const char *who) override;
  bool anything_on() const override;
  bool alarms_enabled() const override;
  bool plan_of(const Favorite &favorite, RoutinePlan &plan) override;
  PlanNow plan_now() const override;
  LightNow light_now() const override;
  void fade_light(const LightSnapshot &to, uint32_t ms) override;
  void set_light(const LightSnapshot &to, uint32_t ms) override;
  void fade_light_off(uint32_t ms) override;
  void light_at_once() override;
  bool store_schedules(const ScheduleBook &next) override;
  std::string favorite_label(int slot) override;
  void show(const char *text) override;
  void keep_cut_note(const CutNote &note) override;
  ESPPreferenceObject cut_note_preference_;
  // The last decision about a schedule in flash (see DecisionNote), and what was last handed to it.
  ESPPreferenceObject decision_keep_preference_;
  DecisionNote kept_decision_{};
  bool keep_decision_();  // true: a new line was handed to flash
  // The note waits for a moment when no sound is fading (save_loop_()): a write to flash holds the main loop, and
  // with it the fade, for a moment that can be heard.
  CutNote cut_note_waiting_{};
  bool cut_note_dirty_{false};
  void write_cut_note_();
  // The passes of loop() that are not a part's own: the flash writes that wait, the stock sound's address.
  void save_loop_();
  void select_sound_loop_();
  // Writes the favourites (stores.h: write_favorites), and says so in the log when that fails.
  bool persist_();
  bool presets_ready_() const;
  bool scene_controls_ready_() const;
  void show_scene_feedback_(const std::string &message);
  void snapshot_light_(Favorite &favorite) const;
  std::string favorite_label_(int index) const;
  void select_(int index);
  // What every way of starting a favourite does first: whatever ran before it (a routine, a snooze, music handed
  // over to, and unless a schedule is the one starting it, a slow sound, an end that was coming and a wind-down) is over.
  void begin_favorite_(int index);
  void show_favorite_(const Favorite &favorite, int index);
  // play() and apply_preset() (hatch_plus_routine.cpp). `noted`: the start is written to "Recent".
  bool start_favorite_(int index, bool noted);
  void start_favorite_sound_(int index, bool preset);
  bool playing_() const { return player_->state == media_player::MEDIA_PLAYER_STATE_PLAYING; }
  light::LightState *light_{nullptr};
  media_player::MediaPlayer *player_{nullptr};
  select::Select *stock_sound_{nullptr};
  switch_::Switch *loop_switch_{nullptr}, *clock_switch_{nullptr}, *clock_follow_{nullptr}, *rainbow_{nullptr};
  hatch_night_light::HatchNightLight *night_light_{nullptr};
  void follow_clock_();
  void show_off_();
  // The original's interaction (what the clock shows for a favourite goes by it; Input and LightSound have theirs).
  bool stock_{false};
  bool routine_on_() const;
  // A clock level of a favourite's own (see hatch_plus_light.cpp).
  void hold_clock_(float brightness);
  void release_clock_();
  void apply_clock_(const Favorite &favorite);
  bool clock_held_{false};
  uint8_t clock_held_step_{0};
  float clock_own_{0.0f};
  uint32_t clock_idle_since_{0};
  static constexpr uint32_t CLOCK_RELEASE_MS = 3000;
  // Which sound the stock selector was last asked for by the controller, and the address the player then showed
  // for it. The selector keeps its last option while other things play, so its state alone does not say what is
  // playing; the address does.
  void note_select_sound_(const char *sound);
  bool select_sound_playing_(const char *sound) const;
  std::string sel_sound_, sel_uri_, sel_before_;
  bool sel_pending_{false};
  uint32_t sel_at_{0};
  // The night-light button's own light (action "night_light"; LightSound switches it).
  float night_default_{0.55f};
  // Its brightness was changed with the brightness buttons, and is written a little later (save_loop_()).
  bool night_dirty_{false};
  uint32_t night_changed_at_{0};
  void keep_night_brightness_(float brightness);
  // Going back to what was on after a restart.
  void resume_loop_();
  void note_resume_();
  void apply_resume_(const ResumeRecord &record);
  void note_routine_(const ResumeRecord &record);
  void restore_routine_(const ResumeRecord &record);
  void carry_in_();
  ESPPreferenceObject carry_preference_;
  // The minute mark's copy in flash across an orderly restart (see MinuteMark; the Scheduler has the mark).
  ESPPreferenceObject minute_carry_preference_;
  bool orderly_restart_{true};
  ResumeRecord *resume_{nullptr};
  // See NoteTime. After the note has been gone back to, until the wall clock is known: what to put right then.
  NoteTime *note_time_{nullptr};
  ESPPreferenceObject note_time_carry_preference_;
  // The schedule note's copy in flash across an orderly restart (see ScheduleNote; the Scheduler has the note).
  ESPPreferenceObject schedule_note_carry_preference_;
  // The run note's copy in flash across an orderly restart (see RunNote; the Scheduler has the note).
  ESPPreferenceObject run_note_carry_preference_;
  bool early_hold_tried_{false};
  std::function<uint64_t()> wall_clock_;
  std::function<void()> before_clock_;
  std::function<int(uint64_t)> local_minute_at_;
  // What is on was last started by a person (a favourite, a sound), not by a schedule; not known after a restart.
  bool started_by_hand_{false};
  uint64_t wall_ms_() const;
  void correct_restart_gap_();
  bool gap_pending_{false};
  // The length of the restart was taken from a clock that was only kept: looked at once more when a time source has
  // set the clock, and the end moved by the difference (`gap_applied_`: what was taken off so far).
  bool gap_recheck_{false}, gap_doubt_logged_{false};
  uint32_t gap_applied_{0};
  // Known (set or kept), and set by a time source since this start.
  bool clock_set_{false}, clock_confirmed_{false};
  bool waiting_for_source_() const;
  bool kept_clock_behind_(uint32_t local_date, int minute_of_day) const;
  // The anchor of the time through a restart (time_anchor.h): taken at the start, written about once a second
  // while the clock is known. Nothing off the device.
  void take_kept_clock_();
  void keep_clock_(bool now);
  uint32_t anchor_kept_at_{0}, kept_hops_{0};
  RecentLog recent_;
  const char *who_{nullptr};
  void note_(const char *who, const char *fmt, ...);
  const char *who_now_() const { return who_ != nullptr ? who_ : "an app"; }
  std::string favorite_label_for_(int index) const;
  uint64_t gap_noted_wall_{0};
  uint32_t gap_restored_at_{0}, gap_step_started_{0};
  int gap_routine_slot_{-1}, gap_routine_step_{-1};
  // The note had no time of its own (written by an earlier build): the gap is judged from the minute mark instead,
  // at the first minute after the start (see MARK_GUESS_INTO_MINUTE_MS).
  bool gap_by_mark_{false};
  MinuteMark gap_mark_{};
  void apply_gap_(int32_t gap);
  RoutineResume *routine_resume_{nullptr};
  std::function<std::string()> resume_uri_;
  std::function<int32_t()> resume_position_;
  std::function<bool(uint32_t)> resume_seek_;
  // What the player says is playing, for the checks made on every pass of the main loop: asked for at most a few
  // times a second, and again at once when the player starts or stops or the controller changes the sound (the
  // answer is a string made anew on every call).
  const std::string &playing_uri_();
  std::string playing_uri_cache_;
  Since playing_uri_read_{};
  bool playing_uri_was_playing_{false};
  static constexpr uint32_t PLAYING_URI_POLL_MS = 250;
  bool resume_decided_{false}, touched_{false};
  uint8_t resume_attempts_{0};
  uint32_t started_at_{0}, resume_noted_at_{0}, resumed_at_{0};
  // The decision waits until the card, the player and the light are up; the note is refreshed every second; a
  // resume counts as having worked once the Hatch has run a minute after it.
  static constexpr uint32_t RESUME_DELAY_MS = 6000, RESUME_NOTE_MS = 1000, RESUME_SETTLED_MS = 60000;
  light::LightState *clock_light_{nullptr};
  text::Text *text_{nullptr};
  hatch_display::HatchDisplay *display_{nullptr};
  // `next` is about to become the schedules in use: what the Hatch remembers about an entry's days (it ran today,
  // it was started ahead of its time) is for the schedule that was there, and goes when other days or another
  // time come.
  void adopt_schedules_(const ScheduleBook &next);
  // Checks, writes (nothing where nothing changed) and adopts.
  bool commit_schedules_(const ScheduleBook &next);
  // Copies for earlier builds that a write left behind are tried again now and then (save_loop_()).
  uint32_t copies_tried_at_{0};
  static constexpr uint32_t COPIES_RETRY_MS = 60000;
  // The clock's tick (see clock_tick()).
  std::function<ClockReading()> clock_source_;
  int ticked_minute_{-1};
  std::function<void(int)> publish_favorite_, publish_step_, publish_snooze_, publish_snoozed_;
  std::function<void(const std::string &)> publish_decision_;
  std::function<void(const std::string &)> publish_next_, publish_next_name_, publish_turns_off_;
  void publish_moments_();
  bool moments_published_{false};
  uint8_t moments_tick_{0};
  std::string sent_next_, sent_next_name_;
  uint64_t sent_turns_off_{0};  // seconds since 1970; 0: none told
  bool published_{false};
  int sent_favorite_{0}, sent_step_{0}, sent_snooze_{0}, sent_snoozed_{0};
  void publish_changes_();
  // After a power cut the Scheduler starts the schedule that should be running again. On the device the start finds
  // out by itself whether the power was lost; a test says so.
  bool power_lost_{false}, resume_applied_{false}, resume_given_up_{false};
  // Music from elsewhere (Music Assistant, Spotify: a stream the card source does not play) over a routine or a
  // schedule's sound: when it stops and the routine or schedule is still on, its own sound comes back.
  bool handed_over_{false};
  Since handback_quiet_since_{};
  void handback_loop_();
  // While play() runs for an alarm coming back from a snooze: the step of the plan it starts at (see StartHow).
  int start_step_{0};
  // The plan of the favourite that is on, while it runs (routine_runner.h), and what it asks of the Hatch.
  RoutineRunner runner_{*this};
  void cancel_routine_() { runner_.cancel(); }
  uint32_t routine_now_ms() const override;
  bool routine_sound_playing() const override { return playing_(); }
  bool routine_player_idle() const override { return player_->state == media_player::MEDIA_PLAYER_STATE_IDLE; }
  bool routine_fade_idle() const override { return light_sound_.fade_idle(); }
  bool routine_fading_out() const override { return light_sound_.fading_out(); }
  bool routine_knows_playing() const override { return static_cast<bool>(resume_uri_); }
  const std::string &routine_playing_uri() override { return playing_uri_(); }
  bool routine_light_on() const override;
  void routine_show_step(const Favorite &step, bool first, uint32_t fade_ms) override;
  void routine_start_sound(float volume, const std::string &uri, bool repeat, bool opening) override;
  void routine_changed(bool ended) override;
  bool routine_seek(uint32_t position_ms) override { return resume_seek_(position_ms); }
  void routine_tone_instead() override;
  void routine_own_end() override { scheduler_.own_end(); }
  void routine_run_over() override { scheduler_.end_active(); }
  void routine_everything_off() override { stop(); }
  bool routine_snooze() override { return snooze_schedule(); }
  // While play() runs for a schedule (its start, a late start, an alarm back from a snooze).
  bool applying_schedule_{false};
  // The buttons and the top (input.h), and what their presses ask of the Hatch.
  Input input_{*this, store_, schedules_};
  uint32_t input_now_ms() const override;
  bool input_anything_on() const override { return routine_on_(); }
  bool input_alarm_snoozed() const override { return scheduler_.snoozed(); }
  bool input_scenes_ready() const override { return scene_controls_ready_(); }
  std::string input_label(int slot) const override { return favorite_label_(slot); }
  const char *input_by(const char *who) override;
  void input_by_hand() override;
  bool input_plan_tap() override { return runner_.tap(); }
  bool input_play(int slot) override { return play(slot); }
  bool input_command(const std::string &action) override;
  void input_step(const std::string &action, int steps) override;
  void input_gesture(const std::string &button, const std::string &gesture) override;
  void input_show(const std::string &text) override { show_scene_feedback_(text); }
  void input_overlay(const std::string &text) override;
  void input_clear_overlay() override;
  bool input_erase(int slot) override { return erase(slot); }
  bool input_save_scene(int slot) override { return store_preset(slot, ""); }
  void input_set_ring_count(int count) override { set_ring_count(count); }
  std::vector<Trigger<std::string, std::string> *> triggers_;
  // The light and the sound as they are set (light_sound.h), and the lamp and the player it sets them on.
  LightSound light_sound_{*this, night_};
  uint32_t out_now_ms() const override;
  bool out_playing() const override { return playing_(); }
  bool out_muted() const override { return player_->is_muted(); }
  float out_volume() const override { return player_->volume; }
  void out_set_volume(float volume) override { player_->make_call().set_volume(volume).perform(); }
  void out_repeat(bool repeat) override;
  void out_play(const std::string &uri) override;
  void out_stop_sound() override;
  void out_volume_step(bool up) override;
  void out_sound_changing() override { playing_uri_read_.clear(); }
  bool out_light_on() const override { return light_->remote_values.is_on(); }
  LightSnapshot out_light() const override { return LightSnapshot::of(light_->remote_values); }
  void out_light_to(bool on, const LightSnapshot &to, uint32_t ms, bool end_effect) override;
  void out_light_off() override;
  void out_brightness(float brightness, uint32_t ms) override;
  void out_light_level(bool on, float brightness) override;
  uint8_t out_effect() const override { return light_effect(); }
  void out_set_effect(uint8_t effect) override { set_light_effect(effect); }
  void out_light_taken() override { scheduler_.light_taken(); }
  void out_sunrise_goal(LightSnapshot &light) override { scheduler_.sunrise_goal(light); }
  bool manual_child_lock_{false}, clock_policy_visible_{true}, clock_policy_dirty_{false};
  LocalSettings local_settings_{};
  ESPPreferenceObject local_settings_preference_;
  int local_day_{0}, local_minute_{0};
  static constexpr uint32_t LIGHT_FADE_MS = LightSound::LIGHT_FADE_MS;
  // Writing the selection to flash blocks for a moment, so it waits until the tap has been shown and heard.
  static constexpr uint32_t SELECTION_SAVE_DELAY_MS = 2000;
  uint32_t selection_changed_at_{0};
};
// For the internet time component's on_time_sync: true when the internet's time has really arrived since the last
// call. That component also reports "synchronized" once at its first pass after every start, whenever the clock
// merely reads a time that could be right, which a clock kept through a restart always does.
bool internet_time_arrived();
class ButtonTrigger : public Trigger<std::string, std::string> {
 public:
  explicit ButtonTrigger(HatchPlus *parent) { parent->add_button_trigger(this); }
};
}  // namespace esphome::hatch_plus
