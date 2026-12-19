#pragma once
// The sounds hatch_noise makes, sample by sample: plain C++ so that the host tests run the same code as the Hatch.
//
//   white  every frequency alike (a hiss)
//   pink   each octave alike: Paul Kellet's refined filter over white noise (a steady "shhh", softer than white)
//   brown  a leaky running sum of white noise: deep, a rumble or a far-off waterfall
//   ocean  low-passed white noise under a slow swell: waves of 7 to 12 seconds that open up as they come in
//
// Each is set to about the same loudness (an RMS of about -15 dBFS, room left for the peaks), so that changing from one
// to another does not jump; the player's volume does the rest. A sound fades in over its first 30 ms (no click).
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace esphome::hatch_noise {

enum class Colour : uint8_t { WHITE, PINK, BROWN, OCEAN };

static constexpr const char *URI_SCHEME = "hatch-noise://";
static constexpr uint32_t SAMPLE_RATE = 48000;

/// The colour a hatch-noise:// address names, false for anything else.
inline bool parse_uri(const char *uri, Colour &colour) {
  const size_t scheme = std::strlen(URI_SCHEME);
  if (uri == nullptr || std::strncmp(uri, URI_SCHEME, scheme) != 0)
    return false;
  static const struct {
    const char *name;
    Colour colour;
  } NAMES[] = {{"white", Colour::WHITE}, {"pink", Colour::PINK}, {"brown", Colour::BROWN}, {"ocean", Colour::OCEAN}};
  for (const auto &entry : NAMES) {
    if (std::strcmp(uri + scheme, entry.name) == 0) {
      colour = entry.colour;
      return true;
    }
  }
  return false;
}

class NoiseGenerator {
 public:
  void start(Colour colour, uint32_t sample_rate, uint32_t seed) {
    *this = NoiseGenerator();
    colour_ = colour;
    rate_ = sample_rate == 0 ? SAMPLE_RATE : sample_rate;
    state_ = seed != 0 ? seed : 0x9E3779B9u;
    ramp_step_ = 1.0f / (0.030f * static_cast<float>(rate_));
    new_wave_();
  }

  /// The next `frames` samples, mono, 16 bits.
  void fill(int16_t *out, size_t frames) {
    for (size_t i = 0; i < frames; i++) {
      float v = this->next_();
      if (ramp_ < 1.0f) {
        v *= ramp_;
        ramp_ += ramp_step_;
      }
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      out[i] = static_cast<int16_t>(std::lrintf(v * 32767.0f));
    }
  }

 protected:
  // xorshift32, scaled to [-1, 1): cheap, and plenty for noise.
  float white_() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return static_cast<float>(static_cast<int32_t>(state_)) * (1.0f / 2147483648.0f);
  }
  float uniform01_() { return 0.5f * (this->white_() + 1.0f); }

  void new_wave_() { wave_step_ = 1.0f / ((7.0f + 5.0f * this->uniform01_()) * static_cast<float>(rate_)); }

  float next_() {
    const float w = this->white_();
    switch (colour_) {
      case Colour::WHITE:
        return w * 0.31f;
      case Colour::PINK: {
        b_[0] = 0.99886f * b_[0] + w * 0.0555179f;
        b_[1] = 0.99332f * b_[1] + w * 0.0750759f;
        b_[2] = 0.96900f * b_[2] + w * 0.1538520f;
        b_[3] = 0.86650f * b_[3] + w * 0.3104856f;
        b_[4] = 0.55000f * b_[4] + w * 0.5329522f;
        b_[5] = -0.7616f * b_[5] - w * 0.0168980f;
        const float pink = b_[0] + b_[1] + b_[2] + b_[3] + b_[4] + b_[5] + b_[6] + w * 0.5362f;
        b_[6] = w * 0.115926f;
        return pink * 0.10f;
      }
      case Colour::BROWN:
        brown_ = (brown_ + 0.02f * w) / 1.02f;
        return brown_ * 3.1f;
      case Colour::OCEAN: {
        // A raised cosine for each wave: quiet (0.15) between waves, full at the crest; the filter opens with it
        // (about 230 Hz between waves, 1.9 kHz at the crest), so a wave hisses as it breaks.
        const float envelope = 0.15f + 0.85f * 0.5f * (1.0f - std::cos(6.2831853f * phase_));
        const float a = 0.03f + 0.22f * envelope;
        lowpass_ += a * (w - lowpass_);
        phase_ += wave_step_;
        if (phase_ >= 1.0f) {
          phase_ -= 1.0f;
          this->new_wave_();
        }
        return lowpass_ * envelope * 1.25f;
      }
    }
    return 0.0f;
  }

  Colour colour_{Colour::WHITE};
  uint32_t rate_{SAMPLE_RATE};
  uint32_t state_{0x9E3779B9u};
  float ramp_{0.0f}, ramp_step_{0.0f};
  float b_[7]{};
  float brown_{0.0f};
  float lowpass_{0.0f}, phase_{0.0f}, wave_step_{0.0f};
};

}  // namespace esphome::hatch_noise
