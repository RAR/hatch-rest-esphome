#pragma once
// What the Hatch decided about a schedule, said in a line that Home Assistant can read: for each schedule whose
// minute comes, whether it was started or why not, and afterwards what became of a run. Nothing of the Hatch is
// touched here (tested on a host: tests/host/hatch_plus/decisions_test.cpp).
//
// The line is "<count> <entry> <date> <time> <decision>", for example "12 3 2026-03-08 06:30 started":
//   count     goes up by one with every new decision, so that two lines that say the same still differ. A line
//             told again after a restart (the last one, so that Home Assistant does not read "unknown" while a
//             schedule that was on before the restart runs on) keeps the count it had: it is not a new decision,
//             and a line whose count is not above the last count seen is a repeat. 0: a line told again whose own
//             count was not kept (a run gone back to with no line kept for it); it is never a new decision either;
//   entry     the schedule's entry on the Hatch, 0 to 7 (what /api/items calls "i");
//   date      the day of the minute the schedule was for, year-month-day ("-" while the date is not known);
//   time      that minute, as the schedule has it;
//   decision  one of the words of decision_word().
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace esphome::hatch_plus {

enum class Decision : uint8_t {
  STARTED,     // it was started (at its minute, or late after a restart or a power cut)
  EARLY,       // started ahead of its time because someone asked ("start the next one now")
  ALREADY,     // its minute came and it had been started ahead of its time: nothing more to do
  SKIPPED,     // left out this once, as asked
  ALARMS_OFF,  // a wake-up alarm, and wake-up alarms are switched off on the Hatch
  WAITING,     // it waits while something else is playing, and something was
  EMPTY,       // the favourite it would start is not there
  MISSED,      // its minute was not looked at when it came, and it is not started now: it would be over (one that
               // stays on: it is too long ago), or, after a power cut, it is a routine that cannot be picked up
  SECOND,      // another schedule of the same minute was started instead
  FAILED,      // it was to start and could not
  SNOOZED,     // its alarm was snoozed
  BACK,        // the snoozed alarm came back
  ENDED,       // it came to its own end
  STOPPED,     // it was ended before that: by hand, or by something else that was started
};
constexpr size_t DECISION_COUNT = 14;
constexpr const char *decision_word(Decision d) {
  constexpr const char *WORDS[DECISION_COUNT] = {"started", "early",  "already", "skipped", "alarms_off", "waiting", "empty",
                                                "missed",  "second", "failed",  "snoozed", "back",       "ended",   "stopped"};
  return static_cast<size_t>(d) < DECISION_COUNT ? WORDS[static_cast<size_t>(d)] : "?";
}

// A day as minute_tick() is given it: year * 512 + day of the year (1 on the first of January). 0: not known.
constexpr bool leap_year(uint32_t year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }
constexpr uint32_t local_date_before(uint32_t date) {
  if (date == 0) return 0;
  const uint32_t year = date / 512, day = date % 512;
  return day > 1 ? date - 1 : (year - 1) * 512 + (leap_year(year - 1) ? 366 : 365);
}
constexpr uint32_t local_date_after(uint32_t date) {
  if (date == 0) return 0;
  const uint32_t year = date / 512, day = date % 512;
  return day < (leap_year(year) ? 366u : 365u) ? date + 1 : (year + 1) * 512 + 1;
}
// "2026-03-08", or "-" for a day that is not known or cannot be one.
inline std::string local_date_text(uint32_t date) {
  const uint32_t year = date / 512;
  uint32_t day = date % 512;
  if (date == 0 || day < 1 || day > (leap_year(year) ? 366u : 365u) || year > 9999) return "-";
  const uint32_t lengths[12] = {31, leap_year(year) ? 29u : 28u, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  uint32_t month = 0;
  while (day > lengths[month]) day -= lengths[month++];
  char out[32];  // "YYYY-MM-DD" needs 11; room for what the compiler cannot rule out for each field
  snprintf(out, sizeof(out), "%04u-%02u-%02u", static_cast<unsigned>(year), static_cast<unsigned>(month + 1), static_cast<unsigned>(day));
  return out;
}

struct ScheduleDecision {
  uint32_t count;
  uint32_t local_date;
  uint8_t entry, hour, minute;
  Decision what;
};
inline std::string decision_text(const ScheduleDecision &d) {
  char out[48];
  snprintf(out, sizeof(out), "%u %u %s %02u:%02u %s", static_cast<unsigned>(d.count), static_cast<unsigned>(d.entry),
           local_date_text(d.local_date).c_str(), static_cast<unsigned>(d.hour), static_cast<unsigned>(d.minute), decision_word(d.what));
  return out;
}

// The last line, kept so that Home Assistant is told it again after a restart and the count goes on from where it
// was: in memory a restart keeps (not a power cut, and after an update that memory may be laid out differently),
// and in flash under DECISION_KEEP_KEY, written when a new line is made (flash takes it at its next write, at the
// latest when the Hatch shuts down for a restart). At the start the note with the higher count is taken.
constexpr uint32_t DECISION_NOTE_MAGIC = 0x48504431;  // HPD1
constexpr uint32_t DECISION_KEEP_KEY = 0x48504431;
struct DecisionNote {
  uint32_t magic;
  uint32_t check;
  ScheduleDecision last;
};
inline uint32_t decision_note_check(const DecisionNote &n) {
  return ~((n.last.count * 2654435761u) ^ (n.last.local_date * 40503u) ^ (static_cast<uint32_t>(n.last.entry) << 24) ^
           (static_cast<uint32_t>(n.last.hour) << 16) ^ (static_cast<uint32_t>(n.last.minute) << 8) ^ static_cast<uint32_t>(n.last.what));
}
inline bool valid_decision_note(const DecisionNote &n) {
  return n.magic == DECISION_NOTE_MAGIC && n.check == decision_note_check(n) && n.last.entry < 8 && n.last.hour < 24 &&
         n.last.minute < 60 && static_cast<size_t>(n.last.what) < DECISION_COUNT;
}
inline bool same_decision_note(const DecisionNote &a, const DecisionNote &b) {
  return a.magic == b.magic && a.check == b.check && a.last.count == b.last.count && a.last.local_date == b.last.local_date &&
         a.last.entry == b.last.entry && a.last.hour == b.last.hour && a.last.minute == b.last.minute && a.last.what == b.last.what;
}
// The note to go by at a start, from the one the memory kept and the one flash kept: the whole one with the higher
// count (counts only grow; flash can be a line behind after a power cut, the memory can hold an earlier program's
// note after an update). Neither whole: none (the result's magic is 0).
inline DecisionNote pick_decision_note(const DecisionNote &memory, const DecisionNote &flash) {
  const bool m = valid_decision_note(memory), f = valid_decision_note(flash);
  if (m && (!f || memory.last.count >= flash.last.count)) return memory;
  if (f) return flash;
  return DecisionNote{};
}

// The start whose end is still to be told, kept through a restart: a run that the restart interrupted and that was
// gone back to then has its end told like any other, and one that was not gone back to is told as stopped.
// `spare` is 0 once the start is whole (its light is on and its sound plays, and the note of what is on says so).
// Until then it counts how often the start was begun: 1 at the schedule's minute, one more each time a restart cut
// the start short and it was begun again (Scheduler::begin_again()); at RUN_START_TRIES it is not begun again. The
// byte is not part of the check, and a build from before it takes a note with a count for no note.
constexpr uint32_t RUN_NOTE_MAGIC = 0x4850524E;  // HPRN
constexpr uint32_t RUN_CARRY_KEY = 0x4850524E;
constexpr uint8_t RUN_START_TRIES = 3;
struct RunNote {
  uint32_t magic;
  uint32_t check;
  uint32_t local_date;
  uint8_t entry, hour, minute, spare;
};
inline uint32_t run_note_check(const RunNote &n) {
  return ~((n.local_date * 2654435761u) ^ (static_cast<uint32_t>(n.entry) << 24) ^ (static_cast<uint32_t>(n.hour) << 16) ^
           (static_cast<uint32_t>(n.minute) << 8) ^ 0x52u);
}
inline bool valid_run_note(const RunNote &n) {
  return n.magic == RUN_NOTE_MAGIC && n.check == run_note_check(n) && n.entry < 8 && n.hour < 24 && n.minute < 60 &&
         n.spare <= RUN_START_TRIES;
}

// What a power cut must not undo, kept in flash (the notes above are in memory a power cut erases). After a cut the
// schedule that should be running is started again (Scheduler::catch_up_()), and it knows nothing of what was done
// before the cut. One record, for the run that began last, written only when one of these happens:
//   ENDED    that run was ended by hand, or its minute was left out as asked (a skip): it is not started again;
//   RUN_ON   a skip was asked for while that run was on: the skip is for a later minute, and this run is picked up.
// A later record replaces an earlier one: it is about a run that began at the same time or later, and after a cut
// only the run that began last is looked at.
constexpr uint32_t CUT_NOTE_MAGIC = 0x48504355;  // HPCU
constexpr uint32_t CUT_NOTE_KEY = 0x48504355;
enum class CutWhat : uint8_t { NONE, ENDED, RUN_ON };
struct CutNote {
  uint32_t magic;
  uint32_t check;
  uint32_t local_date;  // the day of the run's minute
  uint8_t entry, hour, minute;
  CutWhat what;
};
inline uint32_t cut_note_check(const CutNote &n) {
  return ~((n.local_date * 2654435761u) ^ (static_cast<uint32_t>(n.entry) << 24) ^ (static_cast<uint32_t>(n.hour) << 16) ^
           (static_cast<uint32_t>(n.minute) << 8) ^ static_cast<uint32_t>(n.what) ^ 0x43550000u);
}
inline bool valid_cut_note(const CutNote &n) {
  return n.magic == CUT_NOTE_MAGIC && n.check == cut_note_check(n) && n.local_date != 0 && n.entry < 8 && n.hour < 24 &&
         n.minute < 60 && (n.what == CutWhat::ENDED || n.what == CutWhat::RUN_ON);
}
inline CutNote cut_note(int entry, uint32_t local_date, int hour, int minute, CutWhat what) {
  CutNote n{};
  n.magic = CUT_NOTE_MAGIC;
  n.local_date = local_date;
  n.entry = static_cast<uint8_t>(entry);
  n.hour = static_cast<uint8_t>(hour);
  n.minute = static_cast<uint8_t>(minute);
  n.what = what;
  n.check = cut_note_check(n);
  return n;
}
// The note is about this run.
inline bool cut_note_for(const CutNote &n, int entry, uint32_t local_date, int hour, int minute) {
  return valid_cut_note(n) && n.entry == entry && n.local_date == local_date && n.hour == hour && n.minute == minute;
}

// The lines still to be told, oldest first. A minute can bring several (two schedules at one time), and they are
// handed over one at a time; when more wait than there is room for, the oldest goes.
class DecisionQueue {
 public:
  void push(const ScheduleDecision &d) {
    if (size_ == ROOM) {
      first_ = (first_ + 1) % ROOM;
      size_--;
    }
    items_[(first_ + size_) % ROOM] = d;
    size_++;
  }
  bool pop(ScheduleDecision &d) {
    if (size_ == 0) return false;
    d = items_[first_];
    first_ = (first_ + 1) % ROOM;
    size_--;
    return true;
  }
  size_t size() const { return size_; }

 protected:
  static constexpr size_t ROOM = 8;
  ScheduleDecision items_[ROOM]{};
  size_t first_{0}, size_{0};
};

}  // namespace esphome::hatch_plus
