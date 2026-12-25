#pragma once

#include "LiftController.h"

namespace lift {

constexpr int kLcdColumns = 16;

struct LcdText {
  // Always padded with spaces to the full width.
  char line[2][kLcdColumns + 1];
};

LcdText lcdText(const Status& status, const Settings& settings,
                const char* ssid, const char* address);

}  // namespace lift
