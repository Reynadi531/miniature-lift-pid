#pragma once

#include "LcdText.h"

namespace lift {

constexpr int kLcdGlyphs = 8;
constexpr int kLcdGlyphRows = 8;

// What to send to the display.
struct LcdFrame {
  // Character codes in display order. Codes from kLcdGlyphCode up select a
  // custom character.
  char line[2][kLcdColumns + 1];
  // The letter each custom character draws upside down, 0 = not used yet.
  char glyph[kLcdGlyphs];
};

// The display repeats its custom characters 0-7 at 8-15, which keeps zero free
// to end the string.
constexpr char kLcdGlyphCode = 8;

// The display cannot turn its picture around. For one mounted upside down, this
// reverses the text and replaces each letter with one that reads correctly when
// turned: a built-in one where possible, otherwise a custom one. The display
// holds only 8 of those, so text that needs more is shown in capitals.
// Custom characters already in `shown` stay where they are if still needed.
LcdFrame lcdFrame(const LcdText& text, bool upsideDown, const LcdFrame& shown);

// Pixel rows, top first, of c turned upside down.
void turnedGlyph(char c, uint8_t (&rows)[kLcdGlyphRows]);

}  // namespace lift
