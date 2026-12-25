#pragma once

#include "LiftTypes.h"

// BTS7960 (IBT-2) half-bridge pair.
class MotorDriver {
 public:
  // Call first in setup(): no pull-downs hold these pins LOW during start-up.
  void begin();
  void apply(const lift::Drive& drive);
};
