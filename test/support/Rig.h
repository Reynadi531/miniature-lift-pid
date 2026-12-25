#pragma once

#include "LiftController.h"
#include "SimulatedLift.h"

// Runs the controller against the simulated lift.
struct Rig {
  SimulatedLift sim;
  lift::LiftController control;
  lift::Drive drive;
  float seconds = 0.0f;
  float highest = -1000.0f;
  float lowest = 1000.0f;

  explicit Rig(const SimulatedLift& s = SimulatedLift(),
               const lift::Settings& settings = lift::Settings())
      : sim(s), control(settings) {
    run(0.05f);
  }

  void tick() {
    drive = control.tick(sim.inputs());
    sim.advance(drive, lift::kControlDt);
    seconds += lift::kControlDt;
    highest = fmaxf(highest, sim.y);
    lowest = fminf(lowest, sim.y);
  }

  void run(float duration) {
    for (float t = 0.0f; t < duration; t += lift::kControlDt) tick();
  }

  // Runs until the state is reached. False on timeout or an unexpected fault.
  bool runUntil(lift::State state, float limit) {
    for (float t = 0.0f; t < limit; t += lift::kControlDt) {
      tick();
      if (control.status().state == state) return true;
      if (control.status().state == lift::State::Fault) return false;
    }
    return false;
  }

  bool learn() {
    control.learnFloors();
    return runUntil(lift::State::Idle, 150.0f) &&
           control.settings().floorsLearned;
  }

  bool call(int floor) {
    control.goToFloor(floor);
    return runUntil(lift::State::Holding, 25.0f);
  }

  void press(int button) {
    sim.button[button - 1] = true;
    run(0.05f);
    sim.button[button - 1] = false;
    run(0.05f);
  }

  lift::State state() const { return control.status().state; }
  lift::Fault fault() const { return control.status().fault; }
  lift::Notice notice() const { return control.status().notice; }
};
