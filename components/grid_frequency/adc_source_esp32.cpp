// Grid frequency measurement – ADC on the ESP32 family (ESP-IDF continuous
// mode driver, DMA)
// Copyright (C) 2026 BaronT808 – GPL-3.0
#include "adc_source.h"
#ifdef USE_ESP32

#include "esphome/core/log.h"

#include <esp_attr.h>
#include <esp_idf_version.h>

namespace esphome {
namespace grid_frequency {

static const char *const TAG = "grid_frequency";

// Set from the ADC interrupt when the driver's buffer overflowed. Kept in
// internal RAM so the interrupt can run while the flash cache is off.
static DRAM_ATTR volatile bool s_overflow = false;

static bool IRAM_ATTR on_pool_overflow(adc_continuous_handle_t handle, const adc_continuous_evt_data_t *edata,
                                       void *user_data) {
  s_overflow = true;
  return false;
}

bool AdcSource::init(int gpio) {
  this->gpio_ = gpio;
  if (adc_continuous_io_to_channel(gpio, &this->unit_, &this->channel_) != ESP_OK || this->unit_ != ADC_UNIT_1) {
    ESP_LOGE(TAG, "GPIO%d is not an ADC1 pin", gpio);
    return false;
  }
  return true;
}

bool AdcSource::start(uint32_t sample_rate) {
  this->sample_rate_ = sample_rate;
  adc_continuous_handle_cfg_t handle_cfg{};
  // about one second of buffer, so a busy main loop (Bluetooth proxy,
  // Wi-Fi reconnects) does not lose samples
  handle_cfg.max_store_buf_size = 24576;
  handle_cfg.conv_frame_size = sizeof(this->buffer_);
  if (adc_continuous_new_handle(&handle_cfg, &this->handle_) != ESP_OK) {
    ESP_LOGE(TAG, "Could not create the ADC continuous driver");
    this->handle_ = nullptr;
    return false;
  }

  adc_digi_pattern_config_t pattern{};
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 1, 0)
  pattern.atten = ADC_ATTEN_DB_12;
#else
  pattern.atten = ADC_ATTEN_DB_11;
#endif
  pattern.channel = this->channel_;
  pattern.unit = this->unit_;
  pattern.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;

  adc_continuous_config_t config{};
  config.pattern_num = 1;
  config.adc_pattern = &pattern;
  config.sample_freq_hz = sample_rate;
  config.conv_mode = ADC_CONV_SINGLE_UNIT_1;
#if SOC_ADC_DIGI_RESULT_BYTES == 2  // ESP32, ESP32-S2
  config.format = ADC_DIGI_OUTPUT_FORMAT_TYPE1;
#else
  config.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
#endif
  if (adc_continuous_config(this->handle_, &config) != ESP_OK) {
    ESP_LOGE(TAG, "Could not configure the ADC");
    adc_continuous_deinit(this->handle_);
    this->handle_ = nullptr;
    return false;
  }

  adc_continuous_evt_cbs_t callbacks{};
  callbacks.on_pool_ovf = on_pool_overflow;
  adc_continuous_register_event_callbacks(this->handle_, &callbacks, nullptr);

  s_overflow = false;
  if (adc_continuous_start(this->handle_) != ESP_OK) {
    ESP_LOGE(TAG, "Could not start the ADC");
    adc_continuous_deinit(this->handle_);
    this->handle_ = nullptr;
    return false;
  }
  this->running_ = true;
  return true;
}

void AdcSource::stop() {
  this->running_ = false;
  if (this->handle_ == nullptr)
    return;
  adc_continuous_stop(this->handle_);
  adc_continuous_deinit(this->handle_);
  this->handle_ = nullptr;
}

bool AdcSource::take_overflow() {
  if (!s_overflow)
    return false;
  s_overflow = false;
  return true;
}

bool AdcSource::read(uint16_t *out, uint32_t &count) {
  count = 0;
  uint32_t got = 0;
  if (this->handle_ == nullptr ||
      adc_continuous_read(this->handle_, this->buffer_, sizeof(this->buffer_), &got, 0) != ESP_OK)
    return false;
  for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got && count < MAX_READ; i += SOC_ADC_DIGI_RESULT_BYTES) {
    auto *p = reinterpret_cast<adc_digi_output_data_t *>(&this->buffer_[i]);
#if SOC_ADC_DIGI_RESULT_BYTES == 2
    const uint32_t channel = p->type1.channel;
    const uint32_t data = p->type1.data;
#else
    const uint32_t channel = p->type2.channel;
    const uint32_t data = p->type2.data;
#endif
    if (channel != static_cast<uint32_t>(this->channel_))
      continue;
    out[count++] = static_cast<uint16_t>(data);
  }
  // a frame was read even if it held no sample of our channel
  return true;
}

uint32_t AdcSource::full_scale() const { return (1u << SOC_ADC_DIGI_MAX_BITWIDTH) - 1; }

void AdcSource::dump_config() const {
  ESP_LOGCONFIG(TAG, "  Pin: GPIO%d (ADC%d channel %d)", this->gpio_, this->unit_ + 1, this->channel_);
}

}  // namespace grid_frequency
}  // namespace esphome

#endif  // USE_ESP32
