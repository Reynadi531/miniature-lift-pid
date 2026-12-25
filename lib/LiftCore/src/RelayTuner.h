#pragma once

#include "LiftTypes.h"

namespace lift {

enum class TuneRule : uint8_t {
  TyreusLuyben,        // PID, suited to position loops like this one
  ZieglerNicholsPid,
  ZieglerNicholsPi,
  ZieglerNicholsP,
};
constexpr int kTuneRuleCount = 4;

Gains gainsFor(TuneRule rule, float ku, float tu);

struct TuneResult {
  bool valid = false;
  float ku = 0.0f;         // ultimate gain, % per mm
  float tu = 0.0f;         // ultimate period, s
  float amplitude = 0.0f;  // mm, centre to peak
  float bias = 0.0f;       // % needed to balance gravity
};

// Relay feedback test (Astrom and Hagglund). The motor is switched between a
// fixed push up and a fixed push down around a centre height. The size and
// period of the resulting oscillation give Ku and Tu.
class RelayTuner {
 public:
  enum class Status : uint8_t { Running, Done, NoOscillation, Drifted };

  static constexpr int kCyclesNeeded = 6;

  void begin(float centreMm, float relayDuty, float maxDeviationMm);
  float update(float positionMm, float dt);

  Status status() const { return status_; }
  int cyclesDone() const { return cycles_; }
  float centre() const { return centre_; }
  const TuneResult& result() const { return result_; }

 private:
  static constexpr int kAveraged = 3;
  static constexpr int kMaxCycles = 20;
  static constexpr float kHysteresisMm = 0.4f;
  static constexpr float kTimeoutS = 40.0f;

  void finishCycle();

  float centre_ = 0.0f;
  float relay_ = 0.0f;
  float maxDeviation_ = 0.0f;
  float bias_ = 0.0f;
  bool up_ = true;
  bool counting_ = false;
  float elapsed_ = 0.0f;
  float upTime_ = 0.0f;
  float downTime_ = 0.0f;
  float high_ = 0.0f;
  float low_ = 0.0f;
  float periods_[kAveraged] = {};
  float amplitudes_[kAveraged] = {};
  int cycles_ = 0;
  Status status_ = Status::Running;
  TuneResult result_;
};

}  // namespace lift
