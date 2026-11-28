// Host unit tests for vitals.h, using synthetic PPG signals with known heart rate and SpO2.
//   g++ -std=c++17 -Wall -Wextra -I../firmware/health_monitor_esp32 test_vitals.cpp -o t && ./t
#include <cmath>
#include <cstdio>
#include <random>
#include "vitals.h"

using namespace vitals;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL: "); fails++; } else std::printf("ok   "); \
                           std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

// Synthetic PPG: a pulse with a systolic peak and a dicrotic notch (2 harmonics) on a large DC
// level, plus slow baseline wander (breathing) and white noise. The red AC amplitude is set so
// the true ratio of ratios is R, hence true SpO2 = 110 - 25 R.
struct Synth {
  double bpm, R, noise;
  double dcIr = 120000, dcRed = 90000, acIr = 1200;
  std::mt19937 rng{42};
  void sample(double t, uint32_t& red, uint32_t& ir) {
    std::normal_distribution<double> n(0.0, noise);
    double ph = 2 * M_PI * bpm / 60.0 * t;
    double pulse = std::sin(ph) + 0.35 * std::sin(2 * ph + 0.8);  // normalised pulse shape
    double wander = std::sin(2 * M_PI * 0.25 * t);                 // 15 breaths/min
    double acRed = R * acIr * dcRed / dcIr;                        // gives the chosen R
    ir = (uint32_t)(dcIr + acIr * pulse + 300 * wander + n(rng));
    red = (uint32_t)(dcRed + acRed * pulse + 225 * wander + n(rng));
  }
};

static void run(PpgProcessor& p, Synth& s, double seconds) {
  for (int i = 0; i < (int)(seconds * 100); i++) {
    uint32_t red, ir;
    s.sample(i / 100.0, red, ir);
    p.feed(red, ir, (uint32_t)(i * 10) + 10);
  }
}

int main() {
  // heart rate accuracy over a range, clean and noisy
  for (double bpm : {40.0, 45.0, 60.0, 75.0, 100.0, 140.0, 180.0}) {
    for (double noise : {0.0, 60.0}) {
      PpgProcessor p; Synth s{bpm, 0.5, noise};
      run(p, s, 15);
      double hr = p.heartRate();
      CHECK(p.valid() && std::fabs(hr - bpm) <= 3.0, "HR %5.1f bpm, noise %2.0f -> %.1f", bpm, noise, hr);
    }
  }
  // SpO2 accuracy across the clinical range
  for (double R : {0.40, 0.55, 0.70, 0.85, 1.00}) {
    PpgProcessor p; Synth s{72, R, 30};
    run(p, s, 15);
    double truth = 110 - 25 * R;
    CHECK(std::fabs(p.spo2() - truth) <= 2.0, "SpO2 true %.1f%% -> %.1f%%", truth, p.spo2());
  }
  {  // no finger: nothing reported
    PpgProcessor p;
    for (int i = 0; i < 1500; i++) p.feed(800, 1200, i * 10 + 10);
    CHECK(!p.fingerPresent() && std::isnan(p.heartRate()), "no finger -> no reading");
  }
  {  // finger removed mid-measurement -> resets, then re-acquires
    PpgProcessor p; Synth s{80, 0.5, 30};
    run(p, s, 10);
    bool before = p.valid();
    p.feed(500, 900, 200000);
    bool after = p.valid();
    CHECK(before && !after, "finger removed -> reading cleared");
  }
  {  // needs a few beats before reporting (no instant garbage)
    PpgProcessor p; Synth s{70, 0.5, 30};
    run(p, s, 2.0);
    CHECK(!p.valid(), "no reading in the first 2 s (settling)");
  }

  // classifier
  {
    VitalsClassifier c; Level l = Level::NORMAL;
    for (int i = 0; i < 5; i++) l = c.update(72, 98, 36.8f);
    CHECK(l == Level::NORMAL, "72 bpm, 98%%, 36.8 C -> NORMAL");
    l = c.update(72, 85, 36.8f);
    CHECK(l == Level::NORMAL, "one low SpO2 reading -> still NORMAL (persistence)");
    for (int i = 0; i < 3; i++) l = c.update(72, 85, 36.8f);
    CHECK(l == Level::CRITICAL, "SpO2 85%% for 3 readings -> CRITICAL");
    for (int i = 0; i < 3; i++) l = c.update(130, 97, 36.9f);
    CHECK(l == Level::WARNING, "130 bpm -> WARNING");
    for (int i = 0; i < 3; i++) l = c.update(75, 97, 39.4f);
    CHECK(l == Level::CRITICAL, "39.4 C -> CRITICAL (high fever)");
    for (int i = 0; i < 3; i++) l = c.update(NAN, NAN, 36.6f);
    CHECK(l == Level::NORMAL, "finger off (no HR/SpO2), normal temp -> NORMAL");
  }
  std::printf("\n%s (%d failure%s)\n", fails ? "TESTS FAILED" : "ALL TESTS PASSED", fails, fails == 1 ? "" : "s");
  return fails ? 1 : 0;
}
