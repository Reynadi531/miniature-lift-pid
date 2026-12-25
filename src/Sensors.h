#pragma once

#include <ESP32Encoder.h>

#include "LiftTypes.h"

// Encoder, limit switches and buttons. read() runs once per control tick.
class Sensors {
 public:
  void begin();
  lift::Inputs read();

 private:
  // Accepts a new level only after it has been stable for some ticks.
  struct Debounced {
    uint8_t pin;
    uint8_t ticksNeeded;
    uint8_t ticks = 0;
    bool active = false;
    bool update();
  };

  ESP32Encoder encoder_;
  Debounced limits_[lift::kFloorCount];
  Debounced buttons_[lift::kFloorCount];
};
