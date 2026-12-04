// Grid frequency measurement – jump filter
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// The grid frequency changes slowly: thousands of spinning generators keep it
// steady. A value far away from the previous one (and from the current trend,
// so a steady ramp passes) is therefore held back for one update. It is published once the next value confirms it (still away
// from the old level, in the same direction). A value that the next one
// contradicts is dropped. A real event is never suppressed, only delayed by
// one update.
//
// Pure C++ without ESPHome dependencies so it can be unit tested on a PC.
#pragma once

#include <cmath>
#include <cstdint>

namespace esphome {
namespace grid_frequency {

class JumpFilter {
 public:
  enum class Action : uint8_t {
    PUBLISH,  // publish `value`
    HOLD,     // keep the previous state for now
    CLEAR,    // no trustworthy value: publish "unknown"
  };

  struct Output {
    Action action;
    double value;
  };

  // A step larger than this (Hz) counts as a jump. 0 turns the filter off.
  void set_max_jump(double hz) { this->max_jump_ = hz; }
  double max_jump() const { return this->max_jump_; }

  // Forget everything, e.g. after a gap in the measurement.
  void reset() {
    this->has_last_ = false;
    this->has_pending_ = false;
    this->held_ = 0;
    this->trend_ = 0.0;
  }

  uint32_t rejected() const { return this->rejected_; }

  Output feed(double f) {
    if (this->max_jump_ <= 0.0)
      return this->accept_(f);

    if (!this->has_last_) {
      // No reference yet: two values that agree start the series.
      if (this->has_pending_ && std::fabs(f - this->pending_) <= this->max_jump_)
        return this->accept_(f);
      this->pending_ = f;
      this->has_pending_ = true;
      return {Action::CLEAR, 0.0};
    }

    const double d = f - this->last_;
    if (std::fabs(d) <= this->max_jump_ || std::fabs(d - this->trend_) <= this->max_jump_) {
      if (this->has_pending_)
        this->rejected_++;  // the held value was an outlier
      return this->accept_(f);
    }

    // f is far away from the last published value.
    if (this->has_pending_ && (this->pending_ - this->last_) * d > 0.0)
      return this->accept_(f, this->held_ + 1);  // confirmed: still away, same direction

    if (this->has_pending_)
      this->rejected_++;
    this->pending_ = f;
    this->has_pending_ = true;
    if (++this->held_ >= kMaxHeld) {
      // Values keep jumping around: nothing here is trustworthy.
      this->reset();
      return {Action::CLEAR, 0.0};
    }
    return {Action::HOLD, 0.0};
  }

 protected:
  static constexpr uint32_t kMaxHeld = 3;

  // `updates`: how many updates passed since the last published value
  Output accept_(double f, uint32_t updates = 1) {
    if (this->has_last_)
      this->trend_ = (f - this->last_) / updates;
    this->last_ = f;
    this->has_last_ = true;
    this->has_pending_ = false;
    this->held_ = 0;
    return {Action::PUBLISH, f};
  }

  double max_jump_{0.05};
  double last_{0.0};
  double pending_{0.0};
  double trend_{0.0};  // change per update of the published values
  bool has_last_{false};
  bool has_pending_{false};
  uint32_t held_{0};
  uint32_t rejected_{0};
};

}  // namespace grid_frequency
}  // namespace esphome
