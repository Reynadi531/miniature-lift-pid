#pragma once

#include <LiquidCrystal_I2C.h>

#include <optional>

#include "LcdFlip.h"

// 16x2 I2C LCD. Optional: the lift works without it, and it can be plugged in
// while the lift is running.
class Display {
 public:
  void begin();
  void poll(const lift::Status& status, const lift::Settings& settings);

  // 0 while no display answers.
  int address() const { return address_; }

 private:
  void connect();

  // Created once the address is known, because the library needs it up front.
  std::optional<LiquidCrystal_I2C> lcd_;
  int address_ = 0;
  uint32_t lastPoll_ = 0;
  uint32_t lastSearch_ = 0;
  bool backlight_ = false;
  lift::LcdFrame shown_ = {};
};
