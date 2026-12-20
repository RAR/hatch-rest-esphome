#pragma once

#ifdef USE_ESP32

#include <atomic>

#include "esphome/components/speaker/speaker.h"
#include "esphome/core/component.h"

#include "differential.h"

namespace esphome::hatch_differential {

/// A speaker in front of the I2S speaker for a board whose amplifier plays left minus right (differential.h): what it is
/// given (mono or stereo) goes on as two channels, the mono sound and its negative, at the same rate and sample size.
/// Volume, mute, pause and the played-frames callback pass through; frames are not added or dropped, so the
/// callback's counts are the player's.
class DifferentialSpeaker : public Component, public speaker::Speaker {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  size_t play(const uint8_t *data, size_t length, TickType_t ticks_to_wait) override;
  size_t play(const uint8_t *data, size_t length) override { return this->play(data, length, 0); }

  void start() override;
  void stop() override;
  void finish() override;

  void set_pause_state(bool pause_state) override { this->output_->set_pause_state(pause_state); }
  bool get_pause_state() const override { return this->output_->get_pause_state(); }
  bool has_buffered_data() const override { return this->packer_.has_tail() || this->output_->has_buffered_data(); }

  void set_volume(float volume) override;
  void set_mute_state(bool mute_state) override;

  void set_output_speaker(speaker::Speaker *output) { this->output_ = output; }
  /// Differential (the default), or one channel only as the original firmware drives it; from any task.
  void set_drive(Drive drive) { this->drive_.store(drive); }
  Drive get_drive() const { return this->drive_.load(); }

 protected:
  speaker::Speaker *output_{nullptr};
  Packer packer_;
  /// The input format the output was last set up for (the player sets this speaker's own, then plays); the output's
  /// own is checked as well, so a first stream in the default format is not missed.
  audio::AudioStreamInfo input_info_;
  /// A stop asked for from the main loop, done by the next play() (which runs in the player's task).
  std::atomic<bool> reset_{false};
  std::atomic<Drive> drive_{Drive::DIFFERENTIAL};
};

}  // namespace esphome::hatch_differential

#endif  // USE_ESP32
