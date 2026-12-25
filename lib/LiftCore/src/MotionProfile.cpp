#include "MotionProfile.h"

#include <math.h>

namespace lift {

void MotionProfile::step(float target, float maxSpeed, float accel, float dt) {
  const float remaining = target - position_;
  const float dv = accel * dt;

  // Fastest speed from which the ramp can still stop on the target. The dv/2
  // terms account for braking in whole time steps.
  float allowed = sqrtf(2.0f * accel * fabsf(remaining) + 0.25f * dv * dv) -
                  0.5f * dv;
  if (allowed > maxSpeed) allowed = maxSpeed;
  const float wanted = remaining >= 0.0f ? allowed : -allowed;

  if (wanted > velocity_ + dv) {
    velocity_ += dv;
  } else if (wanted < velocity_ - dv) {
    velocity_ -= dv;
  } else {
    velocity_ = wanted;
  }

  const float next = position_ + velocity_ * dt;
  const bool crossed = (target - position_) * (target - next) <= 0.0f;
  if (crossed && fabsf(velocity_) <= 2.0f * dv) {
    position_ = target;
    velocity_ = 0.0f;
  } else {
    position_ = next;
  }
}

}  // namespace lift
