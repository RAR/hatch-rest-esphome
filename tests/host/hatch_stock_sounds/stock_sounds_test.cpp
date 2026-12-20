// The 1st generation Rest+'s own sounds, read and played as its original firmware does
// (components/hatch_stock_sounds/stock_sounds.h).
#include "stock_sounds.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace esphome::hatch_stock_sounds;

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)

// The original's decoder (FUNC 0x40207a90), transcribed instruction by instruction: 14-bit samples.
static int original_mulaw(uint8_t byte) {
  uint32_t a2 = static_cast<uint32_t>(~static_cast<int32_t>(byte));
  uint32_t a8 = a2 & 0xFF;
  bool negative = false;
  if (a2 & 0x80) {
    a8 &= 0x7F;
    negative = true;
  }
  uint32_t a9 = ((static_cast<int32_t>(static_cast<int8_t>(a8)) >> 4) + 5) & 0xFF;
  uint32_t out = (a8 & 0x0F) << (a9 - 4);
  out |= 1u << (a9 - 5);
  out |= 1u << a9;
  out &= 0xFFFF;
  return negative ? 0x21 - static_cast<int>(out) : static_cast<int>(out) - 0x21;
}

static void the_decoder() {
  for (int b = 0; b < 256; b++)
    CHECK(mulaw_to_pcm(static_cast<uint8_t>(b)) == 4 * original_mulaw(static_cast<uint8_t>(b)));
  CHECK(mulaw_to_pcm(0xFF) == 0);  // the codes nearest silence
  CHECK(mulaw_to_pcm(0x7F) == 0);
  CHECK(mulaw_to_pcm(0x80) == 32124);  // the loudest
  CHECK(mulaw_to_pcm(0x00) == -32124);
}

// A chip in memory, with a table written as the original's tools would.
struct Chip {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(64 * 1024, 0xFF);
  int reads = 0;
  bool fail = false;
  void put32(uint32_t at, uint32_t v) {
    for (int i = 0; i < 4; i++)
      bytes[at + i] = static_cast<uint8_t>(v >> (8 * i));
  }
  void entry(uint32_t at, uint32_t address, uint32_t length, uint32_t next, uint32_t rate) {
    put32(at + 0, 0x11111111);
    put32(at + 4, address);
    put32(at + 8, length);
    put32(at + 12, next);
    put32(at + 16, 0x22222222);
    put32(at + 20, rate);
  }
  bool read(uint32_t address, uint8_t *out, size_t length) {
    reads++;
    if (fail || address + length > bytes.size())
      return false;
    std::memcpy(out, bytes.data() + address, length);
    return true;
  }
};

static void the_table() {
  Chip chip;
  chip.put32(8, 0x100);
  chip.entry(0x100, 0x1000, 3000, 0x200, 8000);
  chip.entry(0x200, 0x2000, 5000, 0x180, 16000);
  chip.entry(0x180, 0x4000, 100, 0, 22050);
  Track tracks[MAX_TRACKS];
  auto read = [&](uint32_t a, uint8_t *b, size_t n) { return chip.read(a, b, n); };
  CHECK(read_table(read, tracks, MAX_TRACKS) == 3);
  CHECK(tracks[0].address == 0x1000 && tracks[0].length == 3000 && tracks[0].rate == 8000 && tracks[0].entry == 0x100);
  CHECK(tracks[1].address == 0x2000 && tracks[1].rate == 16000);
  CHECK(tracks[2].entry == 0x180 && tracks[2].rate == 22050);
  CHECK(tracks[0].word0 == 0x11111111 && tracks[0].word16 == 0x22222222);
  CHECK(tracks[0].playable() && tracks[1].playable() && tracks[2].playable());
  CHECK(read_table(read, tracks, 2) == 2);  // no more than asked for

  // A chain that comes back on itself ends where it would repeat.
  chip.entry(0x180, 0x4000, 100, 0x100, 22050);
  CHECK(read_table(read, tracks, MAX_TRACKS) == 3);
  // An entry that makes no sense keeps its place, unplayable; the chain goes on past it.
  chip.entry(0x200, 0x2000, 5000, 0x180, 0);
  chip.entry(0x180, 0x4000, 100, 0, 22050);
  CHECK(read_table(read, tracks, MAX_TRACKS) == 3);
  CHECK(!tracks[1].playable() && tracks[2].playable());
  Track outside{0, CHIP_SIZE - 10, 11, 8000};
  CHECK(!outside.playable());
  Track empty{0, 0x1000, 0, 8000};
  CHECK(!empty.playable());
  // A chip that is blank (erased: all 0xFF) or does not answer has no tracks.
  Chip blank;
  auto read_blank = [&](uint32_t a, uint8_t *b, size_t n) { return blank.read(a, b, n); };
  CHECK(read_table(read_blank, tracks, MAX_TRACKS) == 0);
  blank.fail = true;
  CHECK(read_table(read_blank, tracks, MAX_TRACKS) == 0);
}

static void the_addresses() {
  size_t index = 99;
  CHECK(parse_uri("hatch-stock://0", index) && index == 0);
  CHECK(parse_uri("hatch-stock://11", index) && index == 11);
  CHECK(parse_uri("hatch-stock://63", index) && index == 63);
  CHECK(!parse_uri("hatch-stock://64", index));
  CHECK(!parse_uri("hatch-stock://", index));
  CHECK(!parse_uri("hatch-stock://01", index));
  CHECK(!parse_uri("hatch-stock://1a", index));
  CHECK(!parse_uri("hatch-stock://-1", index));
  CHECK(!parse_uri("hatch-stock://123", index));
  CHECK(!parse_uri("hatch-noise://white", index));
  CHECK(!parse_uri(nullptr, index));
}

static void the_reader_loops() {
  Chip chip;
  // A track of 1200 samples, each its own place's code, so that the order can be seen.
  for (int i = 0; i < 1200; i++)
    chip.bytes[0x1000 + i] = static_cast<uint8_t>(i * 7);
  Track track{0x100, 0x1000, 1200, 8000};
  auto read = [&](uint32_t a, uint8_t *b, size_t n) { return chip.read(a, b, n); };
  TrackReader reader;
  reader.start(track);
  bool same = true;
  for (int i = 0; i < 3 * 1200; i++)
    same &= reader.next(read) == mulaw_to_pcm(static_cast<uint8_t>((i % 1200) * 7));
  CHECK(same);
  CHECK(chip.reads == 9);  // 512 + 512 + 176, three times over
  CHECK(!reader.failed());
  chip.fail = true;
  for (int i = 0; i < 2000; i++)
    reader.next(read);
  CHECK(reader.failed() && reader.next(read) == 0);
  Track nothing{0x100, 0x1000, 0, 8000};
  reader.start(nothing);
  CHECK(reader.failed() && reader.next(read) == 0);
}

static void the_resampler() {
  // 8 kHz to 48 kHz: six frames for each sample, on the line between them.
  int16_t value = 0;
  auto ramp = [&]() {
    const int16_t v = value;
    value = static_cast<int16_t>(value + 60);
    return v;
  };
  Resampler up;
  up.start(8000, ramp);
  bool line = true;
  for (int i = 0; i < 600; i++)
    line &= up.next(ramp) == i * 10;
  CHECK(line);

  // 32 kHz: two frames for three samples, and no drift: 48000 frames take exactly 32000 samples.
  int taken = 0;
  auto count = [&]() {
    taken++;
    return static_cast<int16_t>(0);
  };
  Resampler two_thirds;
  two_thirds.start(32000, count);
  taken = 0;
  for (int i = 0; i < 48000; i++)
    two_thirds.next(count);
  CHECK(taken == 32000);
  // 22050 Hz: 48000 frames take exactly 22050 samples.
  Resampler odd;
  odd.start(22050, count);
  taken = 0;
  for (int i = 0; i < 48000; i++)
    odd.next(count);
  CHECK(taken == 22050);
  // 48 kHz is the samples as they are.
  value = 0;
  Resampler same_rate;
  same_rate.start(48000, ramp);
  bool same = true;
  for (int i = 0; i < 100; i++)
    same &= same_rate.next(ramp) == i * 60;
  CHECK(same);
  // The loudest swing stays in range.
  bool high = true;
  auto swing = [&]() {
    high = !high;
    return static_cast<int16_t>(high ? 32124 : -32124);
  };
  Resampler wide;
  wide.start(11025, swing);
  bool in_range = true;
  for (int i = 0; i < 10000; i++) {
    const int v = wide.next(swing);
    in_range &= v >= -32124 && v <= 32124;
  }
  CHECK(in_range);
}

int main() {
  the_decoder();
  the_table();
  the_addresses();
  the_reader_loops();
  the_resampler();
  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return 1;
  }
  std::printf("PASS\n");
  return 0;
}
