#include "Display.h"

#include <Arduino.h>
#include <Wire.h>
#include <string.h>

#include "Config.h"

namespace {
constexpr uint32_t kRefreshMs = 200;
constexpr uint32_t kSearchMs = 3000;

bool answers(int address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// Address ranges of the PCF8574 and PCF8574A used on LCD backpacks.
int findBackpack() {
  for (int a = 0x20; a <= 0x27; ++a) {
    if (answers(a)) return a;
  }
  for (int a = 0x38; a <= 0x3F; ++a) {
    if (answers(a)) return a;
  }
  return 0;
}
}  // namespace

void Display::begin() {
  Wire.begin(pins::kSda, pins::kScl);
  connect();
}

void Display::connect() {
  lastSearch_ = millis();
  address_ = 0;
  const int found = findBackpack();
  if (found == 0) return;
  if (lcd_.begin(lift::kLcdColumns, 2) != 0) return;
  address_ = found;
  shown_ = {};
}

void Display::poll(const lift::Status& status, const lift::Settings& settings) {
  const uint32_t now = millis();
  if (now - lastPoll_ < kRefreshMs) return;
  lastPoll_ = now;

  if (address_ != 0 && !answers(address_)) address_ = 0;
  if (address_ == 0) {
    if (now - lastSearch_ >= kSearchMs) connect();
    return;
  }

  const lift::LcdText text =
      lift::lcdText(status, settings, config::kWifiName, "192.168.4.1");
  for (int row = 0; row < 2; ++row) {
    if (strcmp(text.line[row], shown_.line[row]) == 0) continue;
    lcd_.setCursor(0, row);
    lcd_.print(text.line[row]);
  }
  shown_ = text;
}
