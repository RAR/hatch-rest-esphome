// The Hatch's timezone. The book (zone_book.h) and the Keeper (zone_clock.h) as the firmware has them, against
// ESPHome's own timezone code (posix_tz.cpp as installed) and the real Scheduler: each source and their order, what
// is remembered through a restart, the Hatches that are out there when this build arrives, a change while a schedule
// runs, timezones the page has no name for, and the nights the clocks change in other parts of the world.
// Driven by tests/test_hatch_zone.py, which writes reported_zones.h: what Home Assistant reports for every timezone
// of the timezone database, made the way Home Assistant makes it, and what the local time really is in some.
#include "zone_clock.h"
#include "reported_zones.h"
#include "../hatch_plus/scheduler_test.cpp"  // NOLINT(bugprone-suspicious-include): the Scheduler's stand-in Hatch
#include <cstring>
#include <map>
#include <memory>

namespace zones = esphome::hatch_web::zones;
namespace tz = esphome::time;
using esphome::hatch_web::Zone;

namespace {
const zones::Tz &reported(const char *iana) {
  for (const auto &r : REPORTED)
    if (std::strcmp(r.iana, iana) == 0) return r.tz;
  assert(!"no such timezone");
  return REPORTED[0].tz;
}
// One of the page's list, as the page sends it and every build has kept it.
Zone page_zone(const char *label, int32_t std_s, int32_t dst_s = 0, std::initializer_list<int32_t> start = {}, std::initializer_list<int32_t> end = {}) {
  Zone z{};
  std::strncpy(z.label, label, sizeof(z.label) - 1);
  z.std_s = z.dst_s = std_s;
  if (start.size() == 4) {
    z.dst_s = dst_s;
    std::copy(start.begin(), start.end(), z.start);
    std::copy(end.begin(), end.end(), z.end);
  }
  z.set = true;
  return z;
}
const Zone PAGE_CENTRAL = page_zone("Central (Chicago)", 21600, 18000, {3, 2, 0, 7200}, {11, 1, 0, 7200});
// Field by field: a copy need not carry the record's padding (3 bytes after `set`), so a memcmp of two equal ones can
// differ (it did with clang).
bool same_zone(const Zone &a, const Zone &b) {
  return std::memcmp(a.label, b.label, sizeof(a.label)) == 0 && a.std_s == b.std_s && a.dst_s == b.dst_s &&
         std::equal(a.start, a.start + 4, b.start) && std::equal(a.end, a.end + 4, b.end) && a.set == b.set;
}
const Zone PAGE_BERLIN = page_zone("Central Europe (Paris, Berlin)", -3600, -7200, {3, 5, 0, 7200}, {10, 5, 0, 10800});
const Zone PAGE_SYDNEY = page_zone("Sydney, Melbourne", -36000, -39600, {10, 1, 0, 7200}, {4, 1, 0, 10800});
const Zone PAGE_INDIA = page_zone("India", -19800);

struct Local {
  int year, yday, hour, minute, wday;
  bool operator==(const Local &o) const { return year == o.year && yday == o.yday && hour == o.hour && minute == o.minute && wday == o.wday; }
};
Local local_in(const tz::ParsedTimezone &zone, time_t epoch) {
  struct tm t {};
  assert(tz::epoch_to_local_tm(epoch, zone, &t));
  return Local{t.tm_year + 1900, t.tm_yday + 1, t.tm_hour, t.tm_min, t.tm_wday};
}
// As the Hatch reads it: by the timezone that is in the clock.
Local local_now(time_t epoch) { return local_in(tz::get_global_tz(), epoch); }

// What a Hatch keeps through a restart, and the Hatch itself between two restarts.
struct Flash {
  Zone chosen{};            // Saved::zone
  zones::ZoneKept kept{};   // ZoneKept
  bool has_kept{false};
  int writes{0};
};
struct Unit : zones::KeeperPort {
  Flash &flash;
  zones::Keeper keeper{*this};
  time_t epoch{0};
  int moved{0};
  bool fail{false};
  std::function<void()> on_moved;
  // A start: the generated set-up code puts the timezone the firmware was built with into the clock, then the
  // component reads what it kept.
  Unit(Flash &f, const zones::Tz &built, time_t now) : flash(f), epoch(now) {
    tz::set_global_tz(zones::to_clock(built));
    keeper.begin(flash.chosen, flash.has_kept ? flash.kept : zones::ZoneKept{});
  }
  bool keep_zone(const zones::ZoneKept &kept) override {
    if (fail) return false;
    flash.kept = kept;
    flash.has_kept = true;
    flash.writes++;
    return true;
  }
  bool keep_choice(const Zone &chosen) override {
    if (fail) return false;
    flash.chosen = chosen;
    flash.writes++;
    return true;
  }
  void zone_moved_clock() override {
    moved++;
    if (on_moved) on_moved();
  }
  time_t zone_epoch() override { return epoch; }
  // Home Assistant gives the time: ESPHome writes its timezone into the clock, as it comes.
  void home_assistant_reports(const zones::Tz &zone) { tz::set_global_tz(zones::to_clock(zone)); }
  zones::Source source() const { return keeper.book().source(); }
  Local now() {
    keeper.watch();
    return local_now(epoch);
  }
};
const time_t WINTER = 1796472000;  // 2026-12-05 12:00 UTC
const time_t SUMMER = 1814961600;  // 2027-07-07 12:00 UTC

// ---- The rule as text ---------------------------------------------------------------------------------
void rule_as_text() {
  assert(zones::posix(reported("America/Chicago")) == "<-06>6<-05>5,M3.2.0,M11.1.0");
  assert(zones::posix(reported("Europe/Berlin")) == "<+01>-1<+02>-2,M3.5.0,M10.5.0/3");
  assert(zones::posix(reported("Asia/Kolkata")) == "<+0530>-5:30" && zones::posix(reported("Asia/Kathmandu")) == "<+0545>-5:45");
  assert(zones::posix(reported("America/St_Johns")) == "<-0330>3:30<-0230>2:30,M3.2.0,M11.1.0");
  assert(zones::posix(reported("America/Nuuk")) == "<-02>2<-01>1,M3.5.0/-1,M10.5.0/0");
  assert(zones::posix(reported("Asia/Gaza")) == "<+02>-2<+03>-3,M3.4.4/50,M10.4.4/50");
  assert(zones::posix(reported("UTC")) == "<+00>0");
  // The page's list reads the same as what Home Assistant reports for those places: that is how a name is found.
  assert(zones::posix(zones::of_zone(PAGE_CENTRAL)) == zones::posix(reported("America/Chicago")));
  assert(zones::posix(zones::of_zone(PAGE_BERLIN)) == zones::posix(reported("Europe/Berlin")));
  assert(zones::posix(zones::of_zone(PAGE_SYDNEY)) == zones::posix(reported("Australia/Sydney")));
  assert(zones::posix(zones::of_zone(PAGE_INDIA)) == zones::posix(reported("Asia/Kolkata")));
  // The two kinds of rule the timezone database does not use today.
  zones::Tz odd = reported("Europe/Berlin");
  odd.start = zones::Rule{3600, 60, zones::RULE_JULIAN, 0, 0, 0};
  odd.end = zones::Rule{7200, 300, zones::RULE_DAY_OF_YEAR, 0, 0, 0};
  assert(zones::posix(odd) == "<+01>-1<+02>-2,J60/1,300" && zones::valid(odd));
}

// ---- The page's list --------------------------------------------------------------------------------
// Each entry, as the page sends it: the rule text the page makes of it is the Hatch's own (so the page finds the
// name of a timezone the Hatch has without one), and it tells the time of every place it stands for, as Home
// Assistant would report that place.
void the_pages_list() {
  int seen = 0, wrong = 0;
  for (const PageZone *p = PAGE_ZONES; p->label != nullptr; p++, seen++) {
    Zone z{};
    std::strncpy(z.label, p->label, sizeof(z.label) - 1);
    z.std_s = p->std_s;
    z.dst_s = p->dst_s;
    std::copy(p->start, p->start + 4, z.start);
    std::copy(p->end, p->end + 4, z.end);
    z.set = true;
    assert(esphome::hatch_web::valid_zone(z));
    assert(zones::posix(zones::of_zone(z)) == p->rule);
    // (The same time all year; not always the same rule: Dublin's is written with winter as the changed time.)
    bool right = true;
    for (time_t at = WINTER; right && at < WINTER + 366 * 86400; at += 3600)
      right = local_in(zones::to_clock(zones::of_zone(z)), at) == local_in(zones::to_clock(reported(p->place)), at);
    if (!right) std::fprintf(stderr, "the page's \"%s\" is not %s: %s\n", p->label, p->place, zones::posix(reported(p->place)).c_str());
    wrong += right ? 0 : 1;
  }
  assert(wrong == 0);
  std::printf("the page's list: %d places\n", seen);
}

// ---- Any timezone Home Assistant can report ----------------------------------------------------------------
void every_reported_timezone() {
  std::map<std::string, int> rules;
  for (const auto &r : REPORTED) {
    assert(zones::valid(r.tz));
    rules[zones::posix(r.tz)]++;
    // It is taken, kept, and in use after a restart without Home Assistant; and the clock reads the same by it
    // with the mark as ESPHome itself reads by the report.
    Flash flash;
    {
      Unit unit(flash, reported("America/Chicago"), WINTER);
      unit.home_assistant_reports(r.tz);
      unit.keeper.watch();
      assert(unit.source() == zones::Source::HOME_ASSISTANT && flash.has_kept);
    }
    Unit again(flash, reported("America/Chicago"), WINTER);
    assert(again.source() == zones::Source::HOME_ASSISTANT && zones::same(again.keeper.book().tz(), r.tz));
    assert(zones::is_marked(zones::clock_zone()) && !zones::is_marked(r.tz));
    const tz::ParsedTimezone plain = zones::to_clock(r.tz);
    for (time_t at = WINTER; at < WINTER + 366 * 86400; at += 6 * 3600 + 7 * 60) assert(local_now(at) == local_in(plain, at));
  }
  assert(rules.size() > 60);
  // And the time it then tells is the time there, through a year, summer time and all.
  const char *last = "";
  Flash flash;
  std::unique_ptr<Unit> unit;
  size_t checked = 0;
  for (const auto &t : TRUTH) {
    if (std::strcmp(last, t.iana) != 0) {
      last = t.iana;
      flash = Flash{};
      unit = std::make_unique<Unit>(flash, reported("America/Chicago"), WINTER);
      unit->home_assistant_reports(reported(t.iana));
    }
    unit->epoch = static_cast<time_t>(t.epoch);
    assert((unit->now() == Local{t.year, t.yday, t.hour, t.minute, t.wday}));
    checked++;
  }
  assert(checked > 100000);
  // A report that cannot be a timezone is not taken: the clock goes back to what it had.
  Flash f;
  Unit u(f, reported("America/Chicago"), WINTER);
  zones::Tz bad = reported("Europe/Berlin");
  bad.start.month = 13;
  u.home_assistant_reports(bad);
  u.keeper.watch();
  assert(u.source() == zones::Source::BUILT && !f.has_kept && zones::is_marked(zones::clock_zone()));
  assert(u.now() == local_in(zones::to_clock(reported("America/Chicago")), WINTER));
}

// ---- Who says, in what order -----------------------------------------------------------------------
void sources_and_their_order() {
  const zones::Tz built = reported("America/Chicago");
  const auto reads = [](Unit &u, const char *iana) {
    return u.now() == local_in(zones::to_clock(reported(iana)), u.epoch) &&
           local_now(SUMMER) == local_in(zones::to_clock(reported(iana)), SUMMER);
  };
  Flash flash;
  Unit u(flash, built, WINTER);
  // Nobody has said anything: the firmware's own.
  assert(u.source() == zones::Source::BUILT && reads(u, "America/Chicago") && flash.writes == 0);
  assert(zones::told(u.keeper.book()) == "<-06>6<-05>5,M3.2.0,M11.1.0, built in");
  // The phone it is set up from.
  assert(u.keeper.browser(PAGE_SYDNEY) && u.source() == zones::Source::BROWSER && reads(u, "Australia/Sydney") && u.moved == 1);
  assert(zones::told(u.keeper.book()) == "Sydney, Melbourne, from the phone it was set up with");
  // Home Assistant reports: before the phone's.
  u.home_assistant_reports(reported("Europe/Berlin"));
  assert(reads(u, "Europe/Berlin") && u.source() == zones::Source::HOME_ASSISTANT && u.moved == 2);
  assert(zones::told(u.keeper.book()) == "<+01>-1<+02>-2,M3.5.0,M10.5.0/3, from Home Assistant");
  // A phone's own, sent while no Home Assistant is connected (the request handler refuses it otherwise), replaces
  // the remembered one: that may have come from any program that connected once. Home Assistant's comes back the
  // next time it sets the clock.
  assert(u.keeper.browser(PAGE_INDIA) && u.source() == zones::Source::BROWSER && reads(u, "Asia/Kolkata") && u.moved == 3);
  u.home_assistant_reports(reported("Europe/Berlin"));
  assert(reads(u, "Europe/Berlin") && u.source() == zones::Source::HOME_ASSISTANT && u.moved == 4);
  // Its people choose on the page: before everything.
  assert(u.keeper.choose(PAGE_INDIA) && u.source() == zones::Source::CHOSEN && reads(u, "Asia/Kolkata") && u.moved == 5);
  assert(zones::told(u.keeper.book()) == "India, chosen on the page");
  // Home Assistant goes on reporting with every time it gives (and reports another one, even): the choice stands,
  // at every reading of the clock, and the schedules are not told of any change.
  for (int i = 0; i < 5; i++) {
    u.home_assistant_reports(reported(i < 3 ? "Europe/Berlin" : "America/Denver"));
    assert(reads(u, "Asia/Kolkata") && u.source() == zones::Source::CHOSEN);
  }
  assert(u.moved == 5 && zones::same(u.keeper.book().ha(), reported("America/Denver")));
  // "Automatic": what Home Assistant reported last.
  assert(u.keeper.automatic() && u.source() == zones::Source::HOME_ASSISTANT && reads(u, "America/Denver") && u.moved == 6);
  assert(u.keeper.automatic() && u.moved == 6);
  // All of it holds through a restart, Home Assistant away.
  {
    Unit next(flash, built, WINTER);
    assert(next.source() == zones::Source::HOME_ASSISTANT && reads(next, "America/Denver") && next.moved == 0);
    assert(next.keeper.choose(PAGE_BERLIN));
  }
  {
    Unit next(flash, built, WINTER);
    assert(next.source() == zones::Source::CHOSEN && reads(next, "Europe/Berlin"));
    assert(std::string(next.keeper.book().name()) == "Central Europe (Paris, Berlin)");
    assert(next.keeper.automatic());
  }
  Unit last(flash, built, WINTER);
  assert(last.source() == zones::Source::HOME_ASSISTANT && reads(last, "America/Denver"));
  // The same report again writes nothing: the flash is written when a report is new, not every quarter of an hour.
  const int writes = flash.writes;
  for (int i = 0; i < 100; i++) {
    last.home_assistant_reports(reported("America/Denver"));
    last.keeper.watch();
  }
  assert(flash.writes == writes);
  // A phone's own with no Home Assistant ever: kept through a restart; another phone's replaces it; a choice beats it.
  Flash alone;
  {
    Unit a(alone, built, WINTER);
    assert(a.keeper.browser(PAGE_BERLIN));
  }
  Unit a(alone, built, WINTER);
  assert(a.source() == zones::Source::BROWSER && reads(a, "Europe/Berlin"));
  assert(a.keeper.browser(PAGE_SYDNEY) && reads(a, "Australia/Sydney"));
  assert(a.keeper.choose(PAGE_INDIA) && a.keeper.browser(PAGE_BERLIN) && reads(a, "Asia/Kolkata"));
  assert(a.keeper.automatic() && a.source() == zones::Source::BROWSER && reads(a, "Australia/Sydney"));
  // What could not be saved is said so, and the clock has it all the same.
  a.fail = true;
  assert(!a.keeper.choose(PAGE_CENTRAL) && reads(a, "America/Chicago"));
  // What was kept and reads wrong is not used.
  Flash broken;
  broken.has_kept = true;
  broken.kept.ha_set = 1;
  broken.kept.ha = reported("Europe/Berlin");
  broken.kept.ha.end.week = 9;
  broken.chosen = PAGE_BERLIN;
  broken.chosen.start[0] = 14;
  Unit b(broken, built, WINTER);
  assert(b.source() == zones::Source::BUILT && reads(b, "America/Chicago"));
}

// ---- The Hatches that are out there when this build arrives -------------------------------------------------
// Five keep no timezone and run on the one the firmware is built with (US Central); one keeps "Central (Chicago)"
// from its page. Their Home Assistants are in US Central. Each must read exactly the time it read before: at the
// first start of this build before anything connects, after Home Assistant has reported, at every later start with
// and without Home Assistant, at any moment of the year (so through both changes of the clock).
void the_hatches_out_there() {
  const zones::Tz built = reported("America/Chicago");
  const tz::ParsedTimezone before = zones::to_clock(built);  // what the build before this one had in the clock
  const auto as_before = [&before](Unit &u) {
    u.keeper.watch();
    for (time_t at = WINTER - 30 * 86400; at < WINTER + 400 * 86400; at += 7 * 60)
      if (!(local_now(at) == local_in(before, at))) return false;
    return true;
  };
  { // The five.
    Flash flash;
    {
      Unit first(flash, built, WINTER);  // the update's own restart: nothing kept, nothing connected yet
      assert(first.source() == zones::Source::BUILT && as_before(first) && flash.writes == 0);
      // Home Assistant connects and gives the time, with its timezone.
      first.home_assistant_reports(reported("America/Chicago"));
      assert(as_before(first) && first.source() == zones::Source::HOME_ASSISTANT && flash.writes == 1 && first.moved == 0);
      // ... and again every quarter of an hour.
      for (int i = 0; i < 10; i++) {
        first.home_assistant_reports(reported("America/Chicago"));
        assert(as_before(first));
      }
      assert(flash.writes == 1 && first.moved == 0);
    }
    for (const bool ha_there : {false, true, false}) {  // later restarts
      Unit later(flash, built, SUMMER);
      assert(as_before(later) && later.source() == zones::Source::HOME_ASSISTANT);
      if (ha_there) later.home_assistant_reports(reported("America/Chicago"));
      assert(as_before(later) && later.moved == 0 && flash.writes == 1);
    }
    // Should a later build be built with another timezone, they stay where they are: Home Assistant's is remembered.
    Unit other_build(flash, reported("UTC"), WINTER);
    assert(as_before(other_build));
  }
  { // One of the five whose Home Assistant is too old to report a timezone, or is never there again: the built one.
    Flash flash;
    for (int start = 0; start < 3; start++) {
      Unit u(flash, built, WINTER);
      assert(as_before(u) && u.source() == zones::Source::BUILT && flash.writes == 0);
    }
  }
  { // The one that keeps "Central (Chicago)" from its page: that stays its timezone, whatever is reported.
    Flash flash;
    flash.chosen = PAGE_CENTRAL;
    {
      Unit first(flash, built, WINTER);
      assert(first.source() == zones::Source::CHOSEN && as_before(first) && flash.writes == 0);
      first.home_assistant_reports(reported("America/Chicago"));
      assert(as_before(first) && first.source() == zones::Source::CHOSEN && first.moved == 0);
    }
    Unit later(flash, built, SUMMER);
    assert(as_before(later) && later.source() == zones::Source::CHOSEN);
    later.home_assistant_reports(reported("Europe/Berlin"));  // even another one
    assert(as_before(later) && later.moved == 0);
    assert(same_zone(flash.chosen, PAGE_CENTRAL));  // and its record is as it was
  }
  { // A Hatch set up through Home Assistant alone, somewhere else: until now on US Central with no way out. It takes
    // Home Assistant's timezone at the first report, once, and the schedules are told that the clock moved.
    Flash flash;
    Unit u(flash, built, WINTER);
    u.home_assistant_reports(reported("Europe/Berlin"));
    assert(u.now() == local_in(zones::to_clock(reported("Europe/Berlin")), WINTER) && u.moved == 1 && flash.writes == 1);
  }
}

// ---- The Scheduler by the clock the Keeper keeps -------------------------------------------------------
// A Hatch whose schedules run by the timezone in the clock, a minute at a time.
struct Night {
  Flash flash;
  Unit unit;
  Hatch h;
  MinuteMark mark{};
  Night(const zones::Tz &built, time_t start) : unit(flash, built, start) {
    h.scheduler.set_minute_mark_store(&mark);
    h.offset_at = [](uint64_t wall) {
      const Local l = local_now(static_cast<time_t>(wall / 1000u));
      return utc_offset_code(wall, l.hour * 60 + l.minute);
    };
    unit.on_moved = [this]() { h.scheduler.clock_moved(); };
  }
  // The next minute comes; `between`: what happens before the Hatch looks at the clock.
  Local minute(const std::function<void()> &between = nullptr) {
    unit.epoch += 60;
    h.clock += MINUTE;
    h.scheduler.loop();
    if (between) between();
    return look();
  }
  Local look() {
    const Local l = unit.now();
    h.wall = static_cast<uint64_t>(unit.epoch) * 1000u;
    h.scheduler.set_local_time(l.wday + 1, l.hour * 60 + l.minute);
    h.scheduler.minute_tick(l.wday + 1, l.hour, l.minute, static_cast<uint32_t>(l.year) * 512u + static_cast<uint32_t>(l.yday));
    return l;
  }
};
time_t epoch_of(int year, int month, int day, int hour, int minute) {  // UTC
  struct tm t {};
  t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day; t.tm_hour = hour; t.tm_min = minute;
  return timegm(&t);
}
void nights_the_clocks_change_elsewhere() {
  struct Start { int at_hour, at_minute, slot; uint32_t left_min; };
  // Each: a Hatch that took its timezone from Home Assistant, restarted the evening before with Home Assistant away
  // (so it runs on what it remembered), then the night minute by minute. What starts, when by its own clock, and
  // for how long.
  const auto run = [](const char *iana, time_t from, int minutes, const std::vector<Schedule> &scheds, const std::vector<Start> &want) {
    Flash kept;
    {
      Unit learn(kept, reported("America/Chicago"), from);
      learn.home_assistant_reports(reported(iana));
      learn.keeper.watch();
    }
    Night n(reported("America/Chicago"), from);
    n.flash = kept;
    n.unit.keeper.begin(kept.chosen, kept.kept);  // the start, with what was kept
    for (int slot = 1; slot <= 4; slot++) n.h.favorite(slot);
    for (size_t i = 0; i < scheds.size(); i++) assert(n.h.scheduler.put_schedule(static_cast<int>(i), scheds[i]));
    n.look();
    std::vector<Start> got;
    size_t seen = 0;
    for (int i = 0; i < minutes; i++) {
      const Local l = n.minute();
      for (; seen < n.h.applied.size(); seen++) got.push_back(Start{l.hour, l.minute, n.h.applied[seen], n.h.scheduler.off_in_ms() / MINUTE});
    }
    assert(got.size() == want.size());
    for (size_t i = 0; i < got.size(); i++)
      assert(got[i].at_hour == want[i].at_hour && got[i].at_minute == want[i].at_minute && got[i].slot == want[i].slot && got[i].left_min == want[i].left_min);
    for (const auto d : n.h.decisions()) assert(d == Decision::STARTED || d == Decision::ENDED);
  };
  Hatch maker;
  // Berlin, 28 March 2027: 02:00 becomes 03:00. The schedule of 02:30, whose minute never comes, starts at 03:00
  // whole; 01:30 and 03:30 on their minutes; the wake of 06:00 at 06:00.
  run("Europe/Berlin", epoch_of(2027, 3, 27, 22, 0), 8 * 60,
      {maker.at(1, 30, 1, 20), maker.at(2, 30, 2, 20), maker.at(3, 30, 3, 20), maker.at(6, 0, 4, 30)},
      {{1, 30, 1, 20}, {3, 0, 2, 20}, {3, 30, 3, 20}, {6, 0, 4, 30}});
  // Berlin, 31 October 2027: 03:00 becomes 02:00. 02:30 comes twice and starts once; 03:30 and 06:00 once.
  run("Europe/Berlin", epoch_of(2027, 10, 30, 21, 0), 9 * 60,
      {maker.at(2, 30, 2, 20), maker.at(3, 30, 3, 20), maker.at(6, 0, 4, 30)},
      {{2, 30, 2, 20}, {3, 30, 3, 20}, {6, 0, 4, 30}});
  // Sydney, 4 April 2027: 03:00 becomes 02:00 (summer time ends in autumn there).
  run("Australia/Sydney", epoch_of(2027, 4, 3, 11, 0), 10 * 60,
      {maker.at(2, 30, 2, 20), maker.at(3, 30, 3, 20), maker.at(6, 0, 4, 30)},
      {{2, 30, 2, 20}, {3, 30, 3, 20}, {6, 0, 4, 30}});
  // Sydney, 3 October 2027: 02:00 becomes 03:00.
  run("Australia/Sydney", epoch_of(2027, 10, 2, 11, 0), 10 * 60,
      {maker.at(1, 30, 1, 20), maker.at(2, 30, 2, 20), maker.at(3, 30, 3, 20), maker.at(6, 0, 4, 30)},
      {{1, 30, 1, 20}, {3, 0, 2, 20}, {3, 30, 3, 20}, {6, 0, 4, 30}});
  // Lord Howe Island, where the change is half an hour: 02:00 becomes 02:30 on 3 October 2027.
  run("Australia/Lord_Howe", epoch_of(2027, 10, 2, 11, 0), 8 * 60,
      {maker.at(2, 10, 2, 20), maker.at(3, 0, 3, 10), maker.at(6, 0, 4, 30)},
      {{2, 30, 2, 20}, {3, 0, 3, 10}, {6, 0, 4, 30}});
}

void a_change_while_the_hatch_runs() {
  { // A Hatch on the built US Central whose Home Assistant is in Berlin (the first report, as when this build
    // arrives there): ten minutes into the two-hour bedtime of 19:00 the clock becomes 02:10 the next day. The
    // bedtime goes on and ends 110 minutes later; the wake of 06:00 comes at 06:00 by the new clock, and the next
    // bedtime at 19:00 by the new clock. Nothing else starts.
    Night n(reported("America/Chicago"), epoch_of(2027, 1, 12, 0, 58));  // 18:58 US Central
    n.h.favorite(1);
    n.h.favorite(2);
    assert(n.h.scheduler.put_schedule(0, n.h.at(19, 0, 1, 120)) && n.h.scheduler.put_schedule(1, n.h.at(6, 0, 2, 30)));
    n.look();
    Local l{};
    for (int i = 0; i < 12; i++) l = n.minute();
    assert(l.hour == 19 && l.minute == 10 && n.h.applied == std::vector<int>{1} && n.h.scheduler.off_in_ms() == 110 * MINUTE);
    l = n.minute([&n]() { n.unit.home_assistant_reports(reported("Europe/Berlin")); });
    assert(l.hour == 2 && l.minute == 11 && n.unit.moved == 1 && n.unit.source() == zones::Source::HOME_ASSISTANT);
    assert(n.h.applied == std::vector<int>{1} && n.h.scheduler.active_schedule() == 0 && n.h.scheduler.off_in_ms() == 109 * MINUTE);
    std::vector<std::pair<int, int>> starts;
    size_t seen = 1;
    bool ended_on_time = false;
    for (int i = 0; i < 24 * 60; i++) {
      // Home Assistant reports again every quarter of an hour.
      l = n.minute(i % 15 == 0 ? std::function<void()>([&n]() { n.unit.home_assistant_reports(reported("Europe/Berlin")); }) : nullptr);
      if (i == 108) ended_on_time = !n.h.on && n.h.scheduler.active_schedule() == -1;
      if (i == 107) assert(n.h.on);
      for (; seen < n.h.applied.size(); seen++) starts.push_back({l.hour * 60 + l.minute, n.h.applied[seen]});
    }
    assert(ended_on_time && n.unit.moved == 1);
    assert(starts == (std::vector<std::pair<int, int>>{{6 * 60, 2}, {19 * 60, 1}}));
    for (const auto d : n.h.decisions()) assert(d == Decision::STARTED || d == Decision::ENDED);
  }
  { // Its people chose Berlin on the page; Home Assistant is in US Central and says so with every time it gives,
    // also in the very minute a schedule is due. The schedules run by Berlin, each once, on its minute.
    Night n(reported("America/Chicago"), epoch_of(2027, 1, 12, 17, 50));  // 18:50 in Berlin
    assert(n.unit.keeper.choose(PAGE_BERLIN));
    n.h.favorite(1);
    n.h.favorite(2);
    assert(n.h.scheduler.put_schedule(0, n.h.at(19, 0, 1, 30)) && n.h.scheduler.put_schedule(1, n.h.at(12, 0, 2, 30)));
    n.look();
    std::vector<std::pair<int, int>> starts;
    size_t seen = 0;
    for (int i = 0; i < 26 * 60; i++) {
      const Local l = n.minute([&n]() { n.unit.home_assistant_reports(reported("America/Chicago")); });
      for (; seen < n.h.applied.size(); seen++) starts.push_back({l.hour * 60 + l.minute, n.h.applied[seen]});
    }
    assert(starts == (std::vector<std::pair<int, int>>{{19 * 60, 1}, {12 * 60, 2}, {19 * 60, 1}}));
    assert(n.unit.moved == 1 && n.unit.source() == zones::Source::CHOSEN);  // the one move: the choice itself
    // Back to automatic at 20:50 Berlin (13:50 US Central): the clock goes back seven hours. The bedtime of that
    // date is not started a second time when 19:00 comes again; the day after it is.
    assert(n.unit.keeper.automatic() && n.unit.moved == 2);
    starts.clear();
    for (int i = 0; i < 31 * 60; i++) {
      const Local l = n.minute();
      for (; seen < n.h.applied.size(); seen++) starts.push_back({l.hour * 60 + l.minute, n.h.applied[seen]});
    }
    assert(starts == (std::vector<std::pair<int, int>>{{12 * 60, 2}, {19 * 60, 1}}));
  }
}
}  // namespace

int main() {
  rule_as_text();
  the_pages_list();
  every_reported_timezone();
  sources_and_their_order();
  the_hatches_out_there();
  nights_the_clocks_change_elsewhere();
  a_change_while_the_hatch_runs();
  std::printf("zones: ok\n");
  return 0;
}
