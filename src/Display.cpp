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
  lcd_.emplace(found, lift::kLcdColumns, 2);
  // Takes over a second. Web page readouts pause meanwhile, the motor does not.
  lcd_->init();
  // The library does not report errors, so check that it is still there.
  if (!answers(found)) return;
  address_ = found;
  backlight_ = false;  // init() leaves it off, poll() applies the setting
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

  if (settings.displayBacklight != backlight_) {
    backlight_ = settings.displayBacklight;
    lcd_->setBacklight(backlight_);
  }

  const lift::LcdText text =
      lift::lcdText(status, settings, config::kWifiName, "192.168.4.1");
  const lift::LcdFrame frame =
      lift::lcdFrame(text, settings.displayUpsideDown, shown_);
  for (int i = 0; i < lift::kLcdGlyphs; ++i) {
    if (frame.glyph[i] == shown_.glyph[i]) continue;
    uint8_t rows[lift::kLcdGlyphRows];
    lift::turnedGlyph(frame.glyph[i], rows);
    lcd_->createChar(i, rows);
  }
  for (int row = 0; row < 2; ++row) {
    if (strcmp(frame.line[row], shown_.line[row]) == 0) continue;
    lcd_->setCursor(0, row);
    lcd_->print(frame.line[row]);
  }
  shown_ = frame;
}
