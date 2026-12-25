#pragma once

#include "LiftTypes.h"

namespace lift {

class Pid {
 public:
  struct Terms {
    float p = 0.0f;
    float i = 0.0f;
    float d = 0.0f;
    float out = 0.0f;
  };

  void reset() { integral_ = 0.0f; }

  // errorRate is the setpoint speed minus the cabin speed. With a step target
  // the setpoint speed is zero, so the D term acts on the cabin alone and a new
  // floor call causes no derivative kick.
  Terms update(const Gains& gains, float error, float errorRate, float dt,
               Limits range);

 private:
  // Stored as ki * integral(error), so changing ki mid-move causes no jump.
  float integral_ = 0.0f;
};

}  // namespace lift
