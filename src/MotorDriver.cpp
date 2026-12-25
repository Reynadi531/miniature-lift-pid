#include "MotorDriver.h"

#include <Arduino.h>

#include "Config.h"

namespace {
constexpr uint8_t kUpChannel = 0;
constexpr uint8_t kDownChannel = 1;
constexpr float kFullScale = (1 << config::kPwmBits) - 1;
}  // namespace

void MotorDriver::begin() {
  for (uint8_t pin : {pins::kMotorEnable, pins::kRpwm, pins::kLpwm}) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  ledcSetup(kUpChannel, config::kPwmHz, config::kPwmBits);
  ledcSetup(kDownChannel, config::kPwmHz, config::kPwmBits);
  ledcAttachPin(pins::kRpwm, kUpChannel);
  ledcAttachPin(pins::kLpwm, kDownChannel);
  ledcWrite(kUpChannel, 0);
  ledcWrite(kDownChannel, 0);
}

void MotorDriver::apply(const lift::Drive& drive) {
  const float size = constrain(fabsf(drive.duty), 0.0f, 100.0f) / 100.0f;
  const uint32_t ticks = drive.enabled ? lroundf(size * kFullScale) : 0;

  // The idle side goes to zero first, so the inputs are never both high.
  const bool up = drive.duty > 0.0f;
  ledcWrite(up ? kDownChannel : kUpChannel, 0);
  ledcWrite(up ? kUpChannel : kDownChannel, ticks);
  digitalWrite(pins::kMotorEnable, drive.enabled ? HIGH : LOW);
}
