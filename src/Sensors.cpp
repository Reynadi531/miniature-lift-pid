#include "Sensors.h"

#include <Arduino.h>

#include "Config.h"

namespace {
// In 10 ms ticks. The limit switches stop the cabin, so they react sooner.
constexpr uint8_t kLimitTicks = 2;
constexpr uint8_t kButtonTicks = 3;
}  // namespace

void Sensors::begin() {
  for (int i = 0; i < lift::kFloorCount; ++i) {
    limits_[i].pin = pins::kLimits[i];
    limits_[i].ticksNeeded = kLimitTicks;
    buttons_[i].pin = pins::kButtons[i];
    buttons_[i].ticksNeeded = kButtonTicks;
    pinMode(limits_[i].pin, INPUT_PULLUP);
    pinMode(buttons_[i].pin, INPUT_PULLUP);
  }
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder_.attachFullQuad(pins::kEncoderA, pins::kEncoderB);
  encoder_.clearCount();
}

lift::Inputs Sensors::read() {
  lift::Inputs in;
  in.counts = static_cast<int32_t>(encoder_.getCount());
  for (int i = 0; i < lift::kFloorCount; ++i) {
    in.limit[i] = limits_[i].update();
    in.button[i] = buttons_[i].update();
  }
  return in;
}

bool Sensors::Debounced::update() {
  const bool now = digitalRead(pin) == LOW;
  if (now == active) {
    ticks = 0;
  } else if (++ticks >= ticksNeeded) {
    active = now;
    ticks = 0;
  }
  return active;
}
