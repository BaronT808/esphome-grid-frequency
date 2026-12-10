// Grid frequency measurement – grid time deviation and RoCoF
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// Both are derived from the published frequency values:
//   - Grid time deviation: how far a clock driven by the grid (a synchronous
//     clock) has run ahead (+) or behind (-) of real time since the start.
//     Each interval adds (f / nominal - 1) * dt.
//   - RoCoF (rate of change of frequency): the difference of two consecutive
//     values divided by the time between them, in mHz/s.
//
// Pure C++ without ESPHome dependencies so it can be unit tested on a PC.
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

class GridTime {
 public:
  // Gaps up to this long are bridged with the mean of the values on both
  // sides. Longer gaps (no signal, restart) count as nominal frequency.
  static constexpr double kMaxBridge = 30.0;
  // RoCoF only from two values at most this far apart.
  static constexpr double kMaxRocofSpan = 10.0;

  void set_nominal(double nominal) { this->nominal_ = nominal; }

  // A published frequency value `f` (Hz) at time `t` (s, monotonic).
  void add(double t, double f) {
    this->rocof_ = NAN;
    if (this->has_last_) {
      const double dt = t - this->last_t_;
      if (dt > 0.0 && dt <= kMaxBridge) {
        this->deviation_ += ((f + this->last_f_) / 2.0 / this->nominal_ - 1.0) * dt;
        this->covered_ += dt;
      } else if (dt > 0.0) {
        this->gaps_++;
      }
      if (dt > 0.0 && dt <= kMaxRocofSpan)
        this->rocof_ = (f - this->last_f_) / dt * 1000.0;
    }
    this->last_t_ = t;
    this->last_f_ = f;
    this->has_last_ = true;
  }

  // Continue from a value stored before a restart. The time without
  // measurement counts as nominal.
  void restore(double deviation) { this->deviation_ = deviation; }
  // Start over at 0 (button "reset grid time").
  void reset_deviation() {
    this->deviation_ = 0.0;
    this->covered_ = 0.0;
  }

  double deviation() const { return this->deviation_; }  // s
  double rocof() const { return this->rocof_; }          // mHz/s, NAN if unknown
  double covered() const { return this->covered_; }      // s of measured time
  uint32_t gaps() const { return this->gaps_; }          // gaps counted as nominal

 protected:
  double nominal_{50.0};
  double deviation_{0.0};
  double covered_{0.0};
  double rocof_{NAN};
  double last_t_{0.0};
  double last_f_{0.0};
  bool has_last_{false};
  uint32_t gaps_{0};
};

}  // namespace grid_frequency
}  // namespace esphome
