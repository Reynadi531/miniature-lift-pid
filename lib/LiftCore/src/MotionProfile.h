#pragma once

namespace lift {

// Trapezoidal setpoint generator. Follows the target live, so a new floor call
// halfway through a move bends the ramp instead of restarting it.
class MotionProfile {
 public:
  void reset(float position) {
    position_ = position;
    velocity_ = 0.0f;
  }

  void step(float target, float maxSpeed, float accel, float dt);

  float position() const { return position_; }
  float velocity() const { return velocity_; }

 private:
  float position_ = 0.0f;
  float velocity_ = 0.0f;
};

}  // namespace lift
