// Host test for the phase estimator:
//   g++ -O2 -std=c++17 -I components tools/test_estimator.cpp -o test && ./test
#include <cstdio>
#include <cmath>
#include <random>
#include "grid_frequency/clock_calibrator.h"
#include "grid_frequency/grid_time.h"
#include "grid_frequency/jump_filter.h"
#include "grid_frequency/phase_estimator.h"
using namespace esphome::grid_frequency;

struct Run { double mean_err, max_err, quality, level; int n; };

// f(t) = f0 + ramp*t (+ step at step_t)
static Run run(double f0, double seconds, double amp, double noise, double harmonic,
               double fs = 5000, double fs_assumed = 0, double ramp = 0,
               double step_t = -1, double step = 0, double window = 1.0) {
  PhaseEstimator est;
  est.configure(fs_assumed > 0 ? fs_assumed : fs, 50.0, 2048.0);
  std::mt19937 rng(7); std::normal_distribution<double> nd(0.0, noise > 0 ? noise : 1e-9);
  double phase = 0.7, sum = 0, mx = 0, q = 0, lv = 0; int n = 0;
  const long per_window = (long)(fs * window);
  for (long k = 1; k <= (long)(fs * seconds); k++) {
    double t = k / fs;
    double f = f0 + ramp * t + ((step_t >= 0 && t >= step_t) ? step : 0);
    phase += 2 * M_PI * f / fs;
    est.add(1800 + amp * std::cos(phase) + harmonic * amp * std::cos(3 * phase + 0.3) + nd(rng));
    if (k % per_window == 0) {
      EstimatorResult r = est.take_result();
      double centre = r.time;
      if (!r.valid || t < 3.0 + window) continue;
      if (step_t >= 0 && std::fabs(t - step_t) < 2.0) continue;  // window spans the step
      double truth = f0 + ramp * centre + ((step_t >= 0 && centre >= step_t) ? step : 0);
      double err = std::fabs(r.frequency - truth);
      sum += err; if (err > mx) mx = err;
      q += r.quality; lv += r.level; n++;
    }
  }
  return {n ? sum / n : 1e9, mx, n ? q / n : 0, n ? lv / n : 0, n};
}

int main() {
  int fails = 0;
  auto check = [&](const char *name, Run r, double mean_lim, double max_lim) {
    bool ok = r.n > 0 && r.mean_err <= mean_lim && r.max_err <= max_lim;
    printf("%-38s mean %8.4f mHz  max %8.4f mHz  quality %.2f level %.3f  %s\n", name,
           r.mean_err * 1000, r.max_err * 1000, r.quality, r.level, ok ? "OK" : "FAIL");
    if (!ok) fails++;
  };
  check("clean 49.987 Hz", run(49.987, 30, 500, 0, 0), 0.02e-3, 0.05e-3);
  check("clean 50.123 Hz", run(50.123, 30, 500, 0, 0), 0.02e-3, 0.05e-3);
  check("strong 3rd harmonic (50 %)", run(50.02, 30, 500, 5, 0.5), 0.2e-3, 0.5e-3);
  check("49.0 Hz (load shedding)", run(49.0, 30, 500, 5, 0.2), 0.2e-3, 0.5e-3);
  check("47.5 Hz (collapse limit)", run(47.5, 30, 500, 5, 0.2), 0.5e-3, 1e-3);
  check("51.5 Hz", run(51.5, 30, 500, 5, 0.2), 0.5e-3, 1e-3);
  check("weak antenna (SNR ~0 dB), 1 s window", run(49.993, 120, 60, 40, 0.3), 8e-3, 25e-3);
  check("weak antenna (SNR ~0 dB), 10 s window", run(49.993, 600, 60, 40, 0.3, 5000, 0, 0, -1, 0, 10), 0.5e-3, 1.5e-3);
  check("very weak (SNR -9 dB), 10 s window", run(50.004, 600, 20, 40, 0.3, 5000, 0, 0, -1, 0, 10), 1.5e-3, 5e-3);
  check("ramp -50 mHz/s", run(50.0, 20, 500, 5, 0.2, 5000, 0, -0.05), 0.5e-3, 1e-3);
  check("step +100 mHz", run(49.95, 30, 500, 5, 0.2, 5000, 0, 0, 15.0, 0.1), 0.2e-3, 0.5e-3);
  check("sample rate 5000.37 Hz (real ADC)", run(50.01, 30, 500, 5, 0.2, 5000.37, 5000.37), 0.2e-3, 0.5e-3);
  Run off = run(50.0, 30, 500, 0, 0, 5000, 5000 * (1 + 20e-6));
  printf("%-38s mean %8.4f mHz (expected ~1.0 mHz for 20 ppm)\n", "assumed rate off by 20 ppm", off.mean_err * 1000);
  if (std::fabs(off.mean_err - 1.0e-3) > 0.05e-3) { printf("FAIL\n"); fails++; }

  // ---- jump filter ----
  using A = JumpFilter::Action;
  auto expect = [&](const char *name, bool ok) {
    printf("%-38s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) fails++;
  };
  {
    JumpFilter j;  // default 50 mHz
    bool ok = j.feed(50.020).action == A::CLEAR;        // no reference yet
    ok &= j.feed(50.021).action == A::PUBLISH;          // two agreeing values start
    ok &= j.feed(50.023).action == A::PUBLISH;
    expect("jump filter: start needs two values", ok);
    ok = j.feed(50.480).action == A::HOLD;              // outlier held back
    auto o = j.feed(50.022);                            // back to normal
    ok &= o.action == A::PUBLISH && std::fabs(o.value - 50.022) < 1e-9 && j.rejected() == 1;
    expect("jump filter: single outlier dropped", ok);
    ok = j.feed(49.900).action == A::HOLD;              // real drop ...
    o = j.feed(49.880);                                 // ... confirmed
    ok &= o.action == A::PUBLISH && std::fabs(o.value - 49.880) < 1e-9;
    expect("jump filter: real step confirmed", ok);
    // steep real ramp: -0.5 Hz per update
    ok = j.feed(49.380).action == A::HOLD;
    ok &= j.feed(48.880).action == A::PUBLISH;
    ok &= j.feed(48.380).action == A::PUBLISH;          // follows the trend now
    ok &= j.feed(47.880).action == A::PUBLISH;
    ok &= j.feed(48.300).action == A::HOLD;             // outlier against the trend
    ok &= j.feed(47.380).action == A::PUBLISH;
    expect("jump filter: steep ramp passes", ok);
  }
  {
    JumpFilter j;
    j.feed(50.0); j.feed(50.0);
    bool ok = j.feed(50.48).action == A::HOLD;          // up
    ok &= j.feed(49.70).action == A::HOLD;              // down: contradicts
    ok &= j.feed(50.40).action == A::CLEAR;             // keeps jumping: give up
    expect("jump filter: noise gives unknown", ok);
  }
  {
    JumpFilter j; j.set_max_jump(0);
    bool ok = j.feed(50.0).action == A::PUBLISH && j.feed(51.0).action == A::PUBLISH;
    expect("jump filter: max_jump 0 turns it off", ok);
  }
  // ---- clock calibrator (calibration_ppm: auto) ----
  // Simulates a crystal that is off by err_ppm (positive = runs fast, frequency
  // reads too low) and a time sync every interval_s with network jitter.
  // ha_style: Home Assistant time, whole seconds, only set when off by > 1 s.
  struct Sim {
    ClockCalibrator cal;
    std::mt19937 rng{11};
    double real_s = 0, err_ppm = 0, jitter_ms = 5, interval_s = 900, set_sys_s = 0, set_timer_s = 0;
    bool ha_style = false, synced = false;
    double timer_s() const { return real_s * (1 + err_ppm * 1e-6); }
    void run(double hours) {
      std::normal_distribution<double> nd(0.0, jitter_ms * 1e-3);
      const double end = real_s + hours * 3600;
      while (real_s < end) {
        real_s += interval_s;
        const double t = timer_s();
        double sys;
        if (!ha_style) {
          sys = real_s + nd(rng);                  // SNTP sets the clock every time
        } else {
          const double now = set_sys_s + (t - set_timer_s);  // free-running system clock
          const double epoch = std::floor(real_s + nd(rng));
          if (!synced || std::fabs(epoch - std::floor(now)) > 1) {
            set_sys_s = epoch; set_timer_s = t; synced = true;
          }
          sys = set_sys_s + (t - set_timer_s);
        }
        cal.add_sync((int64_t) std::llround(t * 1e6), (int64_t) std::llround(1.7e15 + sys * 1e6));
      }
    }
  };
  auto cal_check = [&](const char *name, bool ok, const ClockCalibrator &c) {
    printf("%-38s ppm %+8.3f  err %6.3f  syncs %4u  valid %d  %s\n", name, c.ppm(), c.ppm_error(),
           (unsigned) c.syncs(), (int) c.valid(), ok ? "OK" : "FAIL");
    if (!ok) fails++;
  };
  {
    Sim s; s.err_ppm = 23; s.run(3);
    cal_check("clock: 3 h is not enough yet", !s.cal.valid(), s.cal);
    s.run(21);
    cal_check("clock: +23 ppm after 24 h (SNTP)", s.cal.valid() && std::fabs(s.cal.ppm() - 23) < 0.3, s.cal);
  }
  {
    Sim s; s.err_ppm = -31; s.jitter_ms = 30; s.run(24);
    cal_check("clock: -31 ppm, 30 ms jitter", s.cal.valid() && std::fabs(s.cal.ppm() + 31) < 0.5, s.cal);
  }
  {
    Sim s; s.err_ppm = 23; s.ha_style = true; s.run(72);
    cal_check("clock: HA time (whole seconds)", !s.cal.valid() || std::fabs(s.cal.ppm() - 23) < 1.0, s.cal);
  }
  {
    Sim s; s.err_ppm = 23; s.run(48); s.err_ppm = 26; s.run(96);
    cal_check("clock: follows a change 23 -> 26 ppm", s.cal.valid() && std::fabs(s.cal.ppm() - 26) < 0.5, s.cal);
  }
  {
    Sim s; s.err_ppm = 12.5; s.run(24 * 60);
    cal_check("clock: stable over 60 days", s.cal.valid() && std::fabs(s.cal.ppm() - 12.5) < 0.2, s.cal);
  }
  {
    Sim s; s.err_ppm = 23; s.run(24);
    ClockCalibrator &c = s.cal;
    s.real_s += 600;
    const int64_t t = (int64_t) std::llround(s.timer_s() * 1e6);
    bool ok = !c.add_sync(t, (int64_t) std::llround(1.7e15 + (s.real_s + 3600) * 1e6));  // clock set 1 h ahead
    ok &= c.syncs() == 1 && !c.valid() && c.resets() == 1;
    cal_check("clock: jump of 1 h starts over", ok, c);
  }

  // ---- grid time deviation and RoCoF ----
  {
    GridTime g;
    for (int k = 0; k <= 1200; k++) g.add(k * 3.0, 50.010);  // 1 h at +10 mHz
    // 3600 s * 0.01 / 50 = 0.72 s ahead
    bool ok = std::fabs(g.deviation() - 0.72) < 1e-6 && std::fabs(g.rocof()) < 1e-6;
    printf("%-38s %.4f s  %s\n", "grid time: 1 h at 50.010 Hz", g.deviation(), ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }
  {
    GridTime g;
    // 24 h with the usual swing around 50 Hz: a sine of 20 mHz cancels out
    for (int k = 0; k <= 28800; k++) g.add(k * 3.0, 50.0 + 0.02 * std::sin(2 * M_PI * k * 3.0 / 900.0));
    bool ok = std::fabs(g.deviation()) < 1e-3;
    printf("%-38s %.5f s  %s\n", "grid time: swing cancels out", g.deviation(), ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }
  {
    GridTime g;
    g.add(0, 49.98); g.add(3, 49.98);
    g.add(63, 49.98);  // 60 s without values: counted as nominal
    g.add(66, 49.98);
    // 6 s measured at -20 mHz: -0.0024 s
    bool ok = std::fabs(g.deviation() + 0.0024) < 1e-9 && g.gaps() == 1 && std::fabs(g.covered() - 6) < 1e-9;
    printf("%-38s %.5f s, %u gap  %s\n", "grid time: long gap not bridged", g.deviation(), (unsigned) g.gaps(), ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }
  {
    GridTime g;
    g.restore(-12.5);  // stored before a restart
    g.add(0, 50.01); g.add(3, 50.01);
    bool ok = std::fabs(g.deviation() - (-12.5 + 0.0006)) < 1e-9;
    g.reset_deviation();
    ok &= g.deviation() == 0.0;
    g.add(6, 50.01);
    ok &= std::fabs(g.deviation() - 0.0006) < 1e-9;
    printf("%-38s %s\n", "grid time: restore and reset", ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }
  {
    GridTime g;
    bool ok = std::isnan(g.rocof());
    g.add(0, 50.000);
    ok &= std::isnan(g.rocof());
    g.add(3, 49.940);  // -60 mHz in 3 s
    ok &= std::fabs(g.rocof() + 20.0) < 1e-6;
    g.add(9, 49.940);  // one value held back by the jump filter
    ok &= std::fabs(g.rocof()) < 1e-6;
    g.add(30, 49.950);  // too far apart for a rate
    ok &= std::isnan(g.rocof());
    printf("%-38s %s\n", "rocof: -20 mHz/s, gaps", ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }
  {
    // RoCoF from real estimator values: ramp -50 mHz/s, 3 s windows
    PhaseEstimator est; est.configure(5000, 50.0, 2048.0);
    GridTime g; double phase = 0.3, worst = 0; int n = 0;
    std::mt19937 rng(3); std::normal_distribution<double> nd(0.0, 5.0);
    for (long k = 1; k <= 5000L * 30; k++) {
      double t = k / 5000.0, f = 50.0 - 0.05 * t;
      phase += 2 * M_PI * f / 5000.0;
      est.add(1800 + 500 * std::cos(phase) + nd(rng));
      if (k % 15000 == 0) {
        EstimatorResult r = est.take_result();
        if (!r.valid || t < 6) continue;
        g.add(t, r.frequency);
        if (!std::isnan(g.rocof())) { worst = std::max(worst, std::fabs(g.rocof() + 50.0)); n++; }
      }
    }
    bool ok = n >= 5 && worst < 1.0;
    printf("%-38s max error %.3f mHz/s  %s\n", "rocof: estimator ramp -50 mHz/s", worst, ok ? "OK" : "FAIL");
    if (!ok) fails++;
  }

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
