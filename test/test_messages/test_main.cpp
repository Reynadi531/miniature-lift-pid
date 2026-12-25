#include <initializer_list>
#include <string.h>
#include <unity.h>

#include "LcdText.h"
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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_valid_commands_are_understood);
  RUN_TEST(test_bad_commands_are_refused_and_leave_the_output_alone);
  RUN_TEST(test_out_of_range_gains_are_limited);
  RUN_TEST(test_messages_fit_their_buffers);
  RUN_TEST(test_lcd_lines_always_fill_the_display);
  RUN_TEST(test_lcd_marks_unmeasured_heights);
  return UNITY_END();
}
