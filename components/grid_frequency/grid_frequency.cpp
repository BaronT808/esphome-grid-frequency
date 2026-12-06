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
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <cmath>
#include <esp_idf_version.h>
#include <esp_attr.h>
#include <esp_timer.h>
#include <sys/time.h>

namespace esphome {
namespace grid_frequency {

static const char *const TAG = "grid_frequency";

// Rate of the values that go into the estimator.
static constexpr uint32_t ESTIMATOR_RATE = 5000;
// Ignore the first seconds after start (DMA settles, Wi-Fi connects).
static constexpr int64_t WARMUP_US = 5LL * 1000 * 1000;
// Settling time after the ADC was restarted.
static constexpr int64_t RESTART_WARMUP_US = 1LL * 1000 * 1000;
// Publish frequencies only after the sample rate was measured this long.
static constexpr double MIN_RATE_SPAN_S = 60.0;
// Watchdog: restart the ADC when no samples arrived for this long.
static constexpr int64_t STALL_US = 500LL * 1000;
// calibration_ppm: auto. Store a learned value at most this often (flash wear)
// and only when it changed by at least this much.
static constexpr int64_t CAL_SAVE_INTERVAL_US = 6LL * 3600 * 1000 * 1000;
static constexpr float CAL_SAVE_MIN_CHANGE_PPM = 0.2f;
// Time before this is not a synced clock (1 Jan 2020).
static constexpr time_t VALID_EPOCH = 1577836800;
// Retry interval when the ADC could not be started again.
static constexpr int64_t RETRY_US = 5LL * 1000 * 1000;

// Set from the ADC interrupt when the driver's buffer overflowed. Kept in
// internal RAM so the interrupt can run while the flash cache is off.
static DRAM_ATTR volatile bool s_overflow = false;

static bool IRAM_ATTR on_pool_overflow(adc_continuous_handle_t handle, const adc_continuous_evt_data_t *edata,
                                       void *user_data) {
  s_overflow = true;
  return false;
}

void GridFrequencyComponent::setup() {
#ifdef USE_GRID_FREQUENCY_AUTO_CALIBRATION
  if (this->clock_ != nullptr) {
    // start with the value learned before the last restart
    this->calibration_pref_ =
        global_preferences->make_preference<float>(fnv1_hash("grid_frequency_calibration") ^ this->gpio_);
    float stored;
    if (this->calibration_pref_.load(&stored) && std::isfinite(stored) &&
        std::fabs(stored) <= ClockCalibrator::MAX_PPM) {
      this->calibration_ppm_ = stored;
      this->saved_ppm_ = stored;
      ESP_LOGI(TAG, "Calibration: %.2f ppm (learned earlier)", stored);
    }
    this->clock_->add_on_time_sync_callback([this]() { this->on_time_sync_(); });
  }
#endif
  if (adc_continuous_io_to_channel(this->gpio_, &this->unit_, &this->channel_) != ESP_OK ||
      this->unit_ != ADC_UNIT_1) {
    ESP_LOGE(TAG, "GPIO%d is not an ADC1 pin", this->gpio_);
    this->mark_failed();
    return;
  }

  this->decimation_ = this->sample_rate_ / ESTIMATOR_RATE;
  if (this->decimation_ < 1)
    this->decimation_ = 1;
  this->estimator_.configure(static_cast<double>(this->sample_rate_) / this->decimation_, this->nominal_,
                             (1 << SOC_ADC_DIGI_MAX_BITWIDTH) - 1);
  if (this->ripple_scan_frequency_sensor_ != nullptr || this->ripple_scan_level_sensor_ != nullptr ||
      this->ripple_scan_ratio_sensor_ != nullptr) {
    this->ripple_scanner_ = new RippleScanner();  // NOLINT
    this->ripple_scanner_->configure(static_cast<float>(this->sample_rate_) / this->decimation_, this->nominal_,
                                     RIPPLE_SCAN_DEFAULT, RIPPLE_SCAN_DEFAULT_COUNT);
  }
  if (this->ripple_control_sensor_ != nullptr)
    this->ripple_.configure(static_cast<double>(this->sample_rate_) / this->decimation_, this->nominal_,
                            this->ripple_frequency_);

  if (!this->start_adc_()) {
    this->mark_failed();
    return;
  }
  this->last_data_us_ = esp_timer_get_time();
}

bool GridFrequencyComponent::start_adc_() {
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
  config.sample_freq_hz = this->sample_rate_;
  config.conv_mode = ADC_CONV_SINGLE_UNIT_1;
#if CONFIG_IDF_TARGET_ESP32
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

  if (adc_continuous_start(this->handle_) != ESP_OK) {
    ESP_LOGE(TAG, "Could not start the ADC");
    adc_continuous_deinit(this->handle_);
    this->handle_ = nullptr;
    return false;
  }
  return true;
}

void GridFrequencyComponent::stop_adc_() {
  if (this->handle_ == nullptr)
    return;
  adc_continuous_stop(this->handle_);
  adc_continuous_deinit(this->handle_);
  this->handle_ = nullptr;
}

void GridFrequencyComponent::restart_adc_() {
  this->restarts_++;
  this->stop_adc_();
  s_overflow = false;
  // the measurement starts over: new phase history and rate measurement
  this->estimator_.reset();
  this->ripple_.reset();
  this->jump_filter_.reset();
  this->dec_count_ = this->dec_sum_ = 0;
  this->base_set_ = false;
  const int64_t now = esp_timer_get_time();
  this->last_data_us_ = now;
  this->warmup_until_us_ = now + RESTART_WARMUP_US;
  if (!this->start_adc_())
    ESP_LOGE(TAG, "Restarting the ADC failed, trying again in %d s", (int) (RETRY_US / 1000000));
}

void GridFrequencyComponent::loop() { this->read_samples_(); }

void GridFrequencyComponent::read_samples_() {
  if (this->is_failed())
    return;
  const int64_t now = esp_timer_get_time();
  if (this->handle_ == nullptr) {
    // an earlier restart failed
    if (now - this->last_data_us_ > RETRY_US)
      this->restart_adc_();
    return;
  }

  if (s_overflow) {
    // Samples were lost: the phase history and the rate measurement are no
    // longer continuous.
    s_overflow = false;
    this->overflows_++;
    ESP_LOGW(TAG, "ADC buffer overflow, restarting the measurement");
    this->estimator_.reset();
    this->ripple_.reset();
    this->jump_filter_.reset();
    this->dec_count_ = this->dec_sum_ = 0;
    this->base_set_ = false;
  }

  const uint64_t before = this->raw_count_;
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
        const double v = static_cast<double>(this->dec_sum_) / this->decimation_;
        this->estimator_.add(v);
        if (this->ripple_control_sensor_ != nullptr)
          this->ripple_.add(v);
        if (this->ripple_scanner_ != nullptr)
          this->ripple_scanner_->add(v);
        this->dec_sum_ = 0;
        this->dec_count_ = 0;
      }
    }
  }
  // The buffer is drained now, so this time stamp belongs to the newest sample
  // within one frame (a few milliseconds).
  this->last_read_us_ = esp_timer_get_time();

  if (this->raw_count_ != before) {
    this->last_data_us_ = this->last_read_us_;
  } else if (this->last_read_us_ - this->last_data_us_ > STALL_US) {
    // Watchdog: the driver stopped delivering samples (seen on the ESP32-S3
    // after flash writes). Start it again.
    ESP_LOGW(TAG, "No ADC data for %.1f s, restarting the ADC",
             (this->last_read_us_ - this->last_data_us_) / 1e6);
    this->restart_adc_();
    return;
  }

  if (!this->base_set_ && this->last_read_us_ > WARMUP_US && this->last_read_us_ > this->warmup_until_us_) {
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
  this->publish_diagnostics_();
  const EstimatorResult r = this->estimator_.take_result();

  const float level = r.level * 100.0f;
  if (this->signal_level_sensor_ != nullptr)
    this->signal_level_sensor_->publish_state(r.points > 0 ? level : NAN);
  if (this->quality_sensor_ != nullptr)
    this->quality_sensor_->publish_state(r.points > 0 ? r.quality * 100.0f : NAN);
  if (this->ripple_control_sensor_ != nullptr) {
    // ripple level averaged since the last update, noise taken off
    const float ripple = this->ripple_.take_level();
    if (ripple >= 0)
      this->ripple_control_sensor_->publish_state(ripple);
  }
  float scan_f, scan_l, scan_r;
  if (this->ripple_scanner_ != nullptr && this->ripple_scanner_->take(scan_f, scan_l, scan_r)) {
    if (this->ripple_scan_ratio_sensor_ != nullptr)
      this->ripple_scan_ratio_sensor_->publish_state(scan_r);
    if (this->ripple_scan_frequency_sensor_ != nullptr)
      this->ripple_scan_frequency_sensor_->publish_state(scan_l > 0 ? scan_f : NAN);
    if (this->ripple_scan_level_sensor_ != nullptr)
      this->ripple_scan_level_sensor_->publish_state(scan_l);
    if (scan_l > 0 && !this->ripple_scan_hit_)
      ESP_LOGI(TAG, "Ripple scan: tone at %.2f Hz, %.2f %%", scan_f, scan_l);
    this->ripple_scan_hit_ = scan_l > 0;
  }

  if (this->frequency_sensor_ == nullptr)
    return;
  const double span = this->base_set_ ? (this->last_read_us_ - this->base_us_) / 1e6 : 0.0;
  if (!r.valid || span < MIN_RATE_SPAN_S || level < this->min_signal_level_ ||
      r.quality * 100.0f < this->min_quality_) {
    this->frequency_sensor_->publish_state(NAN);
    this->jump_filter_.reset();
    return;
  }
  const double frequency = r.frequency * (1.0 + this->calibration_ppm_ * 1e-6);
  const JumpFilter::Output out = this->jump_filter_.feed(frequency);
  switch (out.action) {
    case JumpFilter::Action::PUBLISH:
      this->frequency_sensor_->publish_state(out.value);
      break;
    case JumpFilter::Action::HOLD:
      ESP_LOGD(TAG, "Jump to %.4f Hz held back until the next value confirms it", frequency);
      break;
    case JumpFilter::Action::CLEAR:
      this->frequency_sensor_->publish_state(NAN);
      break;
  }
  ESP_LOGV(TAG, "f=%.4f Hz level=%.1f%% quality=%.0f%% residual=%.3f rad rate=%.2f Hz", frequency, level,
           r.quality * 100.0f, r.residual, this->measured_rate_);
}

void GridFrequencyComponent::on_time_sync_() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const int64_t timer_us = esp_timer_get_time();
  if (tv.tv_sec < VALID_EPOCH)
    return;
  const int64_t system_us = static_cast<int64_t>(tv.tv_sec) * 1000000 + tv.tv_usec;
  if (!this->clock_calibrator_.add_sync(timer_us, system_us))
    ESP_LOGW(TAG, "The clock jumped, learning the calibration starts over");
  const ClockCalibrator &c = this->clock_calibrator_;
  ESP_LOGD(TAG, "Time sync %u: crystal %+.2f ppm (± %.2f) over %.1f h%s", (unsigned) c.syncs(), c.ppm(),
           c.ppm_error(), c.span() / 3600.0, c.valid() ? "" : ", still learning");
  if (!c.valid())
    return;
  this->calibration_ppm_ = static_cast<float>(c.ppm());
  const bool never_saved = !std::isfinite(this->saved_ppm_);
  if (never_saved || (std::fabs(this->calibration_ppm_ - this->saved_ppm_) >= CAL_SAVE_MIN_CHANGE_PPM &&
                      timer_us - this->saved_us_ >= CAL_SAVE_INTERVAL_US)) {
    if (this->calibration_pref_.save(&this->calibration_ppm_)) {
      this->saved_ppm_ = this->calibration_ppm_;
      this->saved_us_ = timer_us;
      ESP_LOGI(TAG, "Calibration %.2f ppm stored", this->calibration_ppm_);
    }
  }
}

void GridFrequencyComponent::publish_counter_(sensor::Sensor *s, uint32_t value) {
  // only on change, so the counters do not flood Home Assistant
  if (s != nullptr && (!s->has_state() || s->get_raw_state() != static_cast<float>(value)))
    s->publish_state(value);
}

void GridFrequencyComponent::publish_diagnostics_() {
  publish_counter_(this->adc_restarts_sensor_, this->restarts_);
  publish_counter_(this->buffer_overflows_sensor_, this->overflows_);
  publish_counter_(this->rejected_outliers_sensor_, this->jump_filter_.rejected());
  if (this->calibration_sensor_ != nullptr &&
      (!this->calibration_sensor_->has_state() ||
       std::fabs(this->calibration_sensor_->get_raw_state() - this->calibration_ppm_) >= 0.005f))
    this->calibration_sensor_->publish_state(this->calibration_ppm_);
  if (this->measured_sample_rate_sensor_ != nullptr && this->measured_rate_ > 0)
    this->measured_sample_rate_sensor_->publish_state(this->measured_rate_);
}

void GridFrequencyComponent::on_shutdown() { this->stop_adc_(); }

void GridFrequencyComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Grid frequency:");
  ESP_LOGCONFIG(TAG, "  Pin: GPIO%d (ADC%d channel %d)", this->gpio_, this->unit_ + 1, this->channel_);
  ESP_LOGCONFIG(TAG, "  Nominal frequency: %d Hz", this->nominal_);
  ESP_LOGCONFIG(TAG, "  Sample rate: %u Hz, averaged by %u", (unsigned) this->sample_rate_,
                (unsigned) this->decimation_);
#ifdef USE_GRID_FREQUENCY_AUTO_CALIBRATION
  if (this->clock_ != nullptr) {
    const ClockCalibrator &c = this->clock_calibrator_;
    ESP_LOGCONFIG(TAG, "  Calibration: auto, now %.2f ppm (%s, %u time syncs over %.1f h)", this->calibration_ppm_,
                  c.valid() ? "learned" : "still learning", (unsigned) c.syncs(), c.span() / 3600.0);
  } else
#endif
  {
    ESP_LOGCONFIG(TAG, "  Calibration: %.2f ppm", this->calibration_ppm_);
  }
  ESP_LOGCONFIG(TAG, "  Minimum signal level: %.1f %%", this->min_signal_level_);
  ESP_LOGCONFIG(TAG, "  Minimum quality: %.0f %%", this->min_quality_);
  if (this->jump_filter_.max_jump() > 0) {
    ESP_LOGCONFIG(TAG, "  Jump filter: %.0f mHz", this->jump_filter_.max_jump() * 1000);
  } else {
    ESP_LOGCONFIG(TAG, "  Jump filter: off");
  }
  if (this->measured_rate_ > 0)
    ESP_LOGCONFIG(TAG, "  Measured sample rate: %.3f Hz", this->measured_rate_);
  if (this->overflows_ > 0)
    ESP_LOGCONFIG(TAG, "  Buffer overflows: %u", (unsigned) this->overflows_);
  if (this->restarts_ > 0)
    ESP_LOGCONFIG(TAG, "  ADC restarts (watchdog): %u", (unsigned) this->restarts_);
  if (this->jump_filter_.rejected() > 0)
    ESP_LOGCONFIG(TAG, "  Rejected outliers: %u", (unsigned) this->jump_filter_.rejected());
  LOG_UPDATE_INTERVAL(this);
  LOG_SENSOR("  ", "Frequency", this->frequency_sensor_);
  LOG_SENSOR("  ", "Signal level", this->signal_level_sensor_);
  LOG_SENSOR("  ", "Quality", this->quality_sensor_);
  LOG_SENSOR("  ", "ADC restarts", this->adc_restarts_sensor_);
  LOG_SENSOR("  ", "Buffer overflows", this->buffer_overflows_sensor_);
  LOG_SENSOR("  ", "Rejected outliers", this->rejected_outliers_sensor_);
  LOG_SENSOR("  ", "Measured sample rate", this->measured_sample_rate_sensor_);
  LOG_SENSOR("  ", "Calibration", this->calibration_sensor_);
  if (this->ripple_control_sensor_ != nullptr)
    ESP_LOGCONFIG(TAG, "  Ripple control: %.3f Hz, window %u samples (experimental)", this->ripple_frequency_,
                  (unsigned) this->ripple_.window());
  for (int i = 0; this->ripple_control_sensor_ != nullptr && i < this->ripple_.refs(); i++)
    ESP_LOGCONFIG(TAG, "    noise reference: %.3f Hz", this->ripple_.ref_frequency(i));
  LOG_SENSOR("  ", "Ripple control", this->ripple_control_sensor_);
  if (this->ripple_scanner_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  Ripple scan (experimental): %d frequencies", this->ripple_scanner_->count());
    for (int i = 0; i < this->ripple_scanner_->count(); i += 8) {
      char line[96];
      int pos = 0;
      for (int j = i; j < i + 8 && j < this->ripple_scanner_->count(); j++)
        pos += snprintf(line + pos, sizeof(line) - pos, "%.2f ", this->ripple_scanner_->frequency(j));
      ESP_LOGCONFIG(TAG, "    %s", line);
    }
  }
  LOG_SENSOR("  ", "Ripple scan frequency", this->ripple_scan_frequency_sensor_);
  LOG_SENSOR("  ", "Ripple scan level", this->ripple_scan_level_sensor_);
  LOG_SENSOR("  ", "Ripple scan ratio", this->ripple_scan_ratio_sensor_);
  if (this->is_failed())
    ESP_LOGE(TAG, "  Setup failed, see the log above");
}

}  // namespace grid_frequency
}  // namespace esphome
