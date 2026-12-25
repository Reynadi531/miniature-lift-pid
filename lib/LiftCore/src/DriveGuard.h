#pragma once

#include <math.h>

namespace lift {

// Makes the motor stop before it is driven the other way, as the BTS7960
// driving rules in docs/hardware.md require. While it waits, duty is zero with
// the driver enabled, which brakes the motor.
class DriveGuard {
 public:
  void reset() {
    direction_ = 0;
    braked_ = 0.0f;
  }

  float apply(float duty, float speedMmS, float dt) {
    const int wanted = duty > 0.0f ? 1 : (duty < 0.0f ? -1 : 0);
    if (wanted == 0) return 0.0f;
    if (direction_ != 0 && wanted != direction_) {
      braked_ += dt;
      // At least one whole tick at zero, so both PWM inputs are never high.
      const bool stopped = fabsf(speedMmS) < kStoppedMmS && braked_ > 1.5f * dt;
      if (!stopped && braked_ < kMaxBrakeS) return 0.0f;
    }
    direction_ = wanted;
    braked_ = 0.0f;
    return duty;
  }

 private:
  static constexpr float kStoppedMmS = 6.0f;
  static constexpr float kMaxBrakeS = 0.15f;

  int direction_ = 0;
  float braked_ = 0.0f;
};

}  // namespace lift
