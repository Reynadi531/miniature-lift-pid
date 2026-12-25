#pragma once

#include "LiftController.h"

// Keeps the settings in flash across restarts.
class SettingsStore {
 public:
  lift::Settings load();

  // Writes changed settings once the motor is at rest: writing flash pauses
  // both cores for a moment, which would disturb the control loop.
  void poll(const lift::Settings& settings, const lift::Status& status);

 private:
  uint32_t savedRev_ = 0;
};
