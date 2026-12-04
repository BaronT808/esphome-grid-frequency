// Grid frequency measurement – phase estimator
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// Idea and measuring principle (wire antenna, phase method) inspired by
// GridFrequency by Bertrik Sikken / revspace (MIT). This file is an
// independent implementation.
//
// Pure C++ without ESPHome/ESP-IDF dependencies so it can be unit tested on a
// PC. How it works:
//   1. Mix the signal with a complex reference at the nominal frequency
//      (50 Hz). The grid signal becomes a slowly turning phasor near 0 Hz.
//   2. Low-pass with three cascaded moving averages, each exactly one nominal
//      period long. Their zeros sit at 50, 100, 150 Hz ... and remove the DC
//      offset, the mirror image and the harmonics.
//   3. Take the phase of the filtered phasor 100 times per second and unwrap it.
//   4. The slope of a least-squares line through the phase over the report
//      window is the deviation from the nominal frequency.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace esphome {
namespace grid_frequency {

struct EstimatorResult {
  bool valid;
  double frequency;  // Hz, valid at `time`
  double time;       // s since start: mean time of the phase points
  double level;      // amplitude of the grid tone relative to full scale, 0..1
  double quality;    // share of the AC power that is the grid tone, 0..1
  double residual;   // RMS deviation of the phase from the fitted line, rad
  uint32_t points;   // phase points used
};

class PhaseEstimator {
 public:
  static constexpr int kStages = 3;
  static constexpr double kPointRate = 100.0;  // phase points per second

  void configure(double sample_rate, double nominal, double full_scale) {
    this->nominal_ = nominal;
    this->full_scale_ = full_scale;
    this->ref_c_ = 1.0;
    this->ref_s_ = 0.0;
    this->set_sample_rate(sample_rate);
    this->reset();
  }

  // The rate can be refined at runtime from a measured value.
  void set_sample_rate(double sample_rate) {
    this->sample_rate_ = sample_rate;
    const double step = 2.0 * M_PI * this->nominal_ / sample_rate;
    this->step_c_ = std::cos(step);
    this->step_s_ = std::sin(step);
    const uint32_t len = static_cast<uint32_t>(std::lround(sample_rate / this->nominal_));
    if (len != this->ma_len_) {
      this->ma_len_ = len < 4 ? 4 : len;
      for (auto &stage : this->stages_)
        stage.resize(this->ma_len_);
      this->filled_ = 0;
    }
    this->decimation_ = static_cast<uint32_t>(std::lround(sample_rate / kPointRate));
    if (this->decimation_ < 1)
      this->decimation_ = 1;
  }

  double sample_rate() const { return this->sample_rate_; }

  void reset() {
    for (auto &stage : this->stages_)
      stage.clear();
    this->filled_ = 0;
    this->sample_index_ = 0;
    this->time_ = 0.0;
    this->have_phase_ = false;
    this->clear_window_();
  }

  void add(double x) {
    // 1. mix down: z = x * e^{-j wt}
    double re = x * this->ref_c_;
    double im = -x * this->ref_s_;
    const double c = this->ref_c_ * this->step_c_ - this->ref_s_ * this->step_s_;
    const double s = this->ref_s_ * this->step_c_ + this->ref_c_ * this->step_s_;
    this->ref_c_ = c;
    this->ref_s_ = s;
    if ((this->sample_index_ & 0x3FF) == 0) {
      const double norm = std::sqrt(c * c + s * s);
      this->ref_c_ /= norm;
      this->ref_s_ /= norm;
    }
    // 2. cascaded moving averages
    for (auto &stage : this->stages_)
      stage.push(re, im);
    if (this->filled_ < kStages * this->ma_len_)
      this->filled_++;

    // AC power of the raw signal for the quality figure
    this->win_sum_ += x;
    this->win_sum_sq_ += x * x;
    this->win_samples_++;

    this->sample_index_++;
    // running time, so a refined sample rate never makes the clock jump
    this->time_ += 1.0 / this->sample_rate_;
    if (this->filled_ < kStages * this->ma_len_ || (this->sample_index_ % this->decimation_) != 0)
      return;

    // 3. phase point
    const double fre = this->stages_[kStages - 1].mean_re;
    const double fim = this->stages_[kStages - 1].mean_im;
    const double amplitude = 2.0 * std::sqrt(fre * fre + fim * fim);
    double phase = std::atan2(fim, fre);
    if (this->have_phase_) {
      double delta = phase - this->last_wrapped_;
      while (delta > M_PI)
        delta -= 2.0 * M_PI;
      while (delta < -M_PI)
        delta += 2.0 * M_PI;
      this->unwrapped_ += delta;
    } else {
      this->unwrapped_ = phase;
      this->have_phase_ = true;
    }
    this->last_wrapped_ = phase;
    // time stamp corrected for the group delay of the filter chain
    const double delay = kStages * (this->ma_len_ - 1) / 2.0;
    const double t = this->time_ - delay / this->sample_rate_;
    this->win_t_.push_back(t);
    this->win_phase_.push_back(this->unwrapped_);
    this->win_amp_sum_ += amplitude;
  }

  // 4. Close the report window and compute the frequency.
  EstimatorResult take_result() {
    EstimatorResult r{false, 0.0, 0.0, 0.0, 0.0, 0.0, 0};
    const size_t n = this->win_t_.size();
    r.points = static_cast<uint32_t>(n);
    if (n >= 3) {
      double mt = 0, mp = 0;
      for (size_t k = 0; k < n; k++) {
        mt += this->win_t_[k];
        mp += this->win_phase_[k];
      }
      mt /= n;
      mp /= n;
      double stt = 0, stp = 0;
      for (size_t k = 0; k < n; k++) {
        const double dt = this->win_t_[k] - mt;
        stt += dt * dt;
        stp += dt * (this->win_phase_[k] - mp);
      }
      r.time = mt;
      if (stt > 0) {
        const double slope = stp / stt;  // rad/s
        r.frequency = this->nominal_ + slope / (2.0 * M_PI);
        double res = 0;
        for (size_t k = 0; k < n; k++) {
          const double e = this->win_phase_[k] - (mp + slope * (this->win_t_[k] - mt));
          res += e * e;
        }
        r.residual = std::sqrt(res / n);
        r.valid = true;
      }
      const double amplitude = this->win_amp_sum_ / n;
      r.level = amplitude / this->full_scale_;
      const double mean = this->win_sum_ / this->win_samples_;
      double ac_power = this->win_sum_sq_ / this->win_samples_ - mean * mean;
      if (ac_power < 1e-12)
        ac_power = 1e-12;
      r.quality = (amplitude * amplitude / 2.0) / ac_power;
      if (r.quality > 1.0)
        r.quality = 1.0;
    }
    this->clear_window_();
    return r;
  }

 protected:
  struct MovingAverage {
    std::vector<double> buf_re, buf_im;
    uint32_t pos{0}, count{0};
    double sum_re{0}, sum_im{0};
    double mean_re{0}, mean_im{0};

    void resize(uint32_t len) {
      buf_re.assign(len, 0.0);
      buf_im.assign(len, 0.0);
      clear();
    }
    void clear() {
      std::fill(buf_re.begin(), buf_re.end(), 0.0);
      std::fill(buf_im.begin(), buf_im.end(), 0.0);
      pos = count = 0;
      sum_re = sum_im = mean_re = mean_im = 0.0;
    }
    // Pushes (re, im) and replaces them with the stage output.
    void push(double &re, double &im) {
      const uint32_t len = static_cast<uint32_t>(buf_re.size());
      sum_re += re - buf_re[pos];
      sum_im += im - buf_im[pos];
      buf_re[pos] = re;
      buf_im[pos] = im;
      pos = (pos + 1) % len;
      if (count < len)
        count++;
      // re-sum now and then to stop rounding errors from piling up
      if (pos == 0) {
        sum_re = sum_im = 0.0;
        for (uint32_t k = 0; k < len; k++) {
          sum_re += buf_re[k];
          sum_im += buf_im[k];
        }
      }
      mean_re = sum_re / len;
      mean_im = sum_im / len;
      re = mean_re;
      im = mean_im;
    }
  };

  void clear_window_() {
    this->win_t_.clear();
    this->win_phase_.clear();
    this->win_amp_sum_ = 0.0;
    this->win_sum_ = 0.0;
    this->win_sum_sq_ = 0.0;
    this->win_samples_ = 0;
  }

  double nominal_{50.0};
  double full_scale_{4095.0};
  double sample_rate_{5000.0};
  double step_c_{1.0}, step_s_{0.0};
  double ref_c_{1.0}, ref_s_{0.0};
  MovingAverage stages_[kStages];
  uint32_t ma_len_{0};
  uint32_t filled_{0};
  uint32_t decimation_{50};
  uint64_t sample_index_{0};
  double time_{0.0};
  bool have_phase_{false};
  double last_wrapped_{0.0};
  double unwrapped_{0.0};
  std::vector<double> win_t_, win_phase_;
  double win_amp_sum_{0.0};
  double win_sum_{0.0}, win_sum_sq_{0.0};
  uint64_t win_samples_{0};
};

}  // namespace grid_frequency
}  // namespace esphome
