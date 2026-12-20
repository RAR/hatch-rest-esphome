#include "hatch_stock_sounds.h"

#ifdef USE_ESP32

#include "esphome/components/network/util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <driver/rtc_io.h>
#include <esp_heap_caps.h>
#include <lwip/sockets.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace esphome::hatch_stock_sounds {

static const char *const TAG = "hatch_stock_sounds";

// The W25Q128's commands this sends: none of them writes, erases or changes a setting.
static constexpr uint8_t CMD_READ_DATA = 0x03;
static constexpr uint8_t CMD_JEDEC_ID = 0x9F;
static constexpr uint8_t CMD_RELEASE_POWER_DOWN = 0xAB;  // with three dummy bytes, answers the device ID

static constexpr uint32_t WRITE_TIMEOUT_MS = 50;
static constexpr uint32_t PAUSE_POLL_MS = 20;
static constexpr uint32_t TASK_STACK = 4096;
static constexpr UBaseType_t TASK_PRIORITY = 2;  // as ESPHome's own sources
static constexpr uint32_t FADE_FRAMES = OUTPUT_RATE * 30 / 1000;  // 30 ms in: no click at the start

void HatchStockSounds::setup() {
  this->disable_loop();
  // hatch_gen1_power's sleep isolates the chip select (as the original's does): held, and given to the RTC. Taken back.
  const auto cs = static_cast<gpio_num_t>(this->cs_);
  if (rtc_gpio_is_valid_gpio(cs)) {
    rtc_gpio_hold_dis(cs);
    rtc_gpio_deinit(cs);
  }
  this->lock_ = xSemaphoreCreateMutex();
  this->dma_ = static_cast<uint8_t *>(heap_caps_malloc(CHUNK, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (this->lock_ == nullptr || this->dma_ == nullptr) {
    ESP_LOGE(TAG, "Out of memory");
    this->mark_failed();
    return;
  }
  spi_bus_config_t bus{};
  bus.mosi_io_num = this->mosi_;
  bus.miso_io_num = this->miso_;
  bus.sclk_io_num = this->clk_;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = CHUNK;
  esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "SPI bus: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }
  spi_device_interface_config_t device{};
  device.command_bits = 8;
  device.address_bits = 24;
  device.mode = 0;
  device.clock_speed_hz = static_cast<int>(this->frequency_);
  device.spics_io_num = this->cs_;
  device.queue_size = 1;
  device.flags = SPI_DEVICE_HALFDUPLEX;
  err = spi_bus_add_device(SPI2_HOST, &device, &this->device_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "SPI device: %s", esp_err_to_name(err));
    this->device_ = nullptr;
    this->mark_failed();
    return;
  }

  xSemaphoreTake(this->lock_, portMAX_DELAY);
  this->transfer_(CMD_RELEASE_POWER_DOWN, 0, 24, &this->device_id_, 1);
  delayMicroseconds(50);  // the chip is awake 3 us after
  this->transfer_(CMD_JEDEC_ID, 0, 0, this->jedec_, sizeof(this->jedec_));
  xSemaphoreGive(this->lock_);

  this->track_count_ = read_table([this](uint32_t a, uint8_t *b, size_t n) { return this->read(a, b, n); },
                                  this->tracks_, MAX_TRACKS);
  if (this->dump_port_ != 0)
    xTaskCreate(&HatchStockSounds::dump_task_, "stock_dump", TASK_STACK, this, 1, nullptr);
}

// Under the lock.
bool HatchStockSounds::transfer_(uint8_t command, uint32_t address, int address_bits, uint8_t *out, size_t length) {
  spi_transaction_ext_t t{};
  t.base.flags = SPI_TRANS_VARIABLE_ADDR;
  t.base.cmd = command;
  t.base.addr = address;
  t.address_bits = address_bits;
  t.base.length = 0;
  t.base.rxlength = length * 8;
  const bool small = length <= 4;
  if (small) {
    t.base.flags |= SPI_TRANS_USE_RXDATA;
  } else {
    t.base.rx_buffer = this->dma_;
  }
  if (spi_device_transmit(this->device_, &t.base) != ESP_OK) {
    this->read_errors_++;
    return false;
  }
  std::memcpy(out, small ? t.base.rx_data : this->dma_, length);
  return true;
}

bool HatchStockSounds::read(uint32_t address, uint8_t *out, size_t length) {
  if (this->device_ == nullptr || address >= CHIP_SIZE || length > CHIP_SIZE - address)
    return false;
  xSemaphoreTake(this->lock_, portMAX_DELAY);
  bool ok = true;
  while (ok && length > 0) {
    const size_t n = std::min(length, CHUNK);
    ok = this->transfer_(CMD_READ_DATA, address, 24, out, n);
    address += n;
    out += n;
    length -= n;
  }
  xSemaphoreGive(this->lock_);
  return ok;
}

void HatchStockSounds::dump_config() {
  ESP_LOGCONFIG(TAG,
                "1st generation sounds chip: SPI CLK %d, MOSI %d, MISO %d, CS %d at %" PRIu32 " Hz\n"
                "  JEDEC ID %02X %02X %02X (a W25Q128: EF 40 18), device ID %02X\n"
                "  Tracks: %u",
                this->clk_, this->mosi_, this->miso_, this->cs_, this->frequency_, this->jedec_[0], this->jedec_[1],
                this->jedec_[2], this->device_id_, static_cast<unsigned>(this->track_count_));
  for (size_t i = 0; i < this->track_count_; i++) {
    const Track &t = this->tracks_[i];
    ESP_LOGCONFIG(TAG,
                  "  %s%u: entry 0x%06" PRIX32 ", sound 0x%06" PRIX32 " +%" PRIu32 " bytes at %" PRIu32
                  " Hz (%.1f s), words 0x%08" PRIX32 " 0x%08" PRIX32 "%s",
                  URI_SCHEME, static_cast<unsigned>(i), t.entry, t.address, t.length, t.rate,
                  t.rate != 0 ? t.length / static_cast<float>(t.rate) : 0.0f, t.word0, t.word16,
                  t.playable() ? "" : " (not playable)");
  }
  if (this->read_errors_ != 0)
    ESP_LOGCONFIG(TAG, "  Read errors: %" PRIu32, this->read_errors_);
  if (this->dump_port_ != 0)
    ESP_LOGCONFIG(TAG, "  Read-only dump on TCP port %u", this->dump_port_);
}

bool HatchStockSounds::can_handle(const std::string &uri) const {
  size_t index;
  return parse_uri(uri.c_str(), index) && index < this->track_count_ && this->tracks_[index].playable();
}

// From the main loop (the player).
bool HatchStockSounds::play_uri(const std::string &uri) {
  if (!this->has_listener() || this->get_state() != media_source::MediaSourceState::IDLE ||
      this->task_handle_ != nullptr)
    return false;
  size_t index;
  if (!parse_uri(uri.c_str(), index) || index >= this->track_count_ || !this->tracks_[index].playable()) {
    ESP_LOGE(TAG, "Not a sound on the chip: '%s'", uri.c_str());
    return false;
  }
  this->playing_ = this->tracks_[index];
  this->stop_.store(false);
  this->pause_.store(false);
  this->finished_.store(false);
  if (xTaskCreate(&HatchStockSounds::task_, "stock_sound", TASK_STACK, this, TASK_PRIORITY, &this->task_handle_) !=
      pdPASS) {
    this->task_handle_ = nullptr;
    ESP_LOGE(TAG, "Could not start the sound task");
    return false;
  }
  this->uri_ = uri;
  ESP_LOGD(TAG, "Playing %s (%" PRIu32 " Hz)", uri.c_str(), this->playing_.rate);
  this->set_state_(media_source::MediaSourceState::PLAYING);
  this->enable_loop();
  return true;
}

// From the main loop (the player).
void HatchStockSounds::handle_command(media_source::MediaSourceCommand command) {
  switch (command) {
    case media_source::MediaSourceCommand::STOP:
      this->stop_.store(true);
      break;
    case media_source::MediaSourceCommand::PAUSE:
      if (this->get_state() != media_source::MediaSourceState::PLAYING)
        break;
      this->pause_.store(true);
      this->set_state_(media_source::MediaSourceState::PAUSED);
      break;
    case media_source::MediaSourceCommand::PLAY:
      if (this->get_state() != media_source::MediaSourceState::PAUSED)
        break;
      this->pause_.store(false);
      this->set_state_(media_source::MediaSourceState::PLAYING);
      break;
    default:
      break;  // a sound in a loop has no playlist and nothing to repeat
  }
}

void HatchStockSounds::loop() {
  if (this->task_handle_ == nullptr || !this->finished_.load())
    return;
  this->task_handle_ = nullptr;  // the task has deleted itself
  if (this->reader_.failed())
    ESP_LOGE(TAG, "Reading %s from the chip failed: stopped", this->uri_.c_str());
  this->uri_.clear();
  this->set_state_(media_source::MediaSourceState::IDLE);
  this->disable_loop();
}

void HatchStockSounds::task_(void *arg) {
  auto *self = static_cast<HatchStockSounds *>(arg);
  self->run_();
  self->finished_.store(true);
  vTaskDelete(nullptr);
}

void HatchStockSounds::run_() {
  const audio::AudioStreamInfo info(16, CHANNELS, OUTPUT_RATE);
  auto read = [this](uint32_t a, uint8_t *b, size_t n) { return this->read(a, b, n); };
  auto next = [this, &read]() { return this->reader_.next(read); };
  this->reader_.start(this->playing_);
  this->resampler_.start(this->playing_.rate, next);
  const auto *bytes = reinterpret_cast<const uint8_t *>(this->buffer_);
  const size_t length = sizeof(this->buffer_);
  size_t offset = length;  // nothing made yet
  uint32_t made = 0;
  while (!this->stop_.load()) {
    if (this->pause_.load()) {
      vTaskDelay(pdMS_TO_TICKS(PAUSE_POLL_MS));
      continue;
    }
    if (offset == length) {
      if (this->reader_.failed())
        break;
      for (size_t i = 0; i < FRAMES; i++) {
        int32_t sample = this->resampler_.next(next);
        if (made < FADE_FRAMES)
          sample = sample * static_cast<int32_t>(made++) / static_cast<int32_t>(FADE_FRAMES);
        this->buffer_[2 * i] = this->buffer_[2 * i + 1] = static_cast<int16_t>(sample);
      }
      offset = 0;
    }
    const size_t written = this->write_output(bytes + offset, length - offset, WRITE_TIMEOUT_MS, info);
    offset += written;
    if (written == 0)
      vTaskDelay(1);  // the player took nothing (not ready, or full past the wait): give the others the processor
  }
}

void HatchStockSounds::dump_task_(void *arg) {
  static_cast<HatchStockSounds *>(arg)->dump_();
  vTaskDelete(nullptr);
}

// A read-only copy of the chip over the network, for a backup: send "<start hex> <length hex>\n", get the bytes.
void HatchStockSounds::dump_() {
  while (!network::is_connected())
    vTaskDelay(pdMS_TO_TICKS(1000));
  const int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (listener < 0)
    return;
  int one = 1;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(this->dump_port_);
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  auto *buffer = static_cast<uint8_t *>(malloc(CHUNK));  // NOLINT
  if (buffer == nullptr || bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
      listen(listener, 1) != 0) {
    free(buffer);  // NOLINT
    close(listener);
    return;
  }
  for (;;) {
    const int client = accept(listener, nullptr, nullptr);
    if (client < 0) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    timeval timeout{10, 0};
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    char line[40];
    size_t got = 0;
    while (got < sizeof(line) - 1 && recv(client, line + got, 1, 0) == 1 && line[got] != '\n')
      got++;
    line[got] = 0;
    unsigned long start = 0, length = 0;
    if (std::sscanf(line, "%lx %lx", &start, &length) == 2 && start < CHIP_SIZE && length <= CHIP_SIZE - start) {
      bool ok = true;
      while (ok && length > 0) {
        const size_t n = std::min<size_t>(length, CHUNK);
        ok = this->read(start, buffer, n);
        for (size_t sent = 0; ok && sent < n;) {
          const int w = send(client, buffer + sent, n - sent, 0);
          ok = w > 0;
          sent += ok ? w : 0;
        }
        start += n;
        length -= n;
      }
    }
    close(client);
  }
}

}  // namespace esphome::hatch_stock_sounds

#endif  // USE_ESP32
