// The clock of a 1st generation Rest+ (hatch_display built with bus: vk16k33) against a stand-in VK16K33: what is
// written where in the chip's RAM, the brightness commands, the lights underneath, the key scan, and a chip that stops
// answering and comes back.
#include "hatch_display.h"
#include <cassert>
#include <cstdint>
#include <vector>

namespace esphome { uint32_t test_now = 0; }
using esphome::hatch_display::HatchDisplay;
using Bytes = std::vector<uint8_t>;

static void tick(HatchDisplay &d, uint32_t now) {
  esphome::test_now = now;
  d.loop();
}
// The last RAM write (address byte 0, then RAM bytes 0x00..0x0A).
static Bytes ram(const HatchDisplay &d) {
  for (auto it = d.writes.rbegin(); it != d.writes.rend(); ++it)
    if (it->bytes.size() == 12 && it->bytes[0] == 0x00) return Bytes(it->bytes.begin() + 1, it->bytes.end());
  assert(false && "no RAM write");
  return {};
}
static bool wrote(const HatchDisplay &d, uint8_t command) {
  for (const auto &w : d.writes)
    if (w.bytes == Bytes{command}) return true;
  return false;
}
static uint8_t last_command(const HatchDisplay &d, uint8_t mask, uint8_t value) {
  for (auto it = d.writes.rbegin(); it != d.writes.rend(); ++it)
    if (it->bytes.size() == 1 && (it->bytes[0] & mask) == value) return it->bytes[0];
  return 0;
}
static HatchDisplay started() {
  HatchDisplay d;
  esphome::test_now = 0;
  d.setup();
  return d;
}

// Nothing before the rail has had time (a second from the start); then the oscillator, the RAM and the brightness,
// each once.
void waits_for_the_rail_then_writes_everything() {
  HatchDisplay d = started();
  tick(d, 100);
  tick(d, 999);
  assert(d.writes.empty() && d.reads == 0);
  tick(d, 1000);
  assert(d.online());
  assert(d.writes.front().bytes == Bytes{0x21});
  tick(d, 1100);
  tick(d, 1200);
  assert(ram(d) == Bytes(11, 0));
  // Level 4 (the default) is the chip's duty 11 of 16, and the display goes on.
  assert(last_command(d, 0xF0, 0xE0) == 0xEB);
  assert(wrote(d, 0x81));
}

// The digits sit at RAM bytes 0, 2, 4 and 6, left to right, the colon is byte 8.
void time_lands_on_the_even_bytes() {
  HatchDisplay d = started();
  tick(d, 1000); tick(d, 1100); tick(d, 1200);
  d.show_time(12, 34);
  tick(d, 1300);
  assert(ram(d) == (Bytes{0x06, 0, 0x5b, 0, 0x4f, 0, 0x66, 0, 0xFF, 0, 0}));
  d.show_time(7, 5, false);
  tick(d, 1400);
  assert(ram(d) == (Bytes{0x00, 0, 0x07, 0, 0x3f, 0, 0x6d, 0, 0x00, 0, 0}));
  d.show_text("Loc");
  tick(d, 1500);
  assert(ram(d) == (Bytes{0x00, 0, 0x38, 0, 0x5c, 0, 0x58, 0, 0x00, 0, 0}));
}

// The original's 21 clock steps spread over the chip's 16 duties; "off" is the display off, unless a light underneath
// is on: then the digits are blanked and the chip stays on.
void brightness_and_the_lights_underneath() {
  HatchDisplay d = started();
  tick(d, 1000); tick(d, 1100); tick(d, 1200);
  d.show_time(12, 34);
  d.set_brightness_step(0);
  tick(d, 1300); tick(d, 1400);
  assert(last_command(d, 0xF0, 0xE0) == 0xE0);
  d.set_brightness_step(20);
  tick(d, 1500);
  assert(last_command(d, 0xF0, 0xE0) == 0xEF);
  d.set_brightness(15);
  tick(d, 1600); tick(d, 1700);
  assert(last_command(d, 0xFE, 0x80) == 0x80);
  assert(ram(d) == Bytes(11, 0));
  d.set_indicators(0x05);  // Wi-Fi and lock
  tick(d, 1800); tick(d, 1900);
  assert(ram(d) == (Bytes{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x05}));
  assert(last_command(d, 0xFE, 0x80) == 0x81 && last_command(d, 0xF0, 0xE0) == 0xE0);
  assert(d.get_indicators() == 0x05);
  d.set_brightness(0);
  tick(d, 2000); tick(d, 2100);
  assert(ram(d) == (Bytes{0x06, 0, 0x5b, 0, 0x4f, 0, 0x66, 0, 0xFF, 0, 0x05}));
  assert(last_command(d, 0xF0, 0xE0) == 0xEF);
  // A light underneath going on does not resend the brightness while the clock is lit anyway.
  const size_t before = d.writes.size();
  d.set_indicators(0x07);
  tick(d, 2200); tick(d, 2300);
  assert(d.writes.size() == before + 1 && ram(d)[10] == 0x07);
}

// A key counts once two reads in a row agree; a lone odd read is counted and ignored.
void keys_need_two_reads() {
  HatchDisplay d = started();
  d.keys = {0, 0, 4, 4, 4, 0, 0, 1, 0, 0};
  uint32_t t = 1000;
  tick(d, t);                    // read 1: 0
  tick(d, t += 40);              // read 2: 0
  assert(!d.key(2));
  tick(d, t += 40);              // read 3: 4, not yet
  assert(!d.key(2));
  tick(d, t += 40);              // read 4: 4
  assert(d.key(2) && !d.key(0));
  tick(d, t += 40);              // read 5: 4
  tick(d, t += 40);              // read 6: 0, not yet
  assert(d.key(2));
  tick(d, t += 40);              // read 7: 0
  assert(!d.key(2));
  tick(d, t += 40);              // read 8: 1 (alone)
  tick(d, t += 40);              // read 9: 0
  tick(d, t += 40);              // read 10: 0
  assert(!d.key(0));
  assert(d.key_disagreements() == 1);
  // Not read more often than every 40 ms.
  const size_t reads = d.reads;
  tick(d, t + 39);
  assert(d.reads == reads);
}

// A chip that stops answering is set up again a second later, and everything is written to it afresh.
void a_lost_chip_is_set_up_again() {
  HatchDisplay d = started();
  tick(d, 1000); tick(d, 1100); tick(d, 1200);
  d.show_time(9, 41);
  d.absent = true;
  tick(d, 1300);
  assert(!d.online() && d.bus_errors() == 1);
  d.absent = false;
  const size_t before = d.writes.size();
  tick(d, 2300);
  assert(d.writes.size() == before);  // not before its second is up
  tick(d, 2301);
  assert(d.online() && d.writes[before].bytes == Bytes{0x21});
  tick(d, 2401); tick(d, 2501);
  assert(ram(d) == (Bytes{0x00, 0, 0x6f, 0, 0x66, 0, 0x06, 0, 0xFF, 0, 0}));
  assert(wrote(d, 0x81));
}

int main() {
  waits_for_the_rail_then_writes_everything();
  time_lands_on_the_even_bytes();
  brightness_and_the_lights_underneath();
  keys_need_two_reads();
  a_lost_chip_is_set_up_again();
  return 0;
}
