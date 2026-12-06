// Grid frequency measurement for ESPHome
// Copyright (C) 2026 BaronT808 – GPL-3.0
#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
#include "esphome/components/sensor/sensor.h"
#ifdef USE_GRID_FREQUENCY_AUTO_CALIBRATION
#include "esphome/components/time/real_time_clock.h"
#endif
#include "clock_calibrator.h"
#include "jump_filter.h"
#include "phase_estimator.h"
#include "ripple_detector.h"
#include "ripple_scanner.h"

#include <esp_adc/adc_continuous.h>

namespace esphome {
namespace grid_frequency {

class GridFrequencyComponent : public PollingComponent {
 public:
  void set_gpio(int gpio) { this->gpio_ = gpio; }
  void set_nominal_frequency(int nominal) { this->nominal_ = nominal; }
  void set_calibration_ppm(float ppm) { this->calibration_ppm_ = ppm; }
  void set_sample_rate(uint32_t rate) { this->sample_rate_ = rate; }
  void set_min_signal_level(float percent) { this->min_signal_level_ = percent; }
  void set_min_quality(float percent) { this->min_quality_ = percent; }
  void set_max_jump(float hz) { this->jump_filter_.set_max_jump(hz); }

  void set_frequency_sensor(sensor::Sensor *s) { this->frequency_sensor_ = s; }
  void set_signal_level_sensor(sensor::Sensor *s) { this->signal_level_sensor_ = s; }
  void set_quality_sensor(sensor::Sensor *s) { this->quality_sensor_ = s; }
  void set_adc_restarts_sensor(sensor::Sensor *s) { this->adc_restarts_sensor_ = s; }
  void set_buffer_overflows_sensor(sensor::Sensor *s) { this->buffer_overflows_sensor_ = s; }
  void set_rejected_outliers_sensor(sensor::Sensor *s) { this->rejected_outliers_sensor_ = s; }
  void set_measured_sample_rate_sensor(sensor::Sensor *s) { this->measured_sample_rate_sensor_ = s; }
  void set_calibration_sensor(sensor::Sensor *s) { this->calibration_sensor_ = s; }
  void set_ripple_control_sensor(sensor::Sensor *s) { this->ripple_control_sensor_ = s; }
  void set_ripple_frequency(float f) { this->ripple_frequency_ = f; }
  void set_ripple_scan_frequency_sensor(sensor::Sensor *s) { this->ripple_scan_frequency_sensor_ = s; }
  void set_ripple_scan_level_sensor(sensor::Sensor *s) { this->ripple_scan_level_sensor_ = s; }
  void set_ripple_scan_ratio_sensor(sensor::Sensor *s) { this->ripple_scan_ratio_sensor_ = s; }
#ifdef USE_GRID_FREQUENCY_AUTO_CALIBRATION
  void set_auto_calibration(time::RealTimeClock *clock) { this->clock_ = clock; }
#endif

  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  bool start_adc_();
  void stop_adc_();
  void restart_adc_();
  void read_samples_();
  void refine_sample_rate_();
  void publish_diagnostics_();
  void on_time_sync_();
  static void publish_counter_(sensor::Sensor *s, uint32_t value);

  int gpio_{-1};
  int nominal_{50};
  float calibration_ppm_{0.0f};
  uint32_t sample_rate_{20000};
  float min_signal_level_{1.0f};
  float min_quality_{30.0f};

  sensor::Sensor *frequency_sensor_{nullptr};
  sensor::Sensor *signal_level_sensor_{nullptr};
  sensor::Sensor *quality_sensor_{nullptr};
  sensor::Sensor *adc_restarts_sensor_{nullptr};
  sensor::Sensor *buffer_overflows_sensor_{nullptr};
  sensor::Sensor *rejected_outliers_sensor_{nullptr};
  sensor::Sensor *measured_sample_rate_sensor_{nullptr};
  sensor::Sensor *calibration_sensor_{nullptr};
  sensor::Sensor *ripple_control_sensor_{nullptr};
  float ripple_frequency_{216.6667f};
  RippleDetector ripple_;
  sensor::Sensor *ripple_scan_frequency_sensor_{nullptr};
  sensor::Sensor *ripple_scan_level_sensor_{nullptr};
  sensor::Sensor *ripple_scan_ratio_sensor_{nullptr};
  RippleScanner *ripple_scanner_{nullptr};  // only allocated when used (~1.5 kB)
  bool ripple_scan_hit_{false};

  // calibration_ppm: auto
#ifdef USE_GRID_FREQUENCY_AUTO_CALIBRATION
  time::RealTimeClock *clock_{nullptr};
#endif
  ClockCalibrator clock_calibrator_;
  ESPPreferenceObject calibration_pref_;
  float saved_ppm_{NAN};
  int64_t saved_us_{0};

  adc_continuous_handle_t handle_{nullptr};
  adc_unit_t unit_{ADC_UNIT_1};
  adc_channel_t channel_{ADC_CHANNEL_0};

  PhaseEstimator estimator_;
  JumpFilter jump_filter_;
  uint32_t decimation_{4};
  uint32_t dec_count_{0};
  uint32_t dec_sum_{0};

  // Measured sample rate: samples counted against the ESP timer, which runs
  // from the same crystal. Refined over a growing time span.
  uint64_t raw_count_{0};
  int64_t last_read_us_{0};
  uint64_t base_count_{0};
  int64_t base_us_{0};
  bool base_set_{false};
  double measured_rate_{0.0};
  uint32_t overflows_{0};

  // Watchdog: time of the last sample and how often the ADC was restarted.
  int64_t last_data_us_{0};
  int64_t warmup_until_us_{0};
  uint32_t restarts_{0};

  uint8_t buffer_[256];
};

}  // namespace grid_frequency
}  // namespace esphome
