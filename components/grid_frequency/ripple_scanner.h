// Search for ripple control tones on many frequencies at once, experimental
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// Which frequency does the local grid operator use? This listens on all
// frequencies of a list at the same time (by default the ones known in
// Germany) and reports the one that stands out most.
//
// Same idea as RippleDetector: Hann-windowed Goertzel filters over 9 mains
// periods (180 ms at 50 Hz). The background differs from frequency to
// frequency (harmonics of the hum, noise from power supplies), so every
// frequency learns its own background level slowly (about 10 minutes) and
// only what lies above it counts, averaged over about 10 s. A telegram lasts
// many seconds and clearly rises above this background. The winner is the
// frequency that rises most compared with its own background; below three
// times its background it is taken as noise and nothing is reported.
//
// Frequencies that sit within 2 bins (11 Hz) of a mains harmonic cannot be
// told apart from the hum and are left out; frequencies within half a bin
// of each other are merged.
//
// Float instead of double: up to 64 filters at 5 kHz, and the ESP32 and
// ESP32-S3 only calculate float in hardware.
//
// Pure C++ without ESP-IDF, so it is tested on the PC (tools/test_estimator.cpp).
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

// Ripple control frequencies used in Germany (rundsteuerung.de, Wikipedia)
static const float RIPPLE_SCAN_DEFAULT[] = {
    166.667f, 168.0f,   175.0f,  180.0f,  183.333f, 187.0f,  190.0f,  194.0f,   198.0f,  206.0f,
    210.0f,   216.667f, 220.0f,  228.0f,  232.0f,   270.0f,  283.333f, 287.5f,  291.0f,  297.0f,
    308.333f, 316.667f, 325.0f,  375.0f,  383.333f, 390.0f,  396.0f,  410.0f,   420.0f,  425.0f,
    430.0f,   435.0f,   485.0f,  492.0f,  494.0f,   495.0f,  520.0f,  582.0f,   592.0f,  725.0f,
    735.0f};
static const int RIPPLE_SCAN_DEFAULT_COUNT = sizeof(RIPPLE_SCAN_DEFAULT) / sizeof(RIPPLE_SCAN_DEFAULT[0]);

class RippleScanner {
 public:
  static constexpr int MAX_FREQS = 64;

  // fs: rate of the values passed to add(); mains: 50 or 60 Hz
  void configure(float fs, float mains, const float *freqs, int count) {
    this->window_ = static_cast<uint32_t>(std::lround(PERIODS * fs / mains));
    const float bin = fs / this->window_;
    this->n_freqs_ = 0;
    for (int k = 0; k < count && this->n_freqs_ < MAX_FREQS; k++) {
      const float f = freqs[k];
      if (f < mains * 1.5f || f > fs * 0.45f)
        continue;
      const float h = std::round(f / mains) * mains;  // nearest harmonic
      if (std::fabs(f - h) < 2.0f * bin)
        continue;
      bool dup = false;
      for (int i = 0; i < this->n_freqs_; i++)
        if (std::fabs(this->freq_[i] - f) < 0.5f * bin)
          dup = true;
      if (dup)
        continue;
      this->freq_[this->n_freqs_++] = f;
    }
    this->coeff_mains_ = 2.0f * std::cos(2.0f * static_cast<float>(M_PI) * mains / fs);
    for (int i = 0; i < this->n_freqs_; i++)
      this->coeff_[i] = 2.0f * std::cos(2.0f * static_cast<float>(M_PI) * this->freq_[i] / fs);
    this->rot_c_ = std::cos(2.0 * M_PI / this->window_);
    this->rot_s_ = std::sin(2.0 * M_PI / this->window_);
    this->reset();
  }

  void reset() {
    this->n_ = 0;
    this->m1_ = this->m2_ = 0;
    for (int i = 0; i < MAX_FREQS; i++) {
      this->s1_[i] = this->s2_[i] = 0;
      this->base_[i] = 0;
      this->excess_[i] = 0;
    }
    this->wc_ = 1.0;
    this->ws_ = 0.0;
    this->mains_ = 0;
    this->learned_ = 0;
  }

  void add(double x) {
    const double w = 0.5 - 0.5 * this->wc_;
    const double c = this->wc_ * this->rot_c_ - this->ws_ * this->rot_s_;
    this->ws_ = this->ws_ * this->rot_c_ + this->wc_ * this->rot_s_;
    this->wc_ = c;
    if (!this->dc_set_) {
      this->dc_ = x;
      this->dc_set_ = true;
    }
    this->dc_ += (x - this->dc_) * DC_ALPHA;
    const float v = static_cast<float>((x - this->dc_) * w);
    const float m0 = v + this->coeff_mains_ * this->m1_ - this->m2_;
    this->m2_ = this->m1_;
    this->m1_ = m0;
    for (int i = 0; i < this->n_freqs_; i++) {
      const float s0 = v + this->coeff_[i] * this->s1_[i] - this->s2_[i];
      this->s2_[i] = this->s1_[i];
      this->s1_[i] = s0;
    }
    if (++this->n_ == this->window_)
      this->finish_window_();
  }

  // The frequency that stands out most over the last ~10 s, relative to its
  // own background, and its level (% of mains, background taken off).
  // Returns false while the background is still being learned.
  // ratio: how far the strongest frequency lies above its background (power
  // above background / background), also below the threshold.
  bool take(float &freq, float &level, float &ratio) {
    if (this->learned_ < WARMUP_WINDOWS || this->mains_ <= 0)
      return false;
    int best = -1;
    float best_ratio = 0;
    for (int i = 0; i < this->n_freqs_; i++) {
      const float ratio = this->base_[i] > 0 ? this->excess_[i] / this->base_[i] : 0.0f;
      if (this->excess_[i] > 0 && ratio > best_ratio) {
        best_ratio = ratio;
        best = i;
      }
    }
    this->last_ratio_ = best_ratio;
    ratio = best_ratio;
    // In a real house the background changes all the time (devices switch
    // on and off), and some frequency is often 50-100 % above it. A telegram
    // should lift its frequency to at least three times the background.
    if (best < 0 || best_ratio < MIN_RATIO) {
      freq = 0.0f;
      level = 0.0f;
      return true;
    }
    freq = this->freq_[best];
    level = 100.0f * std::sqrt(this->excess_[best] / this->mains_);
    return true;
  }

  int count() const { return this->n_freqs_; }
  // how far the winner rose above its background in the last take() (for tests)
  float last_ratio() const { return this->last_ratio_; }
  float frequency(int i) const { return this->freq_[i]; }
  uint32_t window() const { return this->window_; }

 protected:
  void finish_window_() {
    const float pm = this->m1_ * this->m1_ + this->m2_ * this->m2_ - this->coeff_mains_ * this->m1_ * this->m2_;
    // learn fast at first (plain average), then slowly
    const float alpha = this->learned_ < WARMUP_WINDOWS ? 1.0f / (this->learned_ + 1) : BASE_ALPHA;
    for (int i = 0; i < this->n_freqs_; i++) {
      const float p =
          this->s1_[i] * this->s1_[i] + this->s2_[i] * this->s2_[i] - this->coeff_[i] * this->s1_[i] * this->s2_[i];
      // power above the background, averaged over ~10 s; signed, so noise averages out
      this->excess_[i] += (p - this->base_[i] - this->excess_[i]) * AVG_ALPHA;
      // a telegram should not lift its own background: limit what one window adds
      const float limited = (this->learned_ >= WARMUP_WINDOWS && p > 4.0f * this->base_[i]) ? 4.0f * this->base_[i] : p;
      this->base_[i] += (limited - this->base_[i]) * alpha;
      this->s1_[i] = this->s2_[i] = 0;
    }
    if (this->learned_ < WARMUP_WINDOWS)
      this->learned_++;
    this->mains_ += (pm - this->mains_) * (this->mains_ > 0 ? AVG_ALPHA : 1.0f);
    this->n_ = 0;
    this->m1_ = this->m2_ = 0;
    this->wc_ = 1.0;
    this->ws_ = 0.0;
  }

  static constexpr double PERIODS = 9.0;
  static constexpr double DC_ALPHA = 1e-4;
  static constexpr float BASE_ALPHA = 3e-4f;        // about 10 minutes of 180 ms windows
  static constexpr float AVG_ALPHA = 0.018f;        // about 10 s
  static constexpr float MIN_RATIO = 2.0f;
  static constexpr uint32_t WARMUP_WINDOWS = 333;  // about 1 minute
  uint32_t window_{900};
  uint32_t n_{0};
  int n_freqs_{0};
  float freq_[MAX_FREQS]{};
  float coeff_[MAX_FREQS]{};
  float s1_[MAX_FREQS]{}, s2_[MAX_FREQS]{};
  float base_[MAX_FREQS]{};
  float excess_[MAX_FREQS]{};
  float coeff_mains_{0}, m1_{0}, m2_{0};
  double rot_c_{1}, rot_s_{0}, wc_{1}, ws_{0};
  double dc_{0};
  bool dc_set_{false};
  float mains_{0};
  float last_ratio_{0};
  uint32_t learned_{0};
};

}  // namespace grid_frequency
}  // namespace esphome
