#pragma once
// The 1st generation Rest+'s own sounds, as its original firmware (3.1.375) keeps them in the W25Q128 flash chip on
// its HSPI bus and plays them: plain C++ so that the host tests run the same code as the Hatch.
//
//   0x000000  header, 12 bytes: at +8 the address of the first track's entry
//   entry     24 bytes, little-endian: +4 the sound's address, +8 its length in bytes, +12 the next entry's address
//             (0: none), +20 its sample rate in Hz; +0 and +16 are not read by the original's player
//   sound     8-bit G.711 mu-law, mono, played in a loop
//
// The original walks the chain to the track's place in it (its first track is 0), reads 1 KB at a time with Fast
// Read (0x0B), decodes each byte, holds it for as many 32 kHz frames as its rate calls for, and starts again at the
// end. Here the sound is read the same way, and interpolated to the player's 48 kHz instead of held.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace esphome::hatch_stock_sounds {

static constexpr uint32_t CHIP_SIZE = 16u * 1024u * 1024u;  // W25Q128
static constexpr size_t HEADER_SIZE = 12;
static constexpr size_t ENTRY_SIZE = 24;
static constexpr size_t MAX_TRACKS = 64;
static constexpr uint32_t MIN_RATE = 4000;
static constexpr uint32_t MAX_RATE = 48000;
static constexpr uint32_t OUTPUT_RATE = 48000;
static constexpr const char *URI_SCHEME = "hatch-stock://";

inline uint32_t le32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}

/// G.711 mu-law to 16-bit PCM: four times the original's 14-bit decoding, bit for bit.
inline int16_t mulaw_to_pcm(uint8_t byte) {
  const uint8_t u = static_cast<uint8_t>(~byte);
  const int exponent = (u >> 4) & 0x07;
  const int magnitude = (((u & 0x0F) << 3) + 0x84) << exponent;
  return static_cast<int16_t>((u & 0x80) ? (0x84 - magnitude) : (magnitude - 0x84));
}

struct Track {
  uint32_t entry{0};    // where its entry is
  uint32_t address{0};  // the sound
  uint32_t length{0};   // bytes (= samples)
  uint32_t rate{0};     // Hz
  uint32_t word0{0};    // the two words the original's player does not read
  uint32_t word16{0};
  bool playable() const {
    return this->length > 0 && this->address < CHIP_SIZE && this->length <= CHIP_SIZE - this->address &&
           this->rate >= MIN_RATE && this->rate <= MAX_RATE;
  }
};

/// The track table, read through `read(address, buffer, length) -> bool`: every entry of the chain in order (the
/// original's numbering), up to `max`. Stops at the end of the chain, an entry outside the chip, one already seen (a
/// loop), or a read that fails. Returns how many were read; an entry that is read but makes no sense is kept (its
/// place in the numbering counts) and is not playable.
template<typename Read> size_t read_table(Read &&read, Track *tracks, size_t max) {
  uint8_t header[HEADER_SIZE];
  if (!read(0, header, sizeof(header)))
    return 0;
  uint32_t next = le32(header + 8);
  size_t count = 0;
  while (count < max && next != 0 && next != 0xFFFFFFFFu && next <= CHIP_SIZE - ENTRY_SIZE) {
    for (size_t i = 0; i < count; i++) {
      if (tracks[i].entry == next)
        return count;
    }
    uint8_t entry[ENTRY_SIZE];
    if (!read(next, entry, sizeof(entry)))
      break;
    Track &track = tracks[count++];
    track.entry = next;
    track.word0 = le32(entry + 0);
    track.address = le32(entry + 4);
    track.length = le32(entry + 8);
    track.word16 = le32(entry + 16);
    track.rate = le32(entry + 20);
    next = le32(entry + 12);
  }
  return count;
}

/// The track a hatch-stock:// address names (hatch-stock://3: the fourth in the chain), false for anything else.
inline bool parse_uri(const char *uri, size_t &index) {
  const size_t scheme = std::strlen(URI_SCHEME);
  if (uri == nullptr || std::strncmp(uri, URI_SCHEME, scheme) != 0)
    return false;
  const char *digits = uri + scheme;
  if (*digits < '0' || *digits > '9' || (digits[0] == '0' && digits[1] != 0) || std::strlen(digits) > 2)
    return false;
  char *end = nullptr;
  const unsigned long value = std::strtoul(digits, &end, 10);
  if (end == nullptr || *end != 0 || value >= MAX_TRACKS)
    return false;
  index = static_cast<size_t>(value);
  return true;
}

/// A track's samples in order, without end: read a block at a time through `read`, and from its start again after
/// its last sample.
class TrackReader {
 public:
  static constexpr size_t BLOCK = 512;

  void start(const Track &track) {
    this->track_ = track;
    this->position_ = 0;
    this->filled_ = 0;
    this->used_ = 0;
    this->failed_ = !track.playable();
  }

  /// The next sample (silence once a read has failed).
  template<typename Read> int16_t next(Read &&read) {
    if (this->used_ == this->filled_) {
      const uint32_t left = this->track_.length - this->position_;
      const size_t n = left < BLOCK ? left : BLOCK;
      if (this->failed_ || !read(this->track_.address + this->position_, this->block_, n)) {
        this->failed_ = true;
        return 0;
      }
      this->filled_ = n;
      this->used_ = 0;
      this->position_ += n;
      if (this->position_ == this->track_.length)
        this->position_ = 0;
    }
    return mulaw_to_pcm(this->block_[this->used_++]);
  }

  bool failed() const { return this->failed_; }

 protected:
  Track track_;
  uint32_t position_{0};
  size_t filled_{0};
  size_t used_{0};
  bool failed_{false};
  uint8_t block_[BLOCK]{};
};

/// From a track's rate to the player's: each output frame lies between two input samples, at a place counted exactly
/// in 1/48000 s (no drift), and is drawn on the straight line between them.
class Resampler {
 public:
  template<typename Next> void start(uint32_t rate, Next &&next) {
    this->rate_ = rate;
    this->acc_ = 0;
    this->cur_ = next();
    this->nxt_ = next();
  }

  template<typename Next> int16_t next(Next &&next) {
    const int32_t out = this->cur_ + static_cast<int32_t>(static_cast<int64_t>(this->nxt_ - this->cur_) *
                                                          static_cast<int64_t>(this->acc_) / OUTPUT_RATE);
    this->acc_ += this->rate_;
    while (this->acc_ >= OUTPUT_RATE) {
      this->acc_ -= OUTPUT_RATE;
      this->cur_ = this->nxt_;
      this->nxt_ = next();
    }
    return static_cast<int16_t>(out);
  }

 protected:
  uint32_t rate_{OUTPUT_RATE};
  uint32_t acc_{0};
  int32_t cur_{0};
  int32_t nxt_{0};
};

}  // namespace esphome::hatch_stock_sounds
