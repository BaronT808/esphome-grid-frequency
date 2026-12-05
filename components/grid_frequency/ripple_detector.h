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
// Noise on the wire (switching power supplies, LED drivers) also lands at the
// ripple frequency. So up to two more filters listen next to it, at least
// 3 bins away from the tone and from every mains harmonic, and their power
// is taken off: only what stands out above the neighbourhood remains.
//
// The result is the ripple amplitude in % of the mains amplitude, so it does
// not depend on where the wire lies. take_level() averages the power of all
// windows since the last call, which keeps random noise peaks small.
//
// Pure C++ without ESP-IDF, so it is tested on the PC (tools/test_estimator.cpp).
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

class RippleDetector {
 public:
  static constexpr int MAX_REFS = 2;

  // fs: rate of the values passed to add(); mains: 50 or 60 Hz;
  // ripple: tone frequency in Hz
  void configure(double fs, double mains, double ripple) {
    this->window_ = static_cast<uint32_t>(std::lround(PERIODS * fs / mains));
    if (this->window_ < 8)
      this->window_ = 8;
    const double bin = fs / this->window_;
    this->freq_[0] = mains;
    this->freq_[1] = ripple;
    this->refs_ = 0;
    // noise references: nearest free bins on each side
    for (int side = -1; side <= 1; side += 2) {
      for (int k = 3; k <= 15; k++) {
        const double f = ripple + side * k * bin;
        if (f < 1.5 * mains || f > 0.45 * fs)
          break;
        const double h = std::round(f / mains) * mains;  // nearest harmonic
        if (std::fabs(f - h) < 3.0 * bin)
          continue;
        this->freq_[2 + this->refs_++] = f;
        break;
      }
    }
    for (int i = 0; i < 2 + this->refs_; i++)
      this->coeff_[i] = 2.0 * std::cos(2.0 * M_PI * this->freq_[i] / fs);
    this->rot_c_ = std::cos(2.0 * M_PI / this->window_);
    this->rot_s_ = std::sin(2.0 * M_PI / this->window_);
    this->reset();
  }

  void reset() {
    this->n_ = 0;
    for (int i = 0; i < 2 + MAX_REFS; i++)
      this->s1_[i] = this->s2_[i] = 0.0;
    this->wc_ = 1.0;
    this->ws_ = 0.0;
    this->sum_mains_ = this->sum_ripple_ = this->sum_noise_ = 0.0;
    this->windows_ = 0;
    this->last_ = -1.0f;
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
    for (int i = 0; i < 2 + this->refs_; i++) {
      const double s0 = x + this->coeff_[i] * this->s1_[i] - this->s2_[i];
      this->s2_[i] = this->s1_[i];
      this->s1_[i] = s0;
    }
    if (++this->n_ == this->window_)
      this->finish_window_();
  }

  // Ripple level (% of mains) averaged over all windows since the last call,
  // noise taken off; negative if no window was completed.
  float take_level() {
    if (this->windows_ == 0)
      return -1.0f;
    const float l = level_(this->sum_mains_, this->sum_ripple_, this->sum_noise_);
    this->sum_mains_ = this->sum_ripple_ = this->sum_noise_ = 0.0;
    this->windows_ = 0;
    return l;
  }
  // level of the last single window (for tests)
  float last() const { return this->last_; }
  uint32_t window() const { return this->window_; }
  int refs() const { return this->refs_; }
  double ref_frequency(int i) const { return this->freq_[2 + i]; }

 protected:
  // squared magnitude of a Goertzel filter
  double power_(int i) const {
    return this->s1_[i] * this->s1_[i] + this->s2_[i] * this->s2_[i] - this->coeff_[i] * this->s1_[i] * this->s2_[i];
  }
  static float level_(double pm, double pr, double pn) {
    if (pm <= 0)
      return 0.0f;
    const double net = pr - pn;
    return net > 0 ? static_cast<float>(100.0 * std::sqrt(net / pm)) : 0.0f;
  }

  void finish_window_() {
    const double pm = this->power_(0);
    const double pr = this->power_(1);
    double pn = 0;
    for (int i = 0; i < this->refs_; i++)
      pn += this->power_(2 + i);
    if (this->refs_ > 0)
      pn /= this->refs_;
    this->last_ = level_(pm, pr, pn);
    this->sum_mains_ += pm;
    this->sum_ripple_ += pr;
    this->sum_noise_ += pn;
    this->windows_++;
    this->n_ = 0;
    for (int i = 0; i < 2 + MAX_REFS; i++)
      this->s1_[i] = this->s2_[i] = 0.0;
    this->wc_ = 1.0;
    this->ws_ = 0.0;
  }

  static constexpr double PERIODS = 9.0;
  static constexpr double DC_ALPHA = 1e-4;  // about 2 s at 5 kHz
  uint32_t window_{900};
  uint32_t n_{0};
  int refs_{0};
  // filter 0: mains, 1: ripple, 2..: noise references
  double freq_[2 + MAX_REFS]{};
  double coeff_[2 + MAX_REFS]{};
  double s1_[2 + MAX_REFS]{}, s2_[2 + MAX_REFS]{};
  double rot_c_{1}, rot_s_{0}, wc_{1}, ws_{0};
  double dc_{0};
  bool dc_set_{false};
  double sum_mains_{0}, sum_ripple_{0}, sum_noise_{0};
  uint32_t windows_{0};
  float last_{-1.0f};
};

}  // namespace grid_frequency
}  // namespace esphome
