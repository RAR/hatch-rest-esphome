#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ESP32

#include "esphome/components/audio/audio.h"
#include "esphome/components/media_source/media_source.h"
#include "esphome/core/component.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <string>

#include "noise_math.h"

namespace esphome::hatch_noise {

/// A media source that makes its sound itself (noise_math.h): hatch-noise://white, pink, brown or ocean, without end
/// until it is stopped. A task of its own fills a small buffer and hands it to the player, which waits while the
/// speaker is full; pausing holds the task.
class HatchNoiseSource final : public Component, public media_source::MediaSource {
 public:
  void setup() override { this->disable_loop(); }
  void loop() override;
  void dump_config() override;

  bool play_uri(const std::string &uri) override;
  void handle_command(media_source::MediaSourceCommand command) override;
  bool can_handle(const std::string &uri) const override;

  /// What is playing ("" when nothing): for the Hatch to start it again after a restart.
  const std::string &current_uri() const { return this->uri_; }

 protected:
  static void task_(void *arg);
  void run_();

  static constexpr size_t FRAMES = 480;  // 10 ms at 48 kHz
  // Sent as stereo, the same sample twice: ESP32's I2S speaker plays 16-bit mono at half speed (esphome/README.md).
  static constexpr uint8_t CHANNELS = 2;

  TaskHandle_t task_handle_{nullptr};
  std::atomic<bool> stop_{false};
  std::atomic<bool> pause_{false};
  std::atomic<bool> finished_{false};
  Colour colour_{Colour::WHITE};
  std::string uri_;
  NoiseGenerator generator_;
  int16_t buffer_[FRAMES * CHANNELS]{};
};

}  // namespace esphome::hatch_noise

#endif  // USE_ESP32
