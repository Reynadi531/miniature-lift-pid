#pragma once

#include <Wire.h>  // hd44780 expects it first
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>

#include "LcdText.h"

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

  hd44780_I2Cexp lcd_;
  int address_ = 0;
  uint32_t lastPoll_ = 0;
  uint32_t lastSearch_ = 0;
  lift::LcdText shown_ = {};
};
