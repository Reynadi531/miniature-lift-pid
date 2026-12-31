#include <ctype.h>
#include <initializer_list>
#include <string.h>
#include <unity.h>

#include "LcdFlip.h"
#include "Protocol.h"

using namespace lift;

void setUp() {}
void tearDown() {}

const char* parse(const char* json, Command& c) {
  return parseCommand(json, strlen(json), c);
}

void test_valid_commands_are_understood() {
  Command c;
  TEST_ASSERT_NULL(parse(R"({"cmd":"goto","floor":3})", c));
  TEST_ASSERT_EQUAL_INT((int)Command::Type::GoToFloor, (int)c.type);
  TEST_ASSERT_EQUAL_INT(3, c.floor);

  TEST_ASSERT_NULL(parse(R"({"cmd":"gains","kp":4,"ki":1.5,"kd":0})", c));
  TEST_ASSERT_EQUAL_FLOAT(4.0f, c.gains.kp);
  TEST_ASSERT_EQUAL_FLOAT(1.5f, c.gains.ki);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, c.gains.kd);

  TEST_ASSERT_NULL(parse(
      R"({"cmd":"motion","mode":"smooth","speed":40,"accel":90,"maxDuty":80})",
      c));
  TEST_ASSERT_TRUE(c.mode == MoveMode::Smooth);

  TEST_ASSERT_NULL(parse(R"({"cmd":"motorTest","duty":40,"cabin":false})", c));
  TEST_ASSERT_EQUAL_INT((int)Command::Type::TestMotor, (int)c.type);
  TEST_ASSERT_EQUAL_FLOAT(40.0f, c.value);
  TEST_ASSERT_FALSE(c.cabinOn);
  TEST_ASSERT_NULL(parse(R"({"cmd":"deadZone","cabin":true})", c));
  TEST_ASSERT_EQUAL_INT((int)Command::Type::FindDeadZone, (int)c.type);
}

void test_bad_commands_are_refused_and_leave_the_output_alone() {
  Command c;
  c.floor = 2;
  for (const char* bad : {
           "",
           "not json",
           "{}",
           R"({"cmd":"goto","floor":4})",
           R"({"cmd":"goto"})",
           R"({"cmd":"gains","kp":1,"ki":2})",
           R"({"cmd":"gains","kp":"1","ki":2,"kd":3})",
           R"({"cmd":"gains","kp":1e60,"ki":2,"kd":3})",
           R"({"cmd":"motion","mode":"jump","speed":1,"accel":1,"maxDuty":1})",
           R"({"cmd":"travel","mm":5})",
           R"({"cmd":"wiring","invertMotor":true})",
           R"({"cmd":"display"})",
           R"({"cmd":"display","upsideDown":true})",
           R"({"cmd":"display","upsideDown":1,"backlight":true})",
           R"({"cmd":"motorTest","duty":40})",
           R"({"cmd":"motorTest","cabin":true})",
           R"({"cmd":"deadZone"})",
           R"({"cmd":"selfDestruct"})",
       }) {
    TEST_ASSERT_NOT_NULL_MESSAGE(parse(bad, c), bad);
    TEST_ASSERT_EQUAL_INT(2, c.floor);
  }
}

void test_out_of_range_gains_are_limited() {
  LiftController lift{Settings()};
  Command c;
  TEST_ASSERT_NULL(parse(R"({"cmd":"gains","kp":-5,"ki":9999,"kd":1})", c));
  apply(c, lift);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, lift.settings().gains.kp);
  TEST_ASSERT_EQUAL_FLOAT(500.0f, lift.settings().gains.ki);
}

void test_messages_fit_their_buffers() {
  LiftController lift{Settings()};
  Sample samples[8] = {};
  for (Sample& s : samples) {
    s = {4294967295u, 4294967295u, -1234.567f, -1234.567f,
         -100.0f,     -12345.6f,   -100.0f,    -12345.6f};
  }
  char buffer[1536];
  TEST_ASSERT_TRUE(
      writeLive(lift.status(), samples, 8, 39, buffer, sizeof buffer) > 0);
  TEST_ASSERT_TRUE(
      writeConfig(lift.settings(), lift.status(), buffer, sizeof buffer) > 0);
  TEST_ASSERT_TRUE(writeTune(lift.status(), buffer, sizeof buffer) > 0);
  TEST_ASSERT_EQUAL_UINT(0, writeTune(lift.status(), buffer, 10));
}

void test_lcd_lines_always_fill_the_display() {
  Settings settings;
  settings.floorsLearned = true;
  for (int state = 0; state <= (int)State::Fault; ++state) {
    for (int fault = 0; fault <= (int)Fault::Overtravel; ++fault) {
      Status s;
      s.state = (State)state;
      s.fault = (Fault)fault;
      s.position = -1234.5f;
      s.counts = -2000000000;
      const LcdText t = lcdText(s, settings, "MiniLift", "192.168.4.1");
      TEST_ASSERT_EQUAL_UINT(kLcdColumns, strlen(t.line[0]));
      TEST_ASSERT_EQUAL_UINT(kLcdColumns, strlen(t.line[1]));
    }
  }
}

void test_lcd_marks_unmeasured_heights() {
  Settings settings;
  settings.floorsLearned = true;
  Status s;
  s.homed = true;
  s.atFloor = 2;
  s.position = 149.0f;
  TEST_ASSERT_EQUAL_STRING("~149 mm         ",
                           lcdText(s, settings, "", "").line[1]);
  settings.travelMeasured = true;
  TEST_ASSERT_EQUAL_STRING("149 mm          ",
                           lcdText(s, settings, "", "").line[1]);
}

// Reads a frame the way someone looking at the turned display does.
LcdText readTurned(const LcdFrame& f) {
  const char* builtIn = "7V8ZSIELhdWM96()<>";
  const char* seenAs = "LAB251374PMW69)(><";
  LcdText t = {};
  for (int row = 0; row < 2; ++row) {
    for (int i = 0; i < kLcdColumns; ++i) {
      const char code = f.line[1 - row][kLcdColumns - 1 - i];
      const char* similar = strchr(builtIn, code);
      char seen = similar ? seenAs[similar - builtIn] : code;
      if (code >= kLcdGlyphCode && code < kLcdGlyphCode + kLcdGlyphs) {
        seen = f.glyph[code - kLcdGlyphCode];
      } else if (!similar && !strchr(" 0HINOXZ%+-/:=#*", code)) {
        seen = '?';  // a built-in letter standing on its head
      }
      t.line[row][i] = seen;
    }
  }
  return t;
}

// Letters that share a shape or only differ in case count as equal.
char shape(char c) {
  switch (c) {
    case 'B': case 'b': return '8';
    case 'Z': case 'z': return '2';
    case 'S': case 's': return '5';
    case 'I': case 'i': return '1';
    default: return toupper(c);
  }
}

void check_turned(const LcdText& text, LcdFrame& shown) {
  shown = lcdFrame(text, true, shown);
  const LcdText seen = readTurned(shown);
  for (int row = 0; row < 2; ++row) {
    TEST_ASSERT_EQUAL_UINT(kLcdColumns, strlen(shown.line[row]));
    for (int i = 0; i < kLcdColumns; ++i) {
      TEST_ASSERT_EQUAL_CHAR_MESSAGE(shape(text.line[row][i]),
                                     shape(seen.line[row][i]), text.line[row]);
    }
  }
}

void test_every_screen_is_readable_upside_down() {
  LcdFrame shown = {};  // carried over, as on the real display
  for (int state = 0; state <= (int)State::Fault; ++state) {
    for (int fault = 0; fault <= (int)Fault::Overtravel; ++fault) {
      for (int variant = 0; variant < 16; ++variant) {
        for (float height : {-3.4f, 0.0f, 123.0f, 245.0f, 267.0f, 1347.0f}) {
          Settings settings;
          settings.floorsLearned = variant & 1;
          settings.travelMeasured = variant & 2;
          Status s;
          s.state = (State)state;
          s.fault = (Fault)fault;
          s.homed = variant & 4;
          s.atFloor = variant & 8 ? 2 : 0;
          s.targetFloor = 1 + variant % 3;
          s.tuneCycle = variant % 7;
          s.position = height;
          s.moveTo = height + 1.7f;
          s.duty = 45.0f - variant * 7;
          s.counts = 1234567 - variant * 345678;
          check_turned(lcdText(s, settings, "MiniLift", "192.168.4.1"), shown);
        }
      }
    }
  }
}

void test_wifi_name_keeps_its_case_upside_down() {
  const LcdText text = lcdText(Status(), Settings(), "MiniLift", "192.168.4.1");
  const LcdFrame none = {};
  const LcdText seen = readTurned(lcdFrame(text, true, none));
  TEST_ASSERT_EQUAL_STRING("WiFi: MiniLift  ", seen.line[0]);
}

void test_upright_text_is_sent_unchanged() {
  const LcdText text = lcdText(Status(), Settings(), "MiniLift", "192.168.4.1");
  const LcdFrame none = {};
  const LcdFrame frame = lcdFrame(text, false, none);
  TEST_ASSERT_EQUAL_STRING(text.line[0], frame.line[0]);
  TEST_ASSERT_EQUAL_STRING(text.line[1], frame.line[1]);
}

void test_loaded_glyphs_stay_in_place() {
  const LcdText a = {{"Level 2         ", "149 mm          "}};
  const LcdText b = {{"Level 2         ", "150 mm          "}};
  const LcdFrame none = {};
  const LcdFrame first = lcdFrame(a, true, none);
  const LcdFrame second = lcdFrame(b, true, first);
  TEST_ASSERT_EQUAL_STRING(first.line[1], second.line[1]);
}

void test_glyphs_are_turned() {
  uint8_t rows[kLcdGlyphRows];
  turnedGlyph('L', rows);
  const uint8_t expected[kLcdGlyphRows] = {0x1F, 1, 1, 1, 1, 1, 1, 0};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, rows, kLcdGlyphRows);
}

void test_display_options_are_settings() {
  LiftController lift{Settings()};
  const uint32_t before = lift.status().settingsRev;
  Command c;
  TEST_ASSERT_TRUE(lift.settings().displayBacklight);
  TEST_ASSERT_NULL(
      parse(R"({"cmd":"display","upsideDown":true,"backlight":false})", c));
  apply(c, lift);
  TEST_ASSERT_TRUE(lift.settings().displayUpsideDown);
  TEST_ASSERT_FALSE(lift.settings().displayBacklight);
  TEST_ASSERT_TRUE(lift.status().settingsRev != before);
  char buffer[1536];
  writeConfig(lift.settings(), lift.status(), buffer, sizeof buffer);
  TEST_ASSERT_NOT_NULL(strstr(buffer, "\"displayUpsideDown\":true"));
  TEST_ASSERT_NOT_NULL(strstr(buffer, "\"displayBacklight\":false"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_valid_commands_are_understood);
  RUN_TEST(test_bad_commands_are_refused_and_leave_the_output_alone);
  RUN_TEST(test_out_of_range_gains_are_limited);
  RUN_TEST(test_messages_fit_their_buffers);
  RUN_TEST(test_lcd_lines_always_fill_the_display);
  RUN_TEST(test_lcd_marks_unmeasured_heights);
  RUN_TEST(test_every_screen_is_readable_upside_down);
  RUN_TEST(test_wifi_name_keeps_its_case_upside_down);
  RUN_TEST(test_upright_text_is_sent_unchanged);
  RUN_TEST(test_loaded_glyphs_stay_in_place);
  RUN_TEST(test_glyphs_are_turned);
  RUN_TEST(test_display_options_are_settings);
  return UNITY_END();
}
