#include "differential_speaker.h"

#ifdef USE_ESP32

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::hatch_differential {

static const char *const TAG = "hatch_differential";

// How long finish() waits for room for the rest of a part-written frame (a few bytes: the output drains them in
// well under a millisecond).
static constexpr uint32_t TAIL_WAIT_MS = 5;

void DifferentialSpeaker::setup() {
  // The output plays the same frames this speaker was given (one out per one in): its counts are this speaker's.
  this->output_->add_audio_output_callback([this](uint32_t frames, int64_t timestamp) {
    this->audio_output_callback_.call(frames, timestamp);
  });
}

void DifferentialSpeaker::dump_config() {
  ESP_LOGCONFIG(TAG, "Differential speaker: mono on the left, its negative on the right (the amplifier plays L-R)");
}

// THREAD CONTEXT: the main loop. The output's state, as the player would see it with the output alone (the output
// starts and stops in its own task, so it reads stopped for a moment after start() too). The two states that
// is_running() and is_stopped() do not tell apart are this speaker's own: what it was last asked to do.
void DifferentialSpeaker::loop() {
  if (this->output_->is_running()) {
    this->state_ = speaker::STATE_RUNNING;
  } else if (this->output_->is_stopped()) {
    this->state_ = speaker::STATE_STOPPED;
  } else if (this->state_ == speaker::STATE_RUNNING) {
    this->state_ = speaker::STATE_STOPPING;
  } else if (this->state_ == speaker::STATE_STOPPED) {
    this->state_ = speaker::STATE_STARTING;
  }
}

void DifferentialSpeaker::start() {
  if (this->state_ == speaker::STATE_STOPPED)
    this->state_ = speaker::STATE_STARTING;
  this->output_->start();
}

void DifferentialSpeaker::stop() {
  this->reset_.store(true);
  if (this->state_ != speaker::STATE_STOPPED)
    this->state_ = speaker::STATE_STOPPING;
  this->output_->stop();
}

void DifferentialSpeaker::finish() {
  // The player is done writing: the rest of a part-written frame, if any, goes before the output drains.
  if (this->packer_.has_tail()) {
    this->packer_.finish_tail([this](const uint8_t *data, size_t length) {
      return this->output_->play(data, length, pdMS_TO_TICKS(TAIL_WAIT_MS));
    });
  }
  if (this->state_ != speaker::STATE_STOPPED)
    this->state_ = speaker::STATE_STOPPING;
  this->output_->finish();
}

void DifferentialSpeaker::set_volume(float volume) {
  speaker::Speaker::set_volume(volume);
  this->output_->set_volume(volume);
}

void DifferentialSpeaker::set_mute_state(bool mute_state) {
  speaker::Speaker::set_mute_state(mute_state);
  this->output_->set_mute_state(mute_state);
}

// THREAD CONTEXT: the player's (media source's) task.
size_t DifferentialSpeaker::play(const uint8_t *data, size_t length, TickType_t ticks_to_wait) {
  if (this->reset_.exchange(false))
    this->packer_.reset();
  const audio::AudioStreamInfo in = this->audio_stream_info_;
  const audio::AudioStreamInfo out(in.get_bits_per_sample(), 2, in.get_sample_rate());
  if (in != this->input_info_ || this->output_->get_audio_stream_info() != out) {
    // A new format: the output restarts for it, and nothing of the old one is owed to it.
    this->input_info_ = in;
    this->packer_.reset();
    this->output_->set_audio_stream_info(out);
  }
  const uint8_t width = in.samples_to_bytes(1);
  return this->packer_.play(
      data, length, in.get_channels(), width,
      [this, &ticks_to_wait](const uint8_t *d, size_t n) {
        const size_t taken = this->output_->play(d, n, ticks_to_wait);
        ticks_to_wait = 0;  // the player's wait is spent once
        return taken;
      },
      this->drive_.load());
}

}  // namespace esphome::hatch_differential

#endif  // USE_ESP32
