// vitals.h - hardware-independent signal processing and alarm logic for the health monitor.
// Pure C++ so it can be unit-tested on a PC (test/test_vitals.cpp).
//
//  PpgProcessor: turns raw MAX30102 red/IR samples (100 Hz) into heart rate and SpO2.
//  VitalsClassifier: grades heart rate, SpO2 and temperature as NORMAL / WARNING / CRITICAL.
#pragma once
#include <math.h>
#include <stdint.h>

namespace vitals {

// ---------------------------------------------------------------------------------------------
// PPG (photoplethysmogram) processing
//  1. DC removal: a slow moving average tracks the baseline; AC = sample - baseline.
//  2. Smoothing: 4-sample moving average removes high-frequency noise.
//  3. Beat detection on the IR AC signal: a peak above an adaptive threshold (half of the
//     recent peak amplitude), with a refractory period of 300 ms (max 200 bpm) or 60% of the
//     current beat interval, whichever is longer.
//  4. Heart rate: average of the last 4 beat-to-beat intervals.
//  5. SpO2 by "ratio of ratios": R = (AC_red / DC_red) / (AC_ir / DC_ir) per beat,
//     SpO2 = 110 - 25 R (common empirical approximation; needs calibration for medical use).
// ---------------------------------------------------------------------------------------------
class PpgProcessor {
 public:
  static constexpr uint32_t kFingerThreshold = 50000;  // raw IR level when a finger is on the sensor
  static constexpr int kIntervals = 4;

  void reset() { *this = PpgProcessor(); }

  // Feed one sample pair. tMs = sample time in milliseconds.
  void feed(uint32_t red, uint32_t ir, uint32_t tMs) {
    if (ir < kFingerThreshold) {  // no finger: forget everything
      reset();
      return;
    }
    finger_ = true;
    if (!init_) {
      dcIr_ = ir; dcRed_ = red; init_ = true;
      for (int i = 0; i < 4; i++) { smIr_[i] = 0; smRed_[i] = 0; }
    }
    // 1. baseline (first-order low-pass, time constant ~0.8 s at 100 Hz)
    dcIr_ += 0.0125f * ((float)ir - dcIr_);
    dcRed_ += 0.0125f * ((float)red - dcRed_);
    // 2. AC + 4-tap moving average
    smIr_[k_] = (float)ir - dcIr_;
    smRed_[k_] = (float)red - dcRed_;
    k_ = (k_ + 1) & 3;
    const float acIr = (smIr_[0] + smIr_[1] + smIr_[2] + smIr_[3]) / 4.0f;
    const float acRed = (smRed_[0] + smRed_[1] + smRed_[2] + smRed_[3]) / 4.0f;

    // track per-beat extremes for SpO2
    if (acIr > maxIr_) maxIr_ = acIr;
    if (acIr < minIr_) minIr_ = acIr;
    if (acRed > maxRed_) maxRed_ = acRed;
    if (acRed < minRed_) minRed_ = acRed;

    // 3. beat detection: falling edge just after a local maximum above threshold
    samples_++;
    if (samples_ > 150) {  // let the baseline settle (~1.5 s)
      const bool falling = acIr < prevAc_ && prevAc_ >= prevPrevAc_;
      // Refractory period: 300 ms, or 60% of the current beat interval once the rhythm is known,
      // so the dicrotic notch (a second, smaller bump in each pulse) is not counted as a beat.
      uint32_t refractory = 300;
      if (nIntervals_ >= 2) {
        const uint32_t r = (uint32_t)(0.6f * 60000.0f / bpm_);
        if (r > refractory) refractory = r;
      }
      if (falling && prevAc_ > threshold_ && (tMs - lastBeat_) > refractory) {
        onBeat(tMs);
      }
    }
    // adaptive threshold decays slowly so it follows amplitude changes
    threshold_ *= 0.998f;
    prevPrevAc_ = prevAc_;
    prevAc_ = acIr;
  }

  bool fingerPresent() const { return finger_; }
  bool valid() const { return nIntervals_ >= kIntervals; }
  float heartRate() const { return valid() ? bpm_ : NAN; }
  float spo2() const { return (valid() && spo2Beats_ > 0) ? spo2_ : NAN; }
  float lastR() const { return r_; }

 private:
  void onBeat(uint32_t tMs) {
    const float ppIr = maxIr_ - minIr_, ppRed = maxRed_ - minRed_;
    if (lastBeat_ != 0) {
      const uint32_t ibi = tMs - lastBeat_;
      if (ibi >= 270 && ibi <= 2000) {  // 30-220 bpm; ignore missed or doubled beats
        ibis_[nIntervals_ % kIntervals] = ibi;
        nIntervals_++;
        uint32_t sum = 0;
        int n = nIntervals_ < kIntervals ? nIntervals_ : kIntervals;
        for (int i = 0; i < n; i++) sum += ibis_[i];
        bpm_ = 60000.0f * n / sum;
        // 5. SpO2 from this beat's red/IR pulse amplitudes
        if (ppIr > 0 && ppRed > 0 && dcIr_ > 0 && dcRed_ > 0) {
          r_ = (ppRed / dcRed_) / (ppIr / dcIr_);
          float s = 110.0f - 25.0f * r_;
          if (s > 100.0f) s = 100.0f;
          if (s < 70.0f) s = 70.0f;
          spo2_ = (spo2Beats_ == 0) ? s : 0.75f * spo2_ + 0.25f * s;  // smooth over beats
          spo2Beats_++;
        }
      }
    }
    threshold_ = 0.5f * (ppIr > 0 ? ppIr / 2.0f : threshold_ * 2.0f);  // half the peak amplitude
    lastBeat_ = tMs;
    maxIr_ = minIr_ = maxRed_ = minRed_ = 0;
  }

  bool finger_ = false, init_ = false;
  float dcIr_ = 0, dcRed_ = 0, smIr_[4] = {0}, smRed_[4] = {0};
  int k_ = 0;
  uint32_t samples_ = 0, lastBeat_ = 0, ibis_[kIntervals] = {0};
  int nIntervals_ = 0, spo2Beats_ = 0;
  float prevAc_ = 0, prevPrevAc_ = 0, threshold_ = 0;
  float maxIr_ = 0, minIr_ = 0, maxRed_ = 0, minRed_ = 0;
  float bpm_ = 0, spo2_ = 0, r_ = 0;
};

// ---------------------------------------------------------------------------------------------
// Alarm grading with persistence: a level must hold for `confirm` consecutive readings
// before it is reported, so one bad reading doesn't trigger the alarm.
// ---------------------------------------------------------------------------------------------
enum class Level : uint8_t { NORMAL = 0, WARNING = 1, CRITICAL = 2 };

struct Limits {
  float hrLowWarn = 50, hrHighWarn = 120, hrLowCrit = 40, hrHighCrit = 150;  // bpm
  float spo2Warn = 94, spo2Crit = 90;                                         // %
  float tempHighWarn = 37.5f, tempHighCrit = 39.0f, tempLowCrit = 35.0f;      // deg C
  uint8_t confirm = 3;
};

inline Level gradeHr(float hr, const Limits& L) {
  if (isnan(hr)) return Level::NORMAL;
  if (hr < L.hrLowCrit || hr > L.hrHighCrit) return Level::CRITICAL;
  if (hr < L.hrLowWarn || hr > L.hrHighWarn) return Level::WARNING;
  return Level::NORMAL;
}
inline Level gradeSpo2(float s, const Limits& L) {
  if (isnan(s)) return Level::NORMAL;
  if (s < L.spo2Crit) return Level::CRITICAL;
  if (s < L.spo2Warn) return Level::WARNING;
  return Level::NORMAL;
}
inline Level gradeTemp(float t, const Limits& L) {
  if (isnan(t)) return Level::NORMAL;
  if (t >= L.tempHighCrit || t < L.tempLowCrit) return Level::CRITICAL;
  if (t >= L.tempHighWarn) return Level::WARNING;
  return Level::NORMAL;
}

class VitalsClassifier {
 public:
  explicit VitalsClassifier(const Limits& l = Limits()) : L_(l) {}
  // Call once per display update (e.g. every second). NAN = reading not available.
  Level update(float hr, float spo2, float tempC) {
    Level now = gradeHr(hr, L_);
    Level s = gradeSpo2(spo2, L_), t = gradeTemp(tempC, L_);
    if (s > now) now = s;
    if (t > now) now = t;
    if (now == candidate_) {
      if (count_ < 255) count_++;
    } else {
      candidate_ = now;
      count_ = 1;
    }
    if (count_ >= L_.confirm) reported_ = candidate_;
    return reported_;
  }
  Level level() const { return reported_; }

 private:
  Limits L_;
  Level candidate_ = Level::NORMAL, reported_ = Level::NORMAL;
  uint8_t count_ = 0;
};

inline const char* levelName(Level l) {
  return l == Level::NORMAL ? "NORMAL" : l == Level::WARNING ? "WARNING" : "CRITICAL";
}

}  // namespace vitals
