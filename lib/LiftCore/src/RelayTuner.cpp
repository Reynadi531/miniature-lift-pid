#include "RelayTuner.h"

#include <math.h>

namespace lift {

namespace {

// Kp as a fraction of Ku, Ti and Td as fractions of Tu. Ti = 0 means no I term.
struct RuleFactors {
  float kp;
  float ti;
  float td;
};

constexpr RuleFactors kRules[kTuneRuleCount] = {
    {1.0f / 2.2f, 2.2f, 1.0f / 6.3f},  // Tyreus-Luyben
    {0.60f, 0.5f, 0.125f},             // Ziegler-Nichols PID
    {0.45f, 1.0f / 1.2f, 0.0f},        // Ziegler-Nichols PI
    {0.50f, 0.0f, 0.0f},               // Ziegler-Nichols P
};

float spread(const float* values, int n) {
  float lo = values[0];
  float hi = values[0];
  for (int i = 1; i < n; ++i) {
    lo = fminf(lo, values[i]);
    hi = fmaxf(hi, values[i]);
  }
  return hi > 0.0f ? (hi - lo) / hi : 1.0f;
}

float mean(const float* values, int n) {
  float sum = 0.0f;
  for (int i = 0; i < n; ++i) sum += values[i];
  return sum / n;
}

}  // namespace

Gains gainsFor(TuneRule rule, float ku, float tu) {
  const RuleFactors& f = kRules[static_cast<int>(rule)];
  const float kp = f.kp * ku;
  const float ki = f.ti > 0.0f ? kp / (f.ti * tu) : 0.0f;
  return Gains{kKpLimits.clamp(kp), kKiLimits.clamp(ki),
               kKdLimits.clamp(kp * f.td * tu)};
}

void RelayTuner::begin(float centreMm, float relayDuty, float maxDeviationMm) {
  *this = RelayTuner();
  centre_ = centreMm;
  relay_ = relayDuty;
  maxDeviation_ = maxDeviationMm;
  high_ = low_ = centreMm;
}

float RelayTuner::update(float positionMm, float dt) {
  if (status_ != Status::Running) return 0.0f;

  elapsed_ += dt;
  if (elapsed_ > kTimeoutS || cycles_ >= kMaxCycles) {
    status_ = Status::NoOscillation;
    return 0.0f;
  }
  if (fabsf(positionMm - centre_) > maxDeviation_) {
    status_ = Status::Drifted;
    return 0.0f;
  }

  (up_ ? upTime_ : downTime_) += dt;
  high_ = fmaxf(high_, positionMm);
  low_ = fminf(low_, positionMm);

  if (up_ && positionMm > centre_ + kHysteresisMm) {
    up_ = false;
  } else if (!up_ && positionMm < centre_ - kHysteresisMm) {
    up_ = true;
    // The first upward stroke starts from rest, so it is not a full cycle.
    if (counting_) finishCycle();
    counting_ = true;
    upTime_ = downTime_ = 0.0f;
    high_ = low_ = positionMm;
  }
  if (status_ != Status::Running) return 0.0f;

  return Limits{-100.0f, 100.0f}.clamp(bias_ + (up_ ? relay_ : -relay_));
}

void RelayTuner::finishCycle() {
  const float period = upTime_ + downTime_;
  const int slot = cycles_ % kAveraged;
  periods_[slot] = period;
  amplitudes_[slot] = 0.5f * (high_ - low_);
  ++cycles_;

  // Gravity makes the upward stroke slower. Shift the relay until both strokes
  // take equally long, otherwise Ku comes out wrong.
  const float headroom = 100.0f - relay_;
  const float imbalance = (upTime_ - downTime_) / period;
  bias_ = Limits{-headroom, headroom}.clamp(bias_ + 0.5f * relay_ * imbalance);

  if (cycles_ < kCyclesNeeded) return;
  if (spread(periods_, kAveraged) > 0.12f) return;
  if (spread(amplitudes_, kAveraged) > 0.20f) return;

  const float a = mean(amplitudes_, kAveraged);
  if (a <= kHysteresisMm * 1.05f) return;
  result_.valid = true;
  result_.tu = mean(periods_, kAveraged);
  result_.amplitude = a;
  result_.bias = bias_;
  result_.ku = 4.0f * relay_ /
               (static_cast<float>(M_PI) *
                sqrtf(a * a - kHysteresisMm * kHysteresisMm));
  status_ = Status::Done;
}

}  // namespace lift
