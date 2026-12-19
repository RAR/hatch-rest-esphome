#include "hatch_noise_source.h"

#ifdef USE_ESP32

#include "esphome/core/log.h"

#include <esp_random.h>

namespace esphome::hatch_noise {

static const char *const TAG = "hatch_noise";

static constexpr uint32_t WRITE_TIMEOUT_MS = 50;
static constexpr uint32_t PAUSE_POLL_MS = 20;
static constexpr uint32_t TASK_STACK = 3072;
static constexpr UBaseType_t TASK_PRIORITY = 2;  // as ESPHome's own sources

void HatchNoiseSource::dump_config() {
  ESP_LOGCONFIG(TAG, "Noise source: %swhite, pink, brown, ocean (%u Hz, the same on both channels)", URI_SCHEME,
                static_cast<unsigned>(SAMPLE_RATE));
}

bool HatchNoiseSource::can_handle(const std::string &uri) const {
  Colour colour;
  return parse_uri(uri.c_str(), colour);
}

// From the main loop (the player).
bool HatchNoiseSource::play_uri(const std::string &uri) {
  if (!this->has_listener() || this->get_state() != media_source::MediaSourceState::IDLE ||
      this->task_handle_ != nullptr)
    return false;
  if (!parse_uri(uri.c_str(), this->colour_)) {
    ESP_LOGE(TAG, "Not a sound this source makes: '%s'", uri.c_str());
    return false;
  }
  this->stop_.store(false);
  this->pause_.store(false);
  this->finished_.store(false);
  this->generator_.start(this->colour_, SAMPLE_RATE, esp_random());
  if (xTaskCreate(&HatchNoiseSource::task_, "hatch_noise", TASK_STACK, this, TASK_PRIORITY, &this->task_handle_) !=
      pdPASS) {
    this->task_handle_ = nullptr;
    ESP_LOGE(TAG, "Could not start the noise task");
    return false;
  }
  this->uri_ = uri;
  ESP_LOGD(TAG, "Playing %s", uri.c_str());
  this->set_state_(media_source::MediaSourceState::PLAYING);
  this->enable_loop();
  return true;
}

// From the main loop (the player).
void HatchNoiseSource::handle_command(media_source::MediaSourceCommand command) {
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
      break;  // a sound without end has no playlist and nothing to repeat
  }
}

void HatchNoiseSource::loop() {
  if (this->task_handle_ == nullptr || !this->finished_.load())
    return;
  this->task_handle_ = nullptr;  // the task has deleted itself
  this->uri_.clear();
  this->set_state_(media_source::MediaSourceState::IDLE);
  this->disable_loop();
}

void HatchNoiseSource::task_(void *arg) {
  auto *self = static_cast<HatchNoiseSource *>(arg);
  self->run_();
  self->finished_.store(true);
  vTaskDelete(nullptr);
}

void HatchNoiseSource::run_() {
  const audio::AudioStreamInfo info(16, CHANNELS, SAMPLE_RATE);
  const auto *bytes = reinterpret_cast<const uint8_t *>(this->buffer_);
  const size_t length = sizeof(this->buffer_);
  size_t offset = length;  // nothing made yet
  while (!this->stop_.load()) {
    if (this->pause_.load()) {
      vTaskDelay(pdMS_TO_TICKS(PAUSE_POLL_MS));
      continue;
    }
    if (offset == length) {
      // Made in the first half, then spread out from the end: each sample is read before its place is written.
      this->generator_.fill(this->buffer_, FRAMES);
      for (size_t i = FRAMES; i-- > 0;)
        this->buffer_[2 * i] = this->buffer_[2 * i + 1] = this->buffer_[i];
      offset = 0;
    }
    const size_t written = this->write_output(bytes + offset, length - offset, WRITE_TIMEOUT_MS, info);
    offset += written;
    if (written == 0)
      vTaskDelay(1);  // the player took nothing (not ready, or full past the wait): give the others the processor
  }
}

}  // namespace esphome::hatch_noise

#endif  // USE_ESP32
