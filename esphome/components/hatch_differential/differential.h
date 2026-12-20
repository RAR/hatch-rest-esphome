#pragma once
// The 1st generation Rest+ drives its amplifier (HT8691) from the difference of the DAC's (PT8211's) two outputs: the
// speaker plays left minus right. So the same sound on both channels cancels (thin, quiet, no bass), and of a stereo
// recording only what differs between the channels is heard (hollow). Found by ear on a unit: the same noise sent as
// left = right, left = -right, left only and right only; left = -right was much the fullest, left only and right only
// the same.
//
// What is sent instead: every frame becomes the mean of its channels on the left and its negative on the right, so
// the speaker gets twice the mono sound. Arithmetic only (no ESPHome), for the host test.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace esphome::hatch_differential {

/// A little-endian signed sample of `width` bytes (2, 3 or 4).
inline int32_t read_sample(const uint8_t *p, uint8_t width) {
  uint32_t u = 0;
  for (uint8_t i = 0; i < width; i++)
    u |= static_cast<uint32_t>(p[i]) << (8 * i);
  if (width < 4) {
    const uint32_t sign = 1u << (8 * width - 1);
    if (u & sign)
      u |= ~((sign << 1) - 1);
  }
  return static_cast<int32_t>(u);
}

inline void write_sample(uint8_t *p, uint8_t width, int32_t value) {
  const auto u = static_cast<uint32_t>(value);
  for (uint8_t i = 0; i < width; i++)
    p[i] = static_cast<uint8_t>(u >> (8 * i));
}

/// How the mono sound reaches the DAC's two outputs. DIFFERENTIAL: on the left, and its negative on the right (twice the
/// sound across the speaker). LEFT or RIGHT: on one only, silence on the other, as the original firmware does.
enum class Drive : uint8_t { DIFFERENTIAL, LEFT, RIGHT };

/// `frames` frames of `channels` samples in; as many frames of two out: the channels' mean, then its negative (the most
/// negative sample has no negative of its size: it gives the most positive one), or the mean on one side only.
inline void to_differential(const uint8_t *in, uint8_t channels, uint8_t width, size_t frames, uint8_t *out,
                            Drive drive = Drive::DIFFERENTIAL) {
  const int32_t most = width >= 4 ? INT32_MAX : static_cast<int32_t>((1u << (8 * width - 1)) - 1);
  for (size_t f = 0; f < frames; f++) {
    int64_t sum = 0;
    for (uint8_t c = 0; c < channels; c++, in += width)
      sum += read_sample(in, width);
    const auto mono = static_cast<int32_t>(sum / channels);
    write_sample(out, width, drive == Drive::RIGHT ? 0 : mono);
    write_sample(out + width, width,
                 drive == Drive::DIFFERENTIAL ? (mono < -most ? most : -mono) : drive == Drive::RIGHT ? mono : 0);
    out += 2 * width;
  }
}

/// Turns what a player hands over into differential frames and gives them to a writer that may take only part of
/// them, down to part of a frame. Whole frames reach the writer in order: a frame it took only part of is finished
/// first, before anything else, so left and right never trade places.
class Packer {
 public:
  static constexpr size_t SCRATCH = 2048;  // bytes of output made at a time: 512 frames of 16-bit, 256 of 32-bit

  /// Forgets a part-written frame: for a stream that starts again from nothing (the speaker was stopped).
  void reset() { this->tail_off_ = this->tail_len_ = 0; }
  bool has_tail() const { return this->tail_off_ < this->tail_len_; }

  /// `write(const uint8_t *, size_t)` returns how many bytes it took. Returns how many input bytes are done with: those
  /// of every frame given to the writer whole, and of a frame it took part of (the rest of that one is kept). A part of
  /// an input frame at the end is left for the next call.
  template<typename Write>
  size_t play(const uint8_t *data, size_t length, uint8_t channels, uint8_t width, Write &&write,
              Drive drive = Drive::DIFFERENTIAL) {
    if (!this->finish_tail(write))
      return 0;
    const size_t in_frame = static_cast<size_t>(channels) * width;
    const size_t out_frame = 2 * static_cast<size_t>(width);
    if (in_frame == 0)
      return 0;
    size_t used = 0;
    while (length - used >= in_frame) {
      const size_t frames = std::min((length - used) / in_frame, SCRATCH / out_frame);
      to_differential(data + used, channels, width, frames, this->scratch_, drive);
      const size_t bytes = frames * out_frame;
      const size_t taken = write(static_cast<const uint8_t *>(this->scratch_), bytes);
      const size_t whole = taken / out_frame;
      const size_t part = taken % out_frame;
      used += whole * in_frame;
      if (part != 0) {
        this->tail_len_ = out_frame - part;
        this->tail_off_ = 0;
        std::memcpy(this->tail_, this->scratch_ + whole * out_frame + part, this->tail_len_);
        used += in_frame;
        break;
      }
      if (taken < bytes)
        break;
    }
    return used;
  }

  /// Gives the writer the rest of a part-written frame; true when there is none left.
  template<typename Write> bool finish_tail(Write &&write) {
    if (this->has_tail())
      this->tail_off_ += write(static_cast<const uint8_t *>(this->tail_ + this->tail_off_),
                               this->tail_len_ - this->tail_off_);
    return !this->has_tail();
  }

 protected:
  uint8_t scratch_[SCRATCH]{};
  uint8_t tail_[8]{};
  size_t tail_off_{0};
  size_t tail_len_{0};
};

}  // namespace esphome::hatch_differential
