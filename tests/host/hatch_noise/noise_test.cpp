// The sounds hatch_noise makes (noise_math.h): the addresses it answers, a level that is about the same for each, the
// colours' character, the fade-in, and no runaway values over a long run.
#include "noise_math.h"
#include <cassert>
#include <cmath>
#include <vector>

using namespace esphome::hatch_noise;

static std::vector<int16_t> make(Colour colour, size_t seconds, uint32_t seed = 12345) {
  NoiseGenerator g;
  g.start(colour, SAMPLE_RATE, seed);
  std::vector<int16_t> out(seconds * SAMPLE_RATE);
  for (size_t i = 0; i < out.size(); i += 480) g.fill(out.data() + i, 480);
  return out;
}
static double rms(const std::vector<int16_t> &v, size_t from = 0, size_t to = 0) {
  if (to == 0) to = v.size();
  double sum = 0;
  for (size_t i = from; i < to; i++) sum += double(v[i]) * v[i];
  return std::sqrt(sum / double(to - from)) / 32768.0;
}
// How much of the sound is in its fast changes: about 1.4 for white noise, far less for the darker ones.
static double roughness(const std::vector<int16_t> &v) {
  double sum = 0;
  for (size_t i = 1; i < v.size(); i++) { double d = double(v[i]) - v[i - 1]; sum += d * d; }
  return std::sqrt(sum / double(v.size() - 1)) / 32768.0 / rms(v);
}

int main() {
  Colour c;
  assert(parse_uri("hatch-noise://white", c) && c == Colour::WHITE);
  assert(parse_uri("hatch-noise://pink", c) && c == Colour::PINK);
  assert(parse_uri("hatch-noise://brown", c) && c == Colour::BROWN);
  assert(parse_uri("hatch-noise://ocean", c) && c == Colour::OCEAN);
  assert(!parse_uri("hatch-noise://", c) && !parse_uri("hatch-noise://rain", c) && !parse_uri("http://x/white", c));
  assert(!parse_uri("hatch-noise://whitey", c) && !parse_uri(nullptr, c));

  const Colour all[] = {Colour::WHITE, Colour::PINK, Colour::BROWN, Colour::OCEAN};
  double level[4];
  for (int i = 0; i < 4; i++) {
    auto v = make(all[i], 30);
    level[i] = rms(v, SAMPLE_RATE / 10);
    // About -15 dBFS each (0.18), within a few dB of one another.
    assert(level[i] > 0.12 && level[i] < 0.24);
    // It fades in: the first sample is silent, and the first millisecond quieter than the rest.
    assert(v[0] == 0 && rms(v, 0, SAMPLE_RATE / 1000) < level[i] / 4);
  }
  // White is the roughest, pink less, brown least.
  const double white = roughness(make(Colour::WHITE, 5)), pink = roughness(make(Colour::PINK, 5)),
               brown = roughness(make(Colour::BROWN, 5));
  assert(white > 1.3 && white < 1.5);
  assert(pink < white * 0.8 && brown < pink * 0.5);
  // The ocean swells: over a minute, its loudest second is several times its quietest.
  {
    auto v = make(Colour::OCEAN, 60);
    double lo = 1, hi = 0;
    for (size_t s = 1; s < 60; s++) {
      double r = rms(v, s * SAMPLE_RATE, (s + 1) * SAMPLE_RATE);
      lo = std::min(lo, r);
      hi = std::max(hi, r);
    }
    assert(hi > 4 * lo);
  }
  // The same seed, the same sound; another seed, another.
  assert(make(Colour::PINK, 1, 7) == make(Colour::PINK, 1, 7));
  assert(make(Colour::PINK, 1, 7) != make(Colour::PINK, 1, 8));
  // Ten minutes of brown noise (a running sum) stays in range and does not stick at the rails.
  {
    auto v = make(Colour::BROWN, 600);
    size_t clipped = 0;
    for (int16_t s : v) clipped += (s == 32767 || s == -32767);
    assert(clipped < v.size() / 10000);
    assert(rms(v, v.size() - 30 * SAMPLE_RATE) < 0.3);
  }
  return 0;
}
