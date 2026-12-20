// The 1st generation Rest+'s speaker plays left minus right (components/hatch_differential/differential.h).
#include "differential.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace esphome::hatch_differential;

static int failures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      failures++;                                                      \
    }                                                                  \
  } while (0)

static std::vector<uint8_t> pcm16(const std::vector<int16_t> &samples) {
  std::vector<uint8_t> out;
  for (int16_t s : samples) {
    out.push_back(static_cast<uint8_t>(s & 0xFF));
    out.push_back(static_cast<uint8_t>((static_cast<uint16_t>(s) >> 8) & 0xFF));
  }
  return out;
}

static std::vector<int32_t> samples(const std::vector<uint8_t> &bytes, uint8_t width) {
  std::vector<int32_t> out;
  for (size_t i = 0; i + width <= bytes.size(); i += width)
    out.push_back(read_sample(bytes.data() + i, width));
  return out;
}

static void mono_becomes_left_and_its_negative() {
  const auto in = pcm16({1000, -2000, 0, 32767, -32768});
  std::vector<uint8_t> out(in.size() * 2);
  to_differential(in.data(), 1, 2, 5, out.data());
  CHECK((samples(out, 2) == std::vector<int32_t>{1000, -1000, -2000, 2000, 0, 0, 32767, -32767, -32768, 32767}));
}

static void stereo_becomes_its_mean() {
  // The same on both channels (what a mono sound sent as stereo is) gives it whole; opposite channels give nothing.
  const auto in = pcm16({600, 600, 300, -300, 32767, 32767, -32768, -32768, 101, 100});
  std::vector<uint8_t> out(in.size());
  to_differential(in.data(), 2, 2, 5, out.data());
  CHECK((samples(out, 2) == std::vector<int32_t>{600, -600, 0, 0, 32767, -32767, -32768, 32767, 100, -100}));
}

static void one_channel_only() {
  // As the original firmware drives it: the sound on one side, silence on the other (the most negative sample too).
  const auto in = pcm16({600, 600, -32768, -32768, 101, 100});
  std::vector<uint8_t> out(in.size());
  to_differential(in.data(), 2, 2, 3, out.data(), Drive::LEFT);
  CHECK((samples(out, 2) == std::vector<int32_t>{600, 0, -32768, 0, 100, 0}));
  to_differential(in.data(), 2, 2, 3, out.data(), Drive::RIGHT);
  CHECK((samples(out, 2) == std::vector<int32_t>{0, 600, 0, -32768, 0, 100}));
  to_differential(in.data(), 2, 2, 3, out.data(), Drive::DIFFERENTIAL);
  CHECK((samples(out, 2) == std::vector<int32_t>{600, -600, -32768, 32767, 100, -100}));
}

static void wider_samples() {
  // 24-bit, packed in 3 bytes: the sign is the 24th bit.
  uint8_t in24[6] = {0x00, 0x00, 0x80, 0xFF, 0xFF, 0x7F};  // most negative, most positive
  uint8_t out24[12];
  to_differential(in24, 1, 3, 2, out24);
  CHECK((samples(std::vector<uint8_t>(out24, out24 + 12), 3) ==
         std::vector<int32_t>{-8388608, 8388607, 8388607, -8388607}));
  // 32-bit.
  uint8_t in32[8];
  write_sample(in32, 4, INT32_MIN);
  write_sample(in32 + 4, 4, -5);
  uint8_t out32[16];
  to_differential(in32, 1, 4, 2, out32);
  CHECK((samples(std::vector<uint8_t>(out32, out32 + 16), 4) == std::vector<int32_t>{INT32_MIN, INT32_MAX, -5, 5}));
}

// A writer that takes at most `room` bytes a call, as a ring buffer short of space does: part of a frame too.
struct Speaker {
  std::vector<uint8_t> got;
  size_t room{0};
  size_t calls{0};
  size_t operator()(const uint8_t *data, size_t length) {
    calls++;
    const size_t n = length < room ? length : room;
    got.insert(got.end(), data, data + n);
    room -= n;
    return n;
  }
};

static void every_frame_arrives_whole_and_in_order() {
  std::vector<int16_t> sound;
  for (int i = 0; i < 3000; i++)
    sound.push_back(static_cast<int16_t>((i * 37) % 20000 - 10000));
  const auto in = pcm16(sound);
  Packer packer;
  Speaker speaker;
  size_t sent = 0;
  // Room for odd numbers of bytes, so frames are cut in every place; a call with no room takes nothing.
  const size_t rooms[] = {0, 1, 3, 4, 7, 2, 4099, 5, 6, 0, 1001, 3, 2, 9999};
  for (int round = 0; sent < in.size() && round < 1000; round++) {
    speaker.room = rooms[round % (sizeof(rooms) / sizeof(rooms[0]))];
    // A player hands over what it has left, sometimes cut inside a frame.
    size_t offer = in.size() - sent;
    if (round % 3 == 1 && offer > 3)
      offer = offer / 2 | 1;
    sent += packer.play(in.data() + sent, offer, 1, 2, speaker);
  }
  CHECK(sent == in.size());
  speaker.room = 64;
  CHECK(packer.finish_tail(speaker));
  const auto out = samples(speaker.got, 2);
  CHECK(out.size() == sound.size() * 2);
  bool ordered = out.size() == sound.size() * 2;
  for (size_t i = 0; ordered && i < sound.size(); i++)
    ordered = out[2 * i] == sound[i] && out[2 * i + 1] == -sound[i];
  CHECK(ordered);
}

static void nothing_new_until_a_cut_frame_is_finished() {
  const auto in = pcm16({1, 2, 3, 4});
  Packer packer;
  Speaker speaker;
  speaker.room = 5;  // one frame and a byte of the next
  CHECK(packer.play(in.data(), in.size(), 1, 2, speaker) == 4);  // two input frames done with
  CHECK(packer.has_tail());
  speaker.room = 0;
  CHECK(packer.play(in.data() + 4, 4, 1, 2, speaker) == 0);  // the cut frame first: nothing else goes
  speaker.room = 100;
  CHECK(packer.play(in.data() + 4, 4, 1, 2, speaker) == 4);
  CHECK(!packer.has_tail());
  CHECK((samples(speaker.got, 2) == std::vector<int32_t>{1, -1, 2, -2, 3, -3, 4, -4}));
  // A stopped speaker starts again from nothing: a cut frame is forgotten.
  speaker.room = 3;
  packer.play(in.data(), 4, 1, 2, speaker);
  CHECK(packer.has_tail());
  packer.reset();
  CHECK(!packer.has_tail());
}

static void a_long_stream_is_made_in_pieces() {
  // More than the scratch holds: the writer is called once a piece, and stops being called when it is full.
  std::vector<int16_t> sound(5000, 7);
  const auto in = pcm16(sound);
  Packer packer;
  Speaker speaker;
  speaker.room = 1u << 20;
  CHECK(packer.play(in.data(), in.size(), 1, 2, speaker) == in.size());
  CHECK(speaker.calls == (5000 * 4 + Packer::SCRATCH - 1) / Packer::SCRATCH);
  Speaker full;
  full.room = 0;
  CHECK(packer.play(in.data(), in.size(), 1, 2, full) == 0);
  CHECK(full.calls == 1);
}

int main() {
  mono_becomes_left_and_its_negative();
  stereo_becomes_its_mean();
  one_channel_only();
  wider_samples();
  every_frame_arrives_whole_and_in_order();
  nothing_new_until_a_cut_frame_is_finished();
  a_long_stream_is_made_in_pieces();
  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return 1;
  }
  std::printf("PASS\n");
  return 0;
}
