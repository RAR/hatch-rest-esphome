#pragma once
// A VK16K33 on a bus, as far as hatch_display uses it: what was written (each transaction, timed), what the key-scan
// register answers (a queue of values, then the last one again), and a switch that makes it stop answering.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>
#include "esphome/core/hal.h"
namespace esphome::i2c {
enum ErrorCode { ERROR_OK = 0, ERROR_NOT_ACKNOWLEDGED = 2 };
struct Txn { uint32_t at; std::vector<uint8_t> bytes; };
class I2CDevice {
 public:
  std::vector<Txn> writes;
  std::deque<uint8_t> keys;
  uint8_t keys_after{0};
  bool absent{false};
  size_t reads{0};
  ErrorCode write(const uint8_t *data, size_t len) {
    if (absent) return ERROR_NOT_ACKNOWLEDGED;
    // The pointer write before each key read is not what the tests look at.
    if (!(len == 1 && data[0] == 0x40)) writes.push_back({millis(), {data, data + len}});
    return ERROR_OK;
  }
  ErrorCode read(uint8_t *data, size_t len) {
    if (absent) return ERROR_NOT_ACKNOWLEDGED;
    for (size_t i = 0; i < len; i++) {
      if (!keys.empty()) { keys_after = keys.front(); keys.pop_front(); }
      data[i] = keys_after;
    }
    reads++;
    return ERROR_OK;
  }
 protected:
  uint8_t address_{0x70};
};
}
