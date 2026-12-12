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
// Store the grid time deviation this often (flash wear: NVS spreads the
// writes, ~150 a day) and on every planned restart.
static constexpr int64_t GRID_TIME_SAVE_INTERVAL_US = 10LL * 60 * 1000 * 1000;
// Retry interval when the ADC could not be started again.
static constexpr int64_t RETRY_US = 5LL * 1000 * 1000;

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
  if (!this->adc_.init(this->gpio_)) {
    this->mark_failed();
    return;
  }

  this->decimation_ = this->sample_rate_ / ESTIMATOR_RATE;
  if (this->decimation_ < 1)
    this->decimation_ = 1;
  this->grid_time_.set_nominal(this->nominal_);
  if (this->grid_time_deviation_sensor_ != nullptr) {
    this->grid_time_pref_ =
        global_preferences->make_preference<double>(fnv1_hash("grid_frequency_grid_time") ^ this->gpio_);
    double stored;
    // more than a day off would be a broken value
    if (this->grid_time_pref_.load(&stored) && std::isfinite(stored) && std::fabs(stored) < 86400.0) {
      this->grid_time_.restore(stored);
      ESP_LOGI(TAG, "Grid time deviation: continuing at %+.3f s", stored);
    }
  }
  this->estimator_.configure(static_cast<double>(this->sample_rate_) / this->decimation_, this->nominal_,
                             this->adc_.full_scale());

  if (!this->adc_.start(this->sample_rate_)) {
    this->mark_failed();
    return;
  }
  this->last_data_us_ = now_us();
}

void GridFrequencyComponent::restart_adc_() {
  this->restarts_++;
  this->adc_.stop();
  // the measurement starts over: new phase history and rate measurement
  this->estimator_.reset();
  this->jump_filter_.reset();
  this->dec_count_ = this->dec_sum_ = 0;
  this->base_set_ = false;
  const int64_t now = now_us();
  this->last_data_us_ = now;
  this->warmup_until_us_ = now + RESTART_WARMUP_US;
  if (!this->adc_.start(this->sample_rate_))
    ESP_LOGE(TAG, "Restarting the ADC failed, trying again in %d s", (int) (RETRY_US / 1000000));
}

void GridFrequencyComponent::loop() { this->read_samples_(); }

void GridFrequencyComponent::read_samples_() {
  if (this->is_failed())
    return;
  const int64_t now = now_us();
  if (!this->adc_.running()) {
    // an earlier restart failed
    if (now - this->last_data_us_ > RETRY_US)
      this->restart_adc_();
    return;
  }

  if (this->adc_.take_overflow()) {
    // Samples were lost: the phase history and the rate measurement are no
    // longer continuous.
    this->overflows_++;
    ESP_LOGW(TAG, "ADC buffer overflow, restarting the measurement");
    this->estimator_.reset();
    this->jump_filter_.reset();
    this->dec_count_ = this->dec_sum_ = 0;
    this->base_set_ = false;
  }

  const uint64_t before = this->raw_count_;
  uint32_t got = 0;
  while (this->adc_.read(this->samples_, got)) {
    for (uint32_t i = 0; i < got; i++) {
      this->raw_count_++;
      this->dec_sum_ += this->samples_[i];
      if (++this->dec_count_ == this->decimation_) {
        this->estimator_.add(static_cast<double>(this->dec_sum_) / this->decimation_);
        this->dec_sum_ = 0;
        this->dec_count_ = 0;
      }
    }
  }
  // The buffer is drained now, so this time stamp belongs to the newest sample
  // within one frame (a few milliseconds).
  this->last_read_us_ = now_us();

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

  if (this->frequency_sensor_ == nullptr && this->grid_time_deviation_sensor_ == nullptr &&
      this->rocof_sensor_ == nullptr)
    return;
  const double span = this->base_set_ ? (this->last_read_us_ - this->base_us_) / 1e6 : 0.0;
  if (!r.valid || span < MIN_RATE_SPAN_S || level < this->min_signal_level_ ||
      r.quality * 100.0f < this->min_quality_) {
    this->publish_frequency_(NAN);
    this->jump_filter_.reset();
    this->publish_grid_time_(false);
    return;
  }
  const double frequency = r.frequency * (1.0 + this->calibration_ppm_ * 1e-6);
  const JumpFilter::Output out = this->jump_filter_.feed(frequency);
  switch (out.action) {
    case JumpFilter::Action::PUBLISH:
      this->publish_frequency_(out.value);
      this->grid_time_.add(now_us() / 1e6, out.value);
      this->publish_grid_time_(true);
      break;
    case JumpFilter::Action::HOLD:
      ESP_LOGD(TAG, "Jump to %.4f Hz held back until the next value confirms it", frequency);
      break;
    case JumpFilter::Action::CLEAR:
      this->publish_frequency_(NAN);
      this->publish_grid_time_(false);
      break;
  }
  ESP_LOGV(TAG, "f=%.4f Hz level=%.1f%% quality=%.0f%% residual=%.3f rad rate=%.2f Hz", frequency, level,
           r.quality * 100.0f, r.residual, this->measured_rate_);
}

void GridFrequencyComponent::publish_frequency_(float value) {
  if (this->frequency_sensor_ != nullptr)
    this->frequency_sensor_->publish_state(value);
}

void GridFrequencyComponent::save_grid_time_() {
  if (this->grid_time_deviation_sensor_ == nullptr)
    return;
  const double value = this->grid_time_.deviation();
  this->grid_time_pref_.save(&value);
  this->grid_time_saved_us_ = now_us();
}

void GridFrequencyComponent::reset_grid_time() {
  this->grid_time_.reset_deviation();
  this->save_grid_time_();
  global_preferences->sync();
  if (this->grid_time_deviation_sensor_ != nullptr)
    this->grid_time_deviation_sensor_->publish_state(0.0f);
  ESP_LOGI(TAG, "Grid time deviation reset to 0");
}

void GridFrequencyComponent::publish_grid_time_(bool fresh) {
  if (fresh && now_us() - this->grid_time_saved_us_ >= GRID_TIME_SAVE_INTERVAL_US)
    this->save_grid_time_();
  if (this->grid_time_deviation_sensor_ != nullptr)
    this->grid_time_deviation_sensor_->publish_state(this->grid_time_.deviation());
  if (this->rocof_sensor_ != nullptr)
    this->rocof_sensor_->publish_state(fresh ? this->grid_time_.rocof() : NAN);
}

void GridFrequencyComponent::on_time_sync_() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const int64_t timer_us = now_us();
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

void GridFrequencyComponent::on_shutdown() {
  // planned restart (update, reboot button): keep the grid time up to date
  this->save_grid_time_();
  global_preferences->sync();
  this->adc_.stop();
}

void GridFrequencyComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Grid frequency:");
  this->adc_.dump_config();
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
  LOG_SENSOR("  ", "Grid time deviation", this->grid_time_deviation_sensor_);
  LOG_SENSOR("  ", "RoCoF", this->rocof_sensor_);
  if (this->is_failed())
    ESP_LOGE(TAG, "  Setup failed, see the log above");
}

}  // namespace grid_frequency
}  // namespace esphome
