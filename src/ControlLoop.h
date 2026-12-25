#pragma once

#include <Arduino.h>

#include "LiftController.h"
#include "MotorDriver.h"
#include "Protocol.h"
#include "Sensors.h"

// Owns the lift. Runs the controller at 100 Hz in its own high-priority task;
// everything else talks to it through the thread-safe methods below.
class ControlLoop {
 public:
  explicit ControlLoop(MotorDriver& motor) : motor_(motor) {}

  void begin(const lift::Settings& settings);

  bool send(const lift::Command& command);

  struct Snapshot {
    lift::Status status;
    lift::Settings settings;
  };
  Snapshot snapshot();

  // Moves up to max recorded samples into out, oldest first.
  size_t takeSamples(lift::Sample* out, size_t max);

 private:
  static void taskEntry(void* self);
  void run();

  MotorDriver& motor_;
  Sensors sensors_;
  lift::LiftController* lift_ = nullptr;

  QueueHandle_t commands_ = nullptr;
  QueueHandle_t samples_ = nullptr;
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot shared_;
};
