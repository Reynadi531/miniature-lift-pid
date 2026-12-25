#pragma once

#include <math.h>

#include "LiftController.h"

// A geared DC motor winding a cabin up and down, with friction, gravity and
// three limit switches. Heights are true millimetres above the point where the
// level 1 switch closes.
struct SimulatedLift {
  float topSpeed = 95.0f;     // mm/s at 100% duty, no load
  float timeConstant = 0.08f;  // s
  float friction = 9.0f;      // % duty needed to keep moving
  float stiction = 14.0f;     // % duty needed to start moving
  float gravity = 6.0f;       // % duty needed to carry the cabin
  float countsPerMm = 46.7f;
  float middleFrom = 143.0f;
  float middleTo = 151.0f;
  float top = 296.0f;
  float frame = 14.0f;  // free travel past the end switches

  bool encoderReversed = false;
  bool motorReversed = false;
  bool encoderDead = false;
  bool powerOff = false;
  bool switchBroken[3] = {};
  bool button[3] = {};

  float y = 80.0f;
  float v = 0.0f;
  float cableSlip = 0.0f;  // cabin movement the encoder did not see

  void advance(const lift::Drive& drive, float dt) {
    constexpr int kSubsteps = 20;
    const float h = dt / kSubsteps;
    const float gain = topSpeed / 100.0f;
    const bool driven = drive.enabled && !powerOff;
    float u = driven ? drive.duty : 0.0f;
    if (motorReversed) u = -u;
    for (int i = 0; i < kSubsteps; ++i) {
      const float load = u - gravity;
      if (fabsf(v) < 0.05f && fabsf(load) < stiction) {
        v = 0.0f;
        continue;
      }
      const float direction = fabsf(v) >= 0.05f ? v : load;
      const float drag = direction > 0.0f ? friction : -friction;
      // Without the driver enabled the winding is open and does not brake.
      const float backEmf = driven ? v : 0.0f;
      const float before = v;
      v += h * (gain * (load - drag) - backEmf) / timeConstant;
      if (before * v < 0.0f) v = 0.0f;
      y += v * h;
      if (y < -frame) { y = -frame; v = 0.0f; }
      if (y > top + frame) { y = top + frame; v = 0.0f; }
    }
  }

  lift::Inputs inputs() const {
    lift::Inputs in;
    const float seen = encoderDead ? 0.0f : y + cableSlip;
    in.counts = static_cast<int32_t>(lroundf(seen * countsPerMm));
    if (encoderReversed) in.counts = -in.counts;
    in.limit[0] = y <= 0.0f && !switchBroken[0];
    in.limit[1] = y >= middleFrom && y <= middleTo && !switchBroken[1];
    in.limit[2] = y >= top && !switchBroken[2];
    for (int i = 0; i < 3; ++i) in.button[i] = button[i];
    return in;
  }
};
