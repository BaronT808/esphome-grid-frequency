// Self-calibration of the crystal against network time (calibration_ppm: auto)
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// The ADC and the ESP timer run from the same crystal, so a crystal that is off
// by x ppm shifts every frequency reading by about x ppm. The system time is
// corrected at every time sync (SNTP), while the ESP timer runs freely. Their
// difference therefore drifts by exactly the crystal error:
//
//   offset = system time - ESP timer      (µs)
//   d(offset)/dt = -crystal error          (µs per s = ppm)
//
// A straight line through the offsets taken right after each sync gives the
// crystal error. Single syncs are off by a few ms (network delay), but over
// many hours that averages out: 5 ms over 24 h is 0.06 ppm.
//
// The fit forgets old syncs with a time constant (default 48 h), so slow
// changes with temperature and ageing are followed. It is numerically stable
// (running means instead of raw sums), so it can run for months.
//
// Pure C++ without ESP-IDF, so it is tested on the PC (tools/test_estimator.cpp).
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

class ClockCalibrator {
 public:
  void set_time_constant(double seconds) { this->tau_ = seconds; }

  void reset() {
    this->count_ = 0;
    this->w_ = 0.0;
    this->mx_ = this->my_ = 0.0;
    this->cxx_ = this->cxy_ = this->cyy_ = 0.0;
    this->steps_ = 0;
  }

  // Call right after a time sync. timer_us: ESP timer, system_us: system time
  // (Unix time in µs). Returns false if the point was rejected and the fit
  // started over (the clock was set by hand or jumped).
  bool add_sync(int64_t timer_us, int64_t system_us) {
    const double x = timer_us * 1e-6;                              // s since boot
    const double y = static_cast<double>(system_us - timer_us);    // µs
    if (this->count_ > 0) {
      bool jump = x <= this->last_x_;  // timer went backwards: reboot without reset()
      if (!jump && this->count_ >= 2 && this->cxx_ > 0) {
        const double predicted = this->my_ + this->slope_() * (x - this->mx_);
        jump = std::fabs(y - predicted) > MAX_JUMP_US;
      }
      if (jump) {
        this->reset();
        this->resets_++;
        this->add_point_(x, y);
        return false;
      }
      // The sync really moved the clock (SNTP does this every time; a source
      // that only corrects whole seconds does it rarely).
      if (std::fabs(y - this->last_y_) > MIN_STEP_US)
        this->steps_++;
    }
    this->add_point_(x, y);
    return true;
  }

  // Crystal error in ppm, i.e. the value for calibration_ppm.
  double ppm() const { return this->cxx_ > 0 ? -this->slope_() : 0.0; }

  // Standard error of ppm(); infinite until enough points are there.
  double ppm_error() const {
    if (this->count_ < 3 || this->cxx_ <= 0 || this->w_ <= 2.0)
      return INFINITY;
    double ss = this->cyy_ - this->cxy_ * this->cxy_ / this->cxx_;
    if (ss < 0)
      ss = 0;
    const double var = ss / (this->w_ - 2.0);
    return std::sqrt(var / this->cxx_);
  }

  // Seconds covered by the points since the last reset.
  double span() const { return this->count_ > 0 ? this->last_x_ - this->first_x_ : 0.0; }
  uint32_t syncs() const { return this->count_; }
  // Syncs that actually corrected the clock.
  uint32_t steps() const { return this->steps_; }
  // How often the fit started over because the clock jumped.
  uint32_t resets() const { return this->resets_; }

  // Good enough to be used: enough syncs over enough time, small error and a
  // plausible size.
  bool valid() const {
    return this->count_ >= MIN_SYNCS && this->steps_ >= MIN_SYNCS && this->span() >= MIN_SPAN_S && this->ppm_error() <= MAX_ERROR_PPM &&
           std::fabs(this->ppm()) <= MAX_PPM;
  }

  static constexpr uint32_t MIN_SYNCS = 4;
  static constexpr double MIN_SPAN_S = 6.0 * 3600.0;
  static constexpr double MAX_ERROR_PPM = 0.5;
  static constexpr double MAX_PPM = 150.0;
  static constexpr double MAX_JUMP_US = 10.0e6;  // 10 s: someone set the clock
  static constexpr double MIN_STEP_US = 100.0;

 protected:
  double slope_() const { return this->cxy_ / this->cxx_; }  // µs per s

  void add_point_(double x, double y) {
    if (this->count_ == 0) {
      this->first_x_ = x;
    } else {
      // forget older points
      const double decay = std::exp(-(x - this->last_x_) / this->tau_);
      this->w_ *= decay;
      this->cxx_ *= decay;
      this->cxy_ *= decay;
      this->cyy_ *= decay;
    }
    // weighted Welford update with weight 1
    this->w_ += 1.0;
    const double dx = x - this->mx_;
    const double dy = y - this->my_;
    this->mx_ += dx / this->w_;
    this->my_ += dy / this->w_;
    this->cxx_ += dx * (x - this->mx_);
    this->cxy_ += dx * (y - this->my_);
    this->cyy_ += dy * (y - this->my_);
    this->last_x_ = x;
    this->last_y_ = y;
    this->count_++;
  }

  double tau_{48.0 * 3600.0};
  uint32_t count_{0};
  uint32_t resets_{0};
  uint32_t steps_{0};
  double w_{0.0};
  double mx_{0.0}, my_{0.0};
  double cxx_{0.0}, cxy_{0.0}, cyy_{0.0};
  double first_x_{0.0}, last_x_{0.0}, last_y_{0.0};
};

}  // namespace grid_frequency
}  // namespace esphome
