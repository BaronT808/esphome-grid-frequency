// Level of a ripple control signal (Tonfrequenz-Rundsteuerung), experimental
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// Grid operators switch tariffs, night storage heaters or street lights with
// short tone bursts on the mains, e.g. 216 2/3 Hz. The antenna picks them up
// together with the 50 Hz hum.
//
// Two Goertzel filters run over windows of exactly 9 mains periods (180 ms at
// 50 Hz): one at the mains frequency, one at the ripple frequency. Ripple
// frequencies that are a multiple of 50/3 Hz (183 1/3, 216 2/3, 283 1/3 ...)
// then fit a whole number of periods into the window as well, so the hum and
// its harmonics cancel out. A Hann window keeps it that way when the grid is
// not exactly at 50 Hz (the harmonics then move a little).
//
// The result is the ripple amplitude in % of the mains amplitude. This ratio
// does not depend on where the wire lies. The highest value since the last
// take_peak() is kept, so pulses of 180 ms and longer are not missed between
// two updates.
//
// Pure C++ without ESP-IDF, so it is tested on the PC (tools/test_estimator.cpp).
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

class RippleDetector {
 public:
  // fs: rate of the values passed to add(); mains: 50 or 60 Hz;
  // ripple: tone frequency in Hz
  void configure(double fs, double mains, double ripple) {
    this->window_ = static_cast<uint32_t>(std::lround(PERIODS * fs / mains));
    if (this->window_ < 8)
      this->window_ = 8;
    this->coeff_mains_ = 2.0 * std::cos(2.0 * M_PI * mains / fs);
    this->coeff_ripple_ = 2.0 * std::cos(2.0 * M_PI * ripple / fs);
    this->rot_c_ = std::cos(2.0 * M_PI / this->window_);
    this->rot_s_ = std::sin(2.0 * M_PI / this->window_);
    this->reset();
  }

  void reset() {
    this->n_ = 0;
    this->m1_ = this->m2_ = this->r1_ = this->r2_ = 0.0;
    this->wc_ = 1.0;
    this->ws_ = 0.0;
    this->peak_ = -1.0;
    this->last_ = -1.0;
  }

  void add(double x) {
    // Hann window 0.5 - 0.5 cos(2 pi n / N), cosine by rotation
    const double w = 0.5 - 0.5 * this->wc_;
    const double c = this->wc_ * this->rot_c_ - this->ws_ * this->rot_s_;
    this->ws_ = this->ws_ * this->rot_c_ + this->wc_ * this->rot_s_;
    this->wc_ = c;
    // remove the offset (the ADC sits in the middle of its range) with a slow
    // running mean, then weight
    if (!this->dc_set_) {
      this->dc_ = x;
      this->dc_set_ = true;
    }
    this->dc_ += (x - this->dc_) * DC_ALPHA;
    x = (x - this->dc_) * w;
    const double m0 = x + this->coeff_mains_ * this->m1_ - this->m2_;
    this->m2_ = this->m1_;
    this->m1_ = m0;
    const double r0 = x + this->coeff_ripple_ * this->r1_ - this->r2_;
    this->r2_ = this->r1_;
    this->r1_ = r0;
    if (++this->n_ == this->window_)
      this->finish_window_();
  }

  // Highest level (% of mains) since the last call; negative if no window
  // was completed.
  float take_peak() {
    const float p = this->peak_;
    this->peak_ = -1.0f;
    return p;
  }
  float last() const { return this->last_; }
  uint32_t window() const { return this->window_; }

 protected:
  // squared magnitude of a Goertzel filter
  static double power_(double s1, double s2, double coeff) { return s1 * s1 + s2 * s2 - coeff * s1 * s2; }

  void finish_window_() {
    const double pm = power_(this->m1_, this->m2_, this->coeff_mains_);
    const double pr = power_(this->r1_, this->r2_, this->coeff_ripple_);
    this->last_ = pm > 0 ? static_cast<float>(100.0 * std::sqrt(pr / pm)) : 0.0f;
    if (this->last_ > this->peak_)
      this->peak_ = this->last_;
    this->n_ = 0;
    this->m1_ = this->m2_ = this->r1_ = this->r2_ = 0.0;
    this->wc_ = 1.0;
    this->ws_ = 0.0;
  }


  static constexpr double PERIODS = 9.0;
  static constexpr double DC_ALPHA = 1e-4;  // about 2 s at 5 kHz
  uint32_t window_{900};
  uint32_t n_{0};
  double coeff_mains_{0}, coeff_ripple_{0};
  double m1_{0}, m2_{0}, r1_{0}, r2_{0};
  double rot_c_{1}, rot_s_{0}, wc_{1}, ws_{0};
  double dc_{0};
  bool dc_set_{false};
  float peak_{-1.0f};
  float last_{-1.0f};
};

}  // namespace grid_frequency
}  // namespace esphome
