// Grid frequency measurement – continuous ADC sampling, per platform
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// The measurement needs the ADC to sample one pin without gaps at a fixed
// rate from the crystal, filled into a buffer by DMA. Each platform has its
// own driver for that; everything else is shared.
#pragma once

#include "esphome/core/defines.h"

#include <cstdint>

#ifdef USE_ESP32
#include <esp_adc/adc_continuous.h>
#include <esp_timer.h>
#endif
#ifdef USE_RP2040
#include <pico/time.h>
#endif

namespace esphome {
namespace grid_frequency {

// Microseconds since boot, 64 bit, from the crystal.
inline int64_t now_us() {
#ifdef USE_ESP32
  return esp_timer_get_time();
#else
  return static_cast<int64_t>(time_us_64());
#endif
}

class AdcSource {
 public:
  // Most samples one read() returns.
  static constexpr uint32_t MAX_READ = 128;

  // Check the pin, false if it cannot be used.
  bool init(int gpio);
  bool start(uint32_t sample_rate);
  void stop();
  bool running() const { return this->running_; }
  // Copy new samples to `out` (up to MAX_READ). False when there are none.
  bool read(uint16_t *out, uint32_t &count);
  // True once after samples were lost (buffer overflow).
  bool take_overflow();
  uint32_t full_scale() const;
  void dump_config() const;

 protected:
  int gpio_{-1};
  bool running_{false};
  uint32_t sample_rate_{0};
#ifdef USE_ESP32
  adc_continuous_handle_t handle_{nullptr};
  adc_unit_t unit_{ADC_UNIT_1};
  adc_channel_t channel_{ADC_CHANNEL_0};
  uint8_t buffer_[256];
#endif
#ifdef USE_RP2040
  int dma_a_{-1};
  int dma_b_{-1};
  uint32_t read_index_{0};
  int64_t last_read_us_{0};
  bool overflow_{false};
#endif
};

}  // namespace grid_frequency
}  // namespace esphome
