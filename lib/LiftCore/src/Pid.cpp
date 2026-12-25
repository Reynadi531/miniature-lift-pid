#include "Pid.h"

namespace lift {

Pid::Terms Pid::update(const Gains& gains, float error, float errorRate,
                       float dt, Limits range) {
  Terms t;
  t.p = gains.kp * error;
  t.d = gains.kd * errorRate;

  // Anti-windup: while the output is saturated, only accept integration that
  // pulls it back out of saturation.
  const float step = gains.ki * error * dt;
  const float wanted = t.p + t.d + integral_ + step;
  const bool pushesFurther =
      (wanted > range.max && step > 0.0f) || (wanted < range.min && step < 0.0f);
  if (!pushesFurther) integral_ = range.clamp(integral_ + step);
  if (gains.ki == 0.0f) integral_ = 0.0f;

  t.i = integral_;
  t.out = range.clamp(t.p + t.i + t.d);
  return t;
}

}  // namespace lift
