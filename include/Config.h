#pragma once

#include <stdint.h>

// Pin map and wiring rules: docs/hardware.md

namespace pins {
constexpr uint8_t kRpwm = 18;  // up
constexpr uint8_t kLpwm = 23;  // down
constexpr uint8_t kMotorEnable = 2;
constexpr uint8_t kEncoderA = 32;
constexpr uint8_t kEncoderB = 33;
constexpr uint8_t kButtons[3] = {14, 13, 19};
constexpr uint8_t kLimits[3] = {25, 27, 26};  // bottom, middle, top
constexpr uint8_t kSda = 21;
constexpr uint8_t kScl = 22;
}  // namespace pins

namespace config {
// The lift's own Wi-Fi network. Anyone with this password can move the lift.
// WPA2 needs at least 8 characters.
constexpr char kWifiName[] = "MiniLift";
constexpr char kWifiPassword[] = "minilift";
constexpr int kWifiChannel = 6;

// Above hearing, below the 25 kHz limit of the BTS7960.
constexpr uint32_t kPwmHz = 20000;
constexpr uint8_t kPwmBits = 10;
}  // namespace config
