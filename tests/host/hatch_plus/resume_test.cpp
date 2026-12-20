// After a restart that was not a power cut the Hatch goes back to the light and the card sound that were on; and
// two small things the original shows on the clock (" OFF" when it is held off, the brightness while it changes).
#include "hatch_plus.h"
#include <cassert>
#include <cmath>
#include <cstring>
using namespace esphome;
using namespace esphome::hatch_plus;
static bool near(float a, float b) { return std::fabs(a - b) < 0.0005f; }
static ResumeRecord note;   // stands in for the memory that survives a restart
static bool orderly = true; // the restart before this start was asked for (an update, the Restart button)
struct Rig {
  light::LightState light, clock;
  media_player::MediaPlayer player;
  select::Select stock;
  switch_::Switch repeat, show_clock, rainbow;
  text::Text text;
  hatch_display::HatchDisplay display;
  HatchPlus controller;
  int rainbow_ons{0}, light_calls_at_rainbow{-1};
  explicit Rig(bool with_resume = true) {
    controller.set_light(&light); controller.set_media_player(&player);
    controller.set_stock_sound(&stock); controller.set_loop_switch(&repeat);
    controller.set_clock_switch(&show_clock); controller.set_clock_light(&clock);
    controller.set_text(&text); controller.set_display(&display); controller.set_rainbow_switch(&rainbow);
    repeat.state = true;
    repeat.on_control = [&](bool value) { player.make_call().set_command(value ? media_player::MEDIA_PLAYER_COMMAND_REPEAT_ONE : media_player::MEDIA_PLAYER_COMMAND_REPEAT_OFF).perform(); };
    stock.on_control = [&](const std::string &value) {
      if (value == "None") { player.make_call().set_command(media_player::MEDIA_PLAYER_COMMAND_STOP).perform(); return; }
      player.make_call().set_media_url("hatch-library:///Rest_Sounds/wav/" + value + ".wav").perform();
    };
    rainbow.on_control = [&](bool on) { if (on) { ++rainbow_ons; light_calls_at_rainbow = light.calls; } };
    if (with_resume) {
      controller.set_resume_store(&note);
      controller.set_resume_uri([this]() { return player.playing ? player.uri : std::string(); });
    }
    controller.set_orderly_restart(orderly);
    controller.add_button("touch", "next", "stop");
    controller.add_button("brightness_up", "brightness_up", "none");
    controller.add_button("brightness_down", "brightness_down", "none");
    controller.setup();
  }
  void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) { clock_ms += 20; if (!player.queue.empty()) { player.tick(); if (player.stopping) player.finish_stop(); } controller.loop(); } }
  void sound(const std::string &uri, float volume) { player.volume = volume; player.make_call().set_media_url(uri).perform(); run(100); assert(player.playing && player.uri == uri); }
  void hold(const std::string &name, uint32_t ms) { controller.button_event(name, true); run(ms); controller.button_event(name, false); run(40); }
  void tap(const std::string &name) { controller.button_event(name, true); run(60); controller.button_event(name, false); run(40); }
};
int main() {
  const std::string ocean = "hatch-library:///Sleep_Sounds/Crashing_Ocean_Waves_20210412.wav";
  preferences = Preferences{}; clock_ms = 5000;
  std::memset(&note, 0xA5, sizeof(note));          // after a power-on: whatever was there
  {
    Rig r;
    r.run(7000);                                     // nothing meant: nothing starts
    assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty());
    assert(note.magic == 0);                         // and from then on the note says "nothing on"
    // Bedtime: red at 5 %, the ocean at 30 %, looping.
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(1500);
    assert(valid_resume(note) && note.light_on == 1 && note.playing == 1 && note.rainbow == 0 && note.repeat == 1);
    assert(std::string(note.uri) == ocean && near(note.volume, 0.3f) && near(note.brightness, 0.05f) && note.red == 1.0f && note.attempts == 0);
  }
  {
    // A restart (an update, a crash). The first seconds: nothing. Then the light and the sound come back.
    clock_ms += 20000;
    Rig r;
    r.player.volume = 0.3f;
    r.run(5000);
    assert(r.light.calls == 0 && !r.player.playing);
    r.run(1200);
    assert(r.light.calls == 1 && r.light.remote_values.on && r.light.remote_values.red == 1.0f && near(r.light.remote_values.brightness, 0.05f));
    assert(note.attempts == 1);                      // counted the moment it began
    r.run(2000);
    assert(r.player.playing && r.player.uri == ocean && r.player.repeat && near(r.player.volume, 0.3f));
    assert(r.player.volumes.front() <= 0.021f);      // it fades in from quiet, as a favourite does
    assert(r.display.overlays.empty());              // nobody asked: nothing is shown on the clock
    assert(r.rainbow_ons == 0);
    r.run(30000); assert(note.attempts == 1 && valid_resume(note));
    r.run(31000); assert(note.attempts == 0 && valid_resume(note));   // it held for a minute: it worked
    // The rainbow is noted too.
    r.rainbow.state = true; r.run(1100);
    assert(note.rainbow == 1);
  }
  {
    clock_ms += 20000;
    Rig r;
    // ESPHome has already put the light back by itself, as it was (it does after any restart): the rainbow and the
    // sound still have to come.
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.run(6200);
    assert(r.rainbow_ons == 1 && r.light_calls_at_rainbow == 1);   // the rainbow starts after the light has its colour
    r.run(2000); assert(r.player.playing);
    // Held off: nothing to go back to.
    r.hold("touch", 900);
    assert(!r.light.remote_values.on && r.display.overlays.back() == " OFF" && r.display.overlay_duration == 3000);
    r.run(1500);
    assert(note.magic == 0);
  }
  {
    clock_ms += 20000;
    Rig r;
    r.run(9000);
    assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty());
    // Held again with nothing on: the clock is left alone (the original only acts when something is on).
    const auto shown = r.display.overlays.size();
    r.hold("touch", 900);
    assert(r.display.overlays.size() == shown);
    // The brightness buttons show the new brightness on the clock, like the volume.
    r.light.remote_values = {true, 0, 1, 0, 0, 0.2f, 1};
    r.tap("brightness_up");
    assert(near(r.light.remote_values.brightness, 0.3f) && r.display.overlays.back() == "30");
    r.tap("brightness_down"); r.tap("brightness_down");
    assert(near(r.light.remote_values.brightness, 0.1f) && r.display.overlays.back() == "10");
    // Light only, and a sound that is muted or from the web is not started again.
    r.sound("https://example.org/stream.mp3", 0.4f); r.run(1100);
    assert(valid_resume(note) && note.light_on == 1 && note.playing == 0 && note.uri[0] == 0);
    r.sound(ocean, 0.4f); r.player.muted = true; r.run(1100);
    assert(note.playing == 0);
    r.player.muted = false; r.run(1100);
    assert(note.playing == 1);
  }
  {
    // A tap before the decision is what counts: the note is not used.
    clock_ms += 20000;
    Rig r;
    r.light.remote_values.brightness = 0.1f;
    r.run(2000);
    r.tap("brightness_up");                          // someone is at the Hatch already
    const int calls = r.light.calls;
    r.run(6000);
    assert(r.light.calls == calls && !r.player.playing && r.player.queue.empty());
    assert(valid_resume(note) && note.playing == 0); // the note now describes what is on: the light they turned up
  }
  {
    // What keeps making the Hatch restart is given up after two tries.
    note.playing = 1; std::strcpy(note.uri, ocean.c_str()); note.attempts = 0; note.check = resume_check(note);
    for (int attempt = 1; attempt <= 2; attempt++) {
      clock_ms += 20000;
      Rig r;
      r.run(6200);
      assert(r.light.calls == 1 && note.attempts == attempt);
      r.run(3000);                                   // ... and it restarts before the minute is up
      assert(note.attempts == attempt);
    }
    clock_ms += 20000;
    Rig r;
    r.run(9000);
    assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty() && note.magic == 0);
  }
  {
    // A schedule's "off" still to come is kept.
    clock_ms += 20000;
    Rig r;
    r.run(7000);
    r.stock.state = "None"; r.text.state = "x"; r.player.volume = 0.2f;
    r.light.remote_values = {true, 0, 1, 0, 0, 0.4f, 1};
    assert(r.controller.store_preset(9, "Wake"));
    r.light.remote_values.on = false;
    assert(r.controller.set_schedule(0, 127, 6, 0, 9, 2));
    r.controller.minute_tick(3, 6, 0);
    r.run(30000);
    assert(r.light.remote_values.on && valid_resume(note) && note.off_in_ms > 85000 && note.off_in_ms <= 90000 && note.slot == 9);
  }
  {
    clock_ms += 20000;
    Rig r;
    r.run(6200);
    assert(r.light.remote_values.on && near(r.light.remote_values.brightness, 0.4f));
    r.run(80000); assert(r.light.remote_values.on);
    r.run(12000); assert(!r.light.remote_values.on); // the two minutes are up, counted from where they were (90 s were left)
  }
  {
    // A damaged note is nothing; and without the feature nothing is noted or started.
    Rig lit;
    lit.run(7000);
    lit.light.remote_values = {true, 1, 0, 0, 0, 0.5f, 1}; lit.run(1100);
    assert(valid_resume(note));
    note.brightness = 0.6f;                           // changed without its check
    clock_ms += 20000;
    Rig r;
    r.run(9000);
    assert(r.light.calls == 0);
    Rig lit2; lit2.run(7000); lit2.light.remote_values = {true, 1, 0, 0, 0, 0.5f, 1}; lit2.run(1100);
    assert(valid_resume(note));
    const ResumeRecord before = note;
    clock_ms += 20000;
    Rig plain(false);
    plain.run(9000);
    assert(plain.light.calls == 0 && std::memcmp(&before, &note, sizeof(note)) == 0);
  }
  {
    // An update. The new program keeps the note in another place, so its memory holds nothing meant; what was on
    // goes through flash instead (ResumeCarry), written by the restart that the update asks for.
    const auto carried = []() {
      ResumeCarry c{};
      const auto found = preferences.disk.find(CARRY_STORAGE_KEY);
      if (found != preferences.disk.end() && found->second.size() == sizeof(c)) std::memcpy(&c, found->second.data(), sizeof(c));
      return c;
    };
    const auto bedtime = [&]() {
      Rig r;
      r.run(7000);
      r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
      r.sound(ocean, 0.3f);
      r.run(1500);
      assert(valid_resume(note) && note.playing == 1);
      r.controller.on_shutdown();
      assert(carried().magic == CARRY_MAGIC && std::string(carried().resume.uri) == ocean);
    };
    preferences = Preferences{}; clock_ms += 20000; std::memset(&note, 0, sizeof(note));
    bedtime();
    std::memset(&note, 0xA5, sizeof(note)); clock_ms += 20000;
    {
      Rig r;
      r.player.volume = 0.3f;
      assert(carried().magic == 0);                  // spent the moment the start has read it
      assert(valid_resume(note) && note.playing == 1 && note.attempts == 0);
      r.run(5000);
      assert(r.light.calls == 0 && !r.player.playing);
      r.run(1200);
      assert(r.light.calls == 1 && r.light.remote_values.on && near(r.light.remote_values.brightness, 0.05f) && note.attempts == 1);
      r.run(2000);
      assert(r.player.playing && r.player.uri == ocean && r.player.repeat && near(r.player.volume, 0.3f));
    }
    // Used once: a power cut later (the memory gone) finds nothing in flash either.
    std::memset(&note, 0xA5, sizeof(note)); clock_ms += 20000;
    { Rig r; r.run(9000); assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty()); }
    // The power went during the restart itself: what flash holds is not gone back to, and is spent all the same.
    std::memset(&note, 0, sizeof(note)); clock_ms += 20000;
    bedtime();
    std::memset(&note, 0xA5, sizeof(note)); clock_ms += 20000; orderly = false;
    { Rig r; assert(carried().magic == 0); r.run(9000); assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty()); }
    orderly = true;
    // The same program again (the Restart button): the memory came through too, and says the same.
    std::memset(&note, 0, sizeof(note)); clock_ms += 20000;
    bedtime();
    clock_ms += 20000;
    { Rig r; assert(carried().magic == 0); r.run(6200); assert(r.light.calls == 1 && near(r.light.remote_values.brightness, 0.05f)); r.run(2000); assert(r.player.playing && r.player.uri == ocean); }
    // A whole note in the memory that is not the last one (left there by an earlier program, where this program
    // now looks): what flash holds from the restart is the one to go by.
    std::memset(&note, 0, sizeof(note)); clock_ms += 20000;
    bedtime();
    note.brightness = 0.5f; note.playing = 0; std::memset(note.uri, 0, sizeof(note.uri)); note.check = resume_check(note);
    assert(valid_resume(note));
    clock_ms += 20000;
    { Rig r; r.run(6200); assert(r.light.calls == 1 && near(r.light.remote_values.brightness, 0.05f)); r.run(2000); assert(r.player.playing && r.player.uri == ocean); }
    // Nothing on at the restart: that is carried too, as "nothing". The next start then goes back to nothing, also
    // when the memory it looks in holds a whole note (an earlier program's, where this program now looks).
    clock_ms += 20000; std::memset(&note, 0, sizeof(note));
    {
      Rig r;
      r.run(9000);
      assert(note.magic == 0);
      r.controller.on_shutdown();
      assert(carried().magic == CARRY_MAGIC && !valid_resume(carried().resume));
    }
    note = ResumeRecord{}; note.magic = RESUME_MAGIC; note.light_on = 1; note.red = 1; note.brightness = 0.5f; note.color_brightness = 1; note.volume = 0.3f; note.check = resume_check(note);
    assert(valid_resume(note));
    clock_ms += 20000;
    { Rig r; assert(carried().magic == 0 && note.magic == 0); r.run(9000); assert(r.light.calls == 0 && !r.player.playing); }
    // A copy that cannot be erased is not used: it would be there again, the same, at every restart after this one.
    std::memset(&note, 0, sizeof(note)); clock_ms += 20000;
    bedtime();
    std::memset(&note, 0xA5, sizeof(note)); clock_ms += 20000;
    preferences.sync_ok = false;
    { Rig r; preferences.sync_ok = true; r.run(9000); assert(r.light.calls == 0 && !r.player.playing && r.player.queue.empty()); }
    // A flash write that fails leaves it as it was before: the restart goes on, and the next start finds nothing.
    preferences = Preferences{}; clock_ms += 20000; std::memset(&note, 0, sizeof(note));
    {
      Rig r;
      r.run(7000);
      r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1}; r.run(1500);
      preferences.save_ok = false;
      r.controller.on_shutdown();
      preferences.save_ok = true;
      assert(carried().magic == 0);
    }
    // Without the feature nothing is written; but a copy that an earlier build left is erased, not kept for a later one.
    preferences = Preferences{};
    { Rig plain(false); plain.run(7000); plain.controller.on_shutdown(); assert(preferences.disk.count(CARRY_STORAGE_KEY) == 0); }
    std::memset(&note, 0, sizeof(note)); clock_ms += 20000;
    bedtime();
    { Rig plain(false); assert(carried().magic == 0); }
  }
  // What counts as a sound that can be started again.
  assert(resumable_uri(ocean) && !resumable_uri("") && !resumable_uri("hatch-library:///") && !resumable_uri("http://a/b.mp3") && !resumable_uri("sendspin://current"));
  // The sounds on the Hatch itself, made or on a 1st generation's flash chip, are as sure to be there as the card's.
  assert(resumable_uri("hatch-noise://pink") && resumable_uri("hatch-stock://3") && !resumable_uri("hatch-stock://") &&
         card_uri("hatch-stock://3") && valid_uri("hatch-stock://11"));
  return 0;
}
