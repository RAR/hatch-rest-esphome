// The 1st generation Rest+'s battery and power line, as the original reads them (components/hatch_gen1_power).
#include "power_math.h"

#include <cstdio>

using namespace esphome::hatch_gen1_power;

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)

static void the_divider_and_the_percent() {
  CHECK(battery_mv(2400) == 4000);
  CHECK(battery_mv(2521) == 4201);  // 25 x 2521 / 15 = 4201.67: whole millivolts, down
  CHECK(battery_percent(4200) == 100);
  CHECK(battery_percent(4100) == 100);
  CHECK(battery_percent(4099) == 99);  // (409900 - 305000) / 1050 = 99.9: not rounded above 94
  CHECK(battery_percent(3600) == 50);  // 52 to the nearest 5
  CHECK(battery_percent(3700) == 60);  // 61.9 -> 61 -> 60
  CHECK(battery_percent(3800) == 70);  // 71.4 -> 71 -> 70
  CHECK(battery_percent(3112) == 5);   // 5.9 -> 5: not rounded below 6
  CHECK(battery_percent(3050) == 0);
  CHECK(battery_percent(3049) == 0);
  CHECK(battery_percent(2000) == 0);
  // Never more than 100, never less than 0, and never down as the voltage goes up.
  int last = 0;
  bool monotonic = true;
  for (uint32_t mv = 2800; mv <= 4400; mv++) {
    const int p = battery_percent(mv);
    if (p < last || p > 100)
      monotonic = false;
    last = p;
  }
  CHECK(monotonic);
}

static void the_average_of_64() {
  BatteryAverage average;
  CHECK(average.empty() && !average.full());
  average.add(4000);
  CHECK(average.mean() == 4000 && !average.full());  // the first reading fills it
  for (int i = 0; i < 63; i++)
    average.add(3000);
  CHECK(average.full());
  CHECK(average.mean() == (4000 + 63 * 3000) / 64);
  average.add(3000);  // the first reading's slot is replaced
  CHECK(average.mean() == 3000);
  for (int i = 0; i < 1000; i++)
    average.add(3700 + (i % 2));
  CHECK(average.mean() == 3700);  // 3700.5, down
}

static void the_power_line() {
  PowerSense sense(1000);
  // On external power: well above 2650 mV.
  sense.update(4095, 3150, 0);
  CHECK(sense.known() && sense.external() && !sense.button());
  // Volume - pressed on external power: the line falls through the battery level to the ground and back. The press is
  // seen; the power is not lost.
  sense.update(1500, 1300, 20);
  CHECK(sense.external());
  sense.update(100, 90, 40);
  CHECK(sense.button() && sense.external());
  sense.update(450, 400, 60);  // between pressed and released: still pressed
  CHECK(sense.button());
  sense.update(4095, 3150, 80);
  CHECK(!sense.button() && sense.external());
  // Unplugged: the battery level, held for a second, means the power is gone.
  sense.update(2000, 1800, 1000);
  CHECK(sense.external());
  sense.update(2000, 1800, 1999);
  CHECK(sense.external());
  sense.update(2000, 1800, 2000);
  CHECK(!sense.external() && !sense.button());
  // On battery, Volume - pressed and let go: the power stays gone, the press is seen.
  sense.update(50, 40, 2100);
  CHECK(sense.button() && !sense.external());
  sense.update(2000, 1800, 2200);
  CHECK(!sense.button() && !sense.external());
  // Plugged in again: at once.
  sense.update(4095, 3150, 2300);
  CHECK(sense.external());

  // At a start on battery the power is known after the first reading of the line, not a second later.
  PowerSense fresh(1000);
  fresh.update(2000, 1800, 5);
  CHECK(fresh.known() && !fresh.external());
  // Volume - held from the start: the power is not known yet.
  PowerSense held(1000);
  held.update(10, 10, 5);
  CHECK(held.button() && !held.known());
}

static void when_to_turn_off() {
  CriticalWatch watch(3000, 10000, 70000);
  // On external power, never.
  CHECK(!watch.update(true, true, true, 2900, 100000));
  // On battery and low since 50 s: held long enough at 65 s, but not 70 s after the start yet.
  CHECK(!watch.update(true, false, true, 2950, 50000));
  CHECK(!watch.update(true, false, true, 2950, 65000));
  CHECK(!watch.update(true, false, true, 2950, 69999));
  CHECK(watch.update(true, false, true, 2950, 70000));
  // Low only from 75 s: past the start's 70 s, but not held for 10 s until 85 s.
  CriticalWatch later(3000, 10000, 70000);
  CHECK(!later.update(true, false, true, 2950, 75000));
  CHECK(!later.update(true, false, true, 2950, 84999));
  CHECK(later.update(true, false, true, 2950, 85000));
  // A reading above the line starts it again.
  CriticalWatch again(3000, 10000, 0);
  CHECK(!again.update(true, false, true, 2990, 1000));
  CHECK(!again.update(true, false, true, 3001, 5000));
  CHECK(!again.update(true, false, true, 2990, 6000));
  CHECK(!again.update(true, false, true, 2990, 15999));
  CHECK(again.update(true, false, true, 2990, 16000));
  // Not with an average made of one reading copied, the power not known, or no battery to speak of.
  CriticalWatch careful(3000, 0, 0);
  CHECK(!careful.update(true, false, false, 2900, 1000));
  CHECK(!careful.update(false, false, true, 2900, 1000));
  CHECK(!careful.update(true, false, true, 100, 1000));
  CHECK(careful.update(true, false, true, 2900, 1000));
}

static void after_a_timer_wake() {
  CHECK(stays_off(1500, 1300));                             // on battery: back to sleep
  CHECK(!stays_off(3500, 2910));                            // the power is back (a unit on its adapter: 2.91 V)
  CHECK(!stays_off(200, 180));                              // Volume - pressed
  CHECK(!stays_off(450, 400));                              // on its way down or up
  CHECK(stays_off(BUTTON_RELEASED_RAW + 1, EXTERNAL_MV));   // the edges, as PowerSense reads them
  CHECK(!stays_off(BUTTON_RELEASED_RAW, EXTERNAL_MV));
  CHECK(!stays_off(BUTTON_RELEASED_RAW + 1, EXTERNAL_MV + 1));
}

int main() {
  the_divider_and_the_percent();
  the_average_of_64();
  the_power_line();
  when_to_turn_off();
  after_a_timer_wake();
  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return 1;
  }
  std::printf("PASS\n");
  return 0;
}
