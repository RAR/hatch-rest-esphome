#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ESP32

#include "esphome/components/audio/audio.h"
#include "esphome/components/media_source/media_source.h"
#include "esphome/core/component.h"

#include <driver/spi_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <string>

#include "stock_sounds.h"

namespace esphome::hatch_stock_sounds {

/// The 1st generation Rest+'s own sounds, played from its W25Q128 flash chip (stock_sounds.h): hatch-stock://N, the
/// original's track N, in a loop until stopped. The chip is only ever read: the commands this sends are Read Data,
/// Read JEDEC ID and Release Power-down, nothing that writes or erases.
class HatchStockSounds final : public Component, public media_source::MediaSource {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  bool play_uri(const std::string &uri) override;
  void handle_command(media_source::MediaSourceCommand command) override;
  bool can_handle(const std::string &uri) const override;

  void set_pins(int clk, int mosi, int miso, int cs) {
    this->clk_ = clk;
    this->mosi_ = mosi;
    this->miso_ = miso;
    this->cs_ = cs;
  }
  void set_frequency(uint32_t hz) { this->frequency_ = hz; }
  void set_dump_port(uint16_t port) { this->dump_port_ = port; }

  /// What is playing ("" when nothing): for the Hatch to start it again after a restart.
  const std::string &current_uri() const { return this->uri_; }
  size_t track_count() const { return this->track_count_; }
  const Track &track(size_t index) const { return this->tracks_[index]; }

  /// Reads the chip (from any task): false if it is not there or a transfer fails.
  bool read(uint32_t address, uint8_t *out, size_t length);

 protected:
  bool transfer_(uint8_t command, uint32_t address, int address_bits, uint8_t *out, size_t length);
  static void task_(void *arg);
  void run_();
  static void dump_task_(void *arg);
  void dump_();

  static constexpr size_t FRAMES = 480;  // 10 ms at 48 kHz
  // Sent as stereo, the same sample twice: ESP32's I2S speaker plays 16-bit mono at half speed (esphome/README.md).
  static constexpr uint8_t CHANNELS = 2;
  static constexpr size_t CHUNK = 4096;  // the most one transfer reads

  int clk_{14}, mosi_{13}, miso_{34}, cs_{15};
  uint32_t frequency_{10000000};
  uint16_t dump_port_{0};

  spi_device_handle_t device_{nullptr};
  SemaphoreHandle_t lock_{nullptr};
  uint8_t *dma_{nullptr};
  uint8_t jedec_[3]{};
  uint8_t device_id_{0};
  uint32_t read_errors_{0};

  Track tracks_[MAX_TRACKS];
  size_t track_count_{0};

  TaskHandle_t task_handle_{nullptr};
  std::atomic<bool> stop_{false};
  std::atomic<bool> pause_{false};
  std::atomic<bool> finished_{false};
  Track playing_;
  std::string uri_;
  TrackReader reader_;
  Resampler resampler_;
  int16_t buffer_[FRAMES * CHANNELS]{};
};

}  // namespace esphome::hatch_stock_sounds

#endif  // USE_ESP32
