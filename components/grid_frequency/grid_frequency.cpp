// Grid frequency measurement for ESPHome
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// The ADC samples the pin continuously (DMA) at a fixed rate derived from the
// crystal. Every `decimation_` samples are averaged into one value for the
// phase estimator (about 5 kHz). The exact sample rate is measured against
// the ESP timer so the result does not depend on how precisely the ADC clock
// divider hits the requested rate.
#include "grid_frequency.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <cmath>
#include <esp_idf_version.h>
#include <esp_timer.h>

namespace esphome {
namespace grid_frequency {

static const char *const TAG = "grid_frequency";

// Rate of the values that go into the estimator.
static constexpr uint32_t ESTIMATOR_RATE = 5000;
// Ignore the first seconds after start (DMA settles, Wi-Fi connects).
static constexpr int64_t WARMUP_US = 5LL * 1000 * 1000;
// Publish frequencies only after the sample rate was measured this long.
static constexpr double MIN_RATE_SPAN_S = 60.0;

static bool IRAM_ATTR on_pool_overflow(adc_continuous_handle_t handle, const adc_continuous_evt_data_t *edata,
                                       void *user_data) {
  static_cast<GridFrequencyComponent *>(user_data)->overflow_ = true;
  return false;
}

void GridFrequencyComponent::setup() {
  if (adc_continuous_io_to_channel(this->gpio_, &this->unit_, &this->channel_) != ESP_OK ||
      this->unit_ != ADC_UNIT_1) {
    ESP_LOGE(TAG, "GPIO%d is not an ADC1 pin", this->gpio_);
    this->mark_failed();
    return;
  }

  adc_continuous_handle_cfg_t handle_cfg{};
  // about one second of buffer, so a busy main loop (Bluetooth proxy,
  // Wi-Fi reconnects) does not lose samples
  handle_cfg.max_store_buf_size = 24576;
  handle_cfg.conv_frame_size = sizeof(this->buffer_);
  if (adc_continuous_new_handle(&handle_cfg, &this->handle_) != ESP_OK) {
    ESP_LOGE(TAG, "Could not create the ADC continuous driver");
    this->mark_failed();
    return;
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
  config.sample_freq_hz = this->sample_rate_;
  config.conv_mode = ADC_CONV_SINGLE_UNIT_1;
#if CONFIG_IDF_TARGET_ESP32
  config.format = ADC_DIGI_OUTPUT_FORMAT_TYPE1;
#else
  config.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
#endif
  if (adc_continuous_config(this->handle_, &config) != ESP_OK) {
    ESP_LOGE(TAG, "Could not configure the ADC");
    this->mark_failed();
    return;
  }

  adc_continuous_evt_cbs_t callbacks{};
  callbacks.on_pool_ovf = on_pool_overflow;
  adc_continuous_register_event_callbacks(this->handle_, &callbacks, this);

  this->decimation_ = this->sample_rate_ / ESTIMATOR_RATE;
  if (this->decimation_ < 1)
    this->decimation_ = 1;
  this->estimator_.configure(static_cast<double>(this->sample_rate_) / this->decimation_, this->nominal_,
                             (1 << SOC_ADC_DIGI_MAX_BITWIDTH) - 1);

  if (adc_continuous_start(this->handle_) != ESP_OK) {
    ESP_LOGE(TAG, "Could not start the ADC");
    this->mark_failed();
    return;
  }
}

void GridFrequencyComponent::loop() { this->read_samples_(); }

void GridFrequencyComponent::read_samples_() {
  if (this->handle_ == nullptr)
    return;

  if (this->overflow_) {
    // Samples were lost: the phase history and the rate measurement are no
    // longer continuous.
    this->overflow_ = false;
    this->overflows_++;
    ESP_LOGW(TAG, "ADC buffer overflow, restarting the measurement");
    this->estimator_.reset();
    this->dec_count_ = this->dec_sum_ = 0;
    this->base_set_ = false;
  }

  uint32_t got = 0;
  while (adc_continuous_read(this->handle_, this->buffer_, sizeof(this->buffer_), &got, 0) == ESP_OK) {
    for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got; i += SOC_ADC_DIGI_RESULT_BYTES) {
      auto *p = reinterpret_cast<adc_digi_output_data_t *>(&this->buffer_[i]);
#if CONFIG_IDF_TARGET_ESP32
      const uint32_t channel = p->type1.channel;
      const uint32_t data = p->type1.data;
#else
      const uint32_t channel = p->type2.channel;
      const uint32_t data = p->type2.data;
#endif
      if (channel != static_cast<uint32_t>(this->channel_))
        continue;
      this->raw_count_++;
      this->dec_sum_ += data;
      if (++this->dec_count_ == this->decimation_) {
        this->estimator_.add(static_cast<double>(this->dec_sum_) / this->decimation_);
        this->dec_sum_ = 0;
        this->dec_count_ = 0;
      }
    }
  }
  // The buffer is drained now, so this time stamp belongs to the newest sample
  // within one frame (a few milliseconds).
  this->last_read_us_ = esp_timer_get_time();
  if (!this->base_set_ && this->last_read_us_ > WARMUP_US) {
    this->base_count_ = this->raw_count_;
    this->base_us_ = this->last_read_us_;
    this->base_set_ = true;
  }
}

void GridFrequencyComponent::refine_sample_rate_() {
  if (!this->base_set_)
    return;
  const double span = (this->last_read_us_ - this->base_us_) / 1e6;
  if (span < 10.0)
    return;
  this->measured_rate_ = (this->raw_count_ - this->base_count_) / span;
  // Ignore nonsense (e.g. right after an overflow).
  if (std::fabs(this->measured_rate_ / this->sample_rate_ - 1.0) > 0.05)
    return;
  this->estimator_.set_sample_rate(this->measured_rate_ / this->decimation_);
}

void GridFrequencyComponent::update() {
  if (this->is_failed())
    return;
  this->read_samples_();
  this->refine_sample_rate_();
  const EstimatorResult r = this->estimator_.take_result();

  const float level = r.level * 100.0f;
  if (this->signal_level_sensor_ != nullptr)
    this->signal_level_sensor_->publish_state(r.points > 0 ? level : NAN);
  if (this->quality_sensor_ != nullptr)
    this->quality_sensor_->publish_state(r.points > 0 ? r.quality * 100.0f : NAN);

  if (this->frequency_sensor_ == nullptr)
    return;
  const double span = this->base_set_ ? (this->last_read_us_ - this->base_us_) / 1e6 : 0.0;
  if (!r.valid || span < MIN_RATE_SPAN_S || level < this->min_signal_level_) {
    this->frequency_sensor_->publish_state(NAN);
    return;
  }
  const double frequency = r.frequency * (1.0 + this->calibration_ppm_ * 1e-6);
  this->frequency_sensor_->publish_state(frequency);
  ESP_LOGV(TAG, "f=%.4f Hz level=%.1f%% quality=%.0f%% residual=%.3f rad rate=%.2f Hz", frequency, level,
           r.quality * 100.0f, r.residual, this->measured_rate_);
}

void GridFrequencyComponent::on_shutdown() {
  if (this->handle_ != nullptr) {
    adc_continuous_stop(this->handle_);
    adc_continuous_deinit(this->handle_);
    this->handle_ = nullptr;
  }
}

void GridFrequencyComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Grid frequency:");
  ESP_LOGCONFIG(TAG, "  Pin: GPIO%d (ADC%d channel %d)", this->gpio_, this->unit_ + 1, this->channel_);
  ESP_LOGCONFIG(TAG, "  Nominal frequency: %d Hz", this->nominal_);
  ESP_LOGCONFIG(TAG, "  Sample rate: %u Hz, averaged by %u", (unsigned) this->sample_rate_,
                (unsigned) this->decimation_);
  ESP_LOGCONFIG(TAG, "  Calibration: %.2f ppm", this->calibration_ppm_);
  ESP_LOGCONFIG(TAG, "  Minimum signal level: %.1f %%", this->min_signal_level_);
  if (this->measured_rate_ > 0)
    ESP_LOGCONFIG(TAG, "  Measured sample rate: %.3f Hz", this->measured_rate_);
  if (this->overflows_ > 0)
    ESP_LOGCONFIG(TAG, "  Buffer overflows: %u", (unsigned) this->overflows_);
  LOG_UPDATE_INTERVAL(this);
  LOG_SENSOR("  ", "Frequency", this->frequency_sensor_);
  LOG_SENSOR("  ", "Signal level", this->signal_level_sensor_);
  LOG_SENSOR("  ", "Quality", this->quality_sensor_);
  if (this->is_failed())
    ESP_LOGE(TAG, "  Setup failed, see the log above");
}

}  // namespace grid_frequency
}  // namespace esphome
