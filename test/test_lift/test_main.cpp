#include <unity.h>

#include <initializer_list>

#include "LiftController.h"
#include "Rig.h"

using namespace lift;

void setUp() {}
void tearDown() {}

#define ASSERT_STATE(expected, rig) \
  TEST_ASSERT_EQUAL_INT((int)State::expected, (int)(rig).state())
#define ASSERT_FAULT(expected, rig) \
  TEST_ASSERT_EQUAL_INT((int)Fault::expected, (int)(rig).fault())
#define ASSERT_NOTICE(expected, rig) \
  TEST_ASSERT_EQUAL_INT((int)Notice::expected, (int)(rig).notice())

// ------------------------------------------------------------ before set-up

void test_driver_stays_off_after_power_on() {
  Rig rig;
  for (int i = 0; i < 300; ++i) {
    rig.tick();
    TEST_ASSERT_FALSE(rig.drive.enabled);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
  }
}

void test_buttons_do_nothing_before_levels_are_learned() {
  Rig rig;
  rig.press(3);
  ASSERT_STATE(Idle, rig);
  ASSERT_NOTICE(LearnFirst, rig);
  TEST_ASSERT_FALSE(rig.drive.enabled);
}

void test_jog_stops_when_the_page_goes_quiet() {
  Rig rig;
  rig.control.jog(30.0f);
  rig.run(0.2f);
  TEST_ASSERT_EQUAL_FLOAT(30.0f, rig.drive.duty);
  rig.run(0.5f);
  ASSERT_STATE(Idle, rig);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
}

void test_jog_power_is_capped() {
  Rig rig;
  rig.control.jog(-100.0f);
  rig.tick();
  TEST_ASSERT_EQUAL_FLOAT(-60.0f, rig.drive.duty);
}

void test_jog_stops_at_end_switch() {
  SimulatedLift s;
  s.y = 5.0f;
  Rig rig(s);
  for (int i = 0; i < 300; ++i) {
    if (i % 10 == 0) rig.control.jog(-40.0f);
    rig.tick();
  }
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
  TEST_ASSERT_TRUE(rig.sim.y > -8.0f);
}

// ------------------------------------------------------ learning and homing

void test_learning_measures_every_level() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  const Status& s = rig.control.status();
  TEST_ASSERT_TRUE(s.homed);
  TEST_ASSERT_EQUAL_INT(3, s.atFloor);
  // Switches 296 mm apart and 2 mm of press depth at each end make 300 mm.
  TEST_ASSERT_FLOAT_WITHIN(0.5f, rig.sim.countsPerMm, s.countsPerMm);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 149.0f, s.floorMm[1]);
  TEST_ASSERT_EQUAL_FLOAT(300.0f, s.floorMm[2]);
}

void test_learning_works_from_any_starting_height() {
  for (float start : {-4.0f, 0.0f, 147.0f, 200.0f, 298.0f}) {
    SimulatedLift s;
    s.y = start;
    Rig rig(s);
    TEST_ASSERT_TRUE(rig.learn());
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 149.0f, rig.control.status().floorMm[1]);
  }
}

void test_call_after_restart_homes_first_then_goes_there() {
  Rig first;
  TEST_ASSERT_TRUE(first.learn());
  SimulatedLift s;
  s.y = 190.0f;
  Rig rig(s, first.control.settings());
  rig.control.goToFloor(3);
  ASSERT_STATE(Homing, rig);
  TEST_ASSERT_TRUE(rig.runUntil(State::Holding, 40.0f));
  TEST_ASSERT_TRUE(rig.lowest < 0.5f);
  TEST_ASSERT_EQUAL_INT(3, rig.control.status().atFloor);
}

void test_any_button_stops_learning() {
  Rig rig;
  rig.control.learnFloors();
  rig.run(1.0f);
  rig.press(2);
  ASSERT_STATE(Idle, rig);
  TEST_ASSERT_FALSE(rig.control.settings().floorsLearned);
}

void test_true_travel_rescales_heights() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setTravel(330.0f);
  const Status& s = rig.control.status();
  TEST_ASSERT_TRUE(rig.control.settings().travelMeasured);
  TEST_ASSERT_EQUAL_FLOAT(330.0f, s.floorMm[2]);
  TEST_ASSERT_TRUE(rig.call(2));
  TEST_ASSERT_EQUAL_INT(2, s.atFloor);
}

// ------------------------------------------------------------------- moving

void test_every_call_parks_on_the_switch() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  for (MoveMode mode : {MoveMode::Step, MoveMode::Smooth}) {
    rig.control.setMotion(mode, 50.0f, 150.0f, 100.0f);
    for (int floor : {1, 2, 3, 2, 1, 3, 1}) {
      TEST_ASSERT_TRUE(rig.call(floor));
      const Status& s = rig.control.status();
      TEST_ASSERT_EQUAL_INT(floor, s.atFloor);
      TEST_ASSERT_FLOAT_WITHIN(LiftController::kArriveToleranceMm + 0.2f,
                               s.floorMm[floor - 1], s.position);
      rig.run(1.0f);
      ASSERT_STATE(Holding, rig);
    }
  }
}

void test_new_call_midway_changes_destination() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.goToFloor(1);
  rig.run(1.0f);
  TEST_ASSERT_TRUE(rig.call(3));
  TEST_ASSERT_EQUAL_INT(3, rig.control.status().atFloor);
}

void test_move_right_after_learning_starts_at_the_real_height() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.goToFloor(1);  // before another tick has run
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 298.0f, rig.control.status().moveFrom);
}

void test_smooth_mode_stays_near_its_speed_limit() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setMotion(MoveMode::Smooth, 30.0f, 100.0f, 100.0f);
  rig.control.goToFloor(1);
  float fastest = 0.0f;
  while (rig.state() == State::Moving || rig.seconds < 1.0f) {
    rig.tick();
    fastest = fmaxf(fastest, fabsf(rig.sim.v));
  }
  TEST_ASSERT_TRUE(fastest < 45.0f);
  ASSERT_STATE(Holding, rig);
}

void test_pushing_the_cabin_brings_the_pid_back() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  TEST_ASSERT_TRUE(rig.call(2));
  rig.sim.y -= 6.0f;
  rig.tick();
  ASSERT_STATE(Moving, rig);
  TEST_ASSERT_TRUE(rig.runUntil(State::Holding, 20.0f));
  TEST_ASSERT_EQUAL_INT(2, rig.control.status().atFloor);
}

void test_too_little_gain_times_out_instead_of_waiting_forever() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setGains({0.5f, 0.0f, 0.0f});
  rig.control.goToFloor(2);
  rig.run(21.0f);
  ASSERT_STATE(Idle, rig);
  ASSERT_NOTICE(MoveTimedOut, rig);
}

void test_stop_brakes_then_releases() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.goToFloor(1);
  rig.run(1.0f);
  rig.control.stop();
  rig.tick();
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
  TEST_ASSERT_TRUE(rig.drive.enabled);
  rig.run(1.2f);
  TEST_ASSERT_FALSE(rig.drive.enabled);
}

void test_power_limit_is_respected() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setMotion(MoveMode::Step, 50.0f, 150.0f, 40.0f);
  rig.control.goToFloor(1);
  for (int i = 0; i < 500; ++i) {
    rig.tick();
    TEST_ASSERT_TRUE(fabsf(rig.drive.duty) <= 40.0f);
  }
}

// ------------------------------------------------------------------- faults

void test_reversed_encoder_is_caught_and_fixable() {
  SimulatedLift s;
  s.encoderReversed = true;
  Rig rig(s);
  TEST_ASSERT_FALSE(rig.learn());
  ASSERT_FAULT(WrongDirection, rig);
  rig.control.clearFault();
  rig.control.setWiring(false, true);
  TEST_ASSERT_TRUE(rig.learn());
}

void test_reversed_motor_is_caught_and_fixable() {
  SimulatedLift s;
  s.motorReversed = true;
  Rig rig(s);
  TEST_ASSERT_FALSE(rig.learn());
  ASSERT_FAULT(WrongDirection, rig);
  rig.control.clearFault();
  rig.control.setWiring(true, false);
  TEST_ASSERT_TRUE(rig.learn());
}

void test_motor_reversed_after_learning_is_not_called_overtravel() {
  for (int parked : {1, 3}) {
    Rig rig;
    TEST_ASSERT_TRUE(rig.learn());
    TEST_ASSERT_TRUE(rig.call(parked));
    rig.sim.motorReversed = true;
    rig.control.goToFloor(2);
    rig.run(5.0f);
    ASSERT_FAULT(WrongDirection, rig);
  }
}

void test_both_reversed_is_caught_at_the_top_switch() {
  SimulatedLift s;
  s.motorReversed = true;
  s.encoderReversed = true;
  Rig rig(s);
  TEST_ASSERT_FALSE(rig.learn());
  ASSERT_FAULT(WrongDirection, rig);
}

void test_missing_motor_power_is_caught() {
  SimulatedLift s;
  s.powerOff = true;
  Rig rig(s);
  rig.control.learnFloors();
  rig.run(5.0f);
  ASSERT_FAULT(MotorStalled, rig);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
}

void test_dead_encoder_is_caught() {
  SimulatedLift s;
  s.encoderDead = true;
  Rig rig(s);
  rig.control.learnFloors();
  rig.run(5.0f);
  ASSERT_FAULT(MotorStalled, rig);
}

void test_broken_middle_switch_is_reported() {
  SimulatedLift s;
  s.switchBroken[1] = true;
  Rig rig(s);
  TEST_ASSERT_FALSE(rig.learn());
  ASSERT_FAULT(MiddleSwitchMissing, rig);
}

void test_broken_bottom_switch_ends_homing() {
  Rig first;
  TEST_ASSERT_TRUE(first.learn());
  SimulatedLift s;
  s.switchBroken[0] = true;
  s.frame = 1000.0f;
  Rig rig(s, first.control.settings());
  rig.control.home();
  rig.run(40.0f);
  ASSERT_FAULT(BottomSwitchMissing, rig);
}

void test_position_error_at_a_switch_forces_homing() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.sim.y -= 60.0f;
  rig.sim.cableSlip = 60.0f;
  rig.control.goToFloor(1);
  rig.run(8.0f);
  ASSERT_FAULT(PositionLost, rig);
  TEST_ASSERT_FALSE(rig.control.status().homed);
}

void test_lift_recovers_after_running_past_the_end() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  TEST_ASSERT_TRUE(rig.call(1));
  rig.sim.y = -13.0f;
  rig.tick();
  rig.tick();
  ASSERT_FAULT(Overtravel, rig);
  rig.control.clearFault();
  rig.control.goToFloor(2);
  TEST_ASSERT_TRUE(rig.runUntil(State::Holding, 40.0f));
  TEST_ASSERT_EQUAL_INT(2, rig.control.status().atFloor);
}

void test_calls_are_refused_during_a_fault() {
  SimulatedLift s;
  s.powerOff = true;
  Rig rig(s);
  rig.control.learnFloors();
  rig.run(5.0f);
  rig.control.goToFloor(2);
  ASSERT_STATE(Fault, rig);
  rig.press(1);
  ASSERT_STATE(Idle, rig);
}

void test_repeated_wiring_setting_keeps_learned_levels() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setWiring(false, false);
  TEST_ASSERT_TRUE(rig.control.settings().floorsLearned);
  rig.control.setWiring(false, true);
  TEST_ASSERT_FALSE(rig.control.settings().floorsLearned);
  ASSERT_NOTICE(RelearnNeeded, rig);
}

// ---------------------------------------------------------------- auto-tune

struct Motor {
  const char* name;
  float topSpeed, lag, friction, stiction, gravity, countsPerMm;
};

// The gear ratio is not confirmed, so tuning has to cope with the range of
// motors sold as JGA25-370.
constexpr Motor kMotors[] = {
    {"60 rpm", 95, 0.08f, 9, 14, 6, 46.7f},
    {"60 rpm, stiff guides", 80, 0.05f, 18, 25, 8, 46.7f},
    {"100 rpm", 160, 0.10f, 6, 9, 8, 28.0f},
    {"200 rpm", 300, 0.12f, 8, 12, 4, 14.0f},
    {"200 rpm, heavy cabin", 250, 0.20f, 10, 16, 10, 14.0f},
};

void test_auto_tune_gives_working_gains_on_every_motor() {
  for (const Motor& m : kMotors) {
    SimulatedLift s;
    s.topSpeed = m.topSpeed;
    s.timeConstant = m.lag;
    s.friction = m.friction;
    s.stiction = m.stiction;
    s.gravity = m.gravity;
    s.countsPerMm = m.countsPerMm;
    Rig rig(s);
    TEST_ASSERT_TRUE_MESSAGE(rig.learn(), m.name);
    rig.control.startTune(50.0f);
    TEST_ASSERT_TRUE_MESSAGE(rig.runUntil(State::Idle, 60.0f), m.name);
    const TuneResult r = rig.control.status().tune;
    TEST_ASSERT_TRUE_MESSAGE(r.valid, m.name);
    rig.control.setGains(gainsFor(TuneRule::TyreusLuyben, r.ku, r.tu));

    TEST_ASSERT_TRUE_MESSAGE(rig.call(1), m.name);
    rig.lowest = 1000.0f;
    rig.highest = -1000.0f;
    TEST_ASSERT_TRUE_MESSAGE(rig.call(2), m.name);
    // Level 2 is 149 mm above level 1; the simulated height starts 2 mm lower.
    TEST_ASSERT_TRUE_MESSAGE(rig.highest < 147.0f + 8.0f, m.name);
    TEST_ASSERT_TRUE_MESSAGE(rig.call(3), m.name);
    TEST_ASSERT_TRUE_MESSAGE(rig.call(1), m.name);
  }
}

void test_auto_tune_stays_away_from_the_switches() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.startTune(80.0f);
  TEST_ASSERT_TRUE(rig.runUntil(State::Tuning, 30.0f));
  while (rig.state() == State::Tuning) {
    rig.tick();
    TEST_ASSERT_EQUAL_INT(0, rig.control.status().atFloor);
  }
  ASSERT_NOTICE(TuneDone, rig);
}

void test_any_button_stops_tuning() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.startTune(50.0f);
  TEST_ASSERT_TRUE(rig.runUntil(State::Tuning, 30.0f));
  rig.press(1);
  ASSERT_STATE(Idle, rig);
  TEST_ASSERT_FALSE(rig.control.status().tune.valid);
}

void test_tuning_needs_a_known_position() {
  Rig first;
  TEST_ASSERT_TRUE(first.learn());
  Rig rig(SimulatedLift(), first.control.settings());
  rig.control.startTune(50.0f);
  ASSERT_STATE(Idle, rig);
  ASSERT_NOTICE(HomeFirst, rig);
}

// -------------------------------------------------------------- motor test

Rig at_level_1(SimulatedLift s = SimulatedLift()) {
  Rig rig(s);
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.home();
  TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 60.0f));
  rig.run(0.5f);  // the page waits for a standstill too
  return rig;
}

// No cabin: nothing weighs on the cable, reaches a switch or hits the frame.
SimulatedLift bare_motor() {
  SimulatedLift s;
  s.gravity = 0.0f;
  s.top = 5000.0f;
  for (bool& broken : s.switchBroken) broken = true;
  return s;
}

void test_motor_test_runs_at_a_fixed_duty_from_the_first_tick() {
  Rig rig = at_level_1();
  rig.control.testMotor(40.0f, true);
  rig.tick();
  ASSERT_STATE(MotorTest, rig);
  TEST_ASSERT_EQUAL_FLOAT(40.0f, rig.drive.duty);
  TEST_ASSERT_EQUAL_UINT32(rig.control.status().moveId,
                           rig.control.sample(0).moveId);
  TEST_ASSERT_TRUE(rig.control.status().openLoop);
  rig.run(1.0f);
  TEST_ASSERT_EQUAL_FLOAT(40.0f, rig.drive.duty);
  // Simulated plant: 0.95 mm/s per % above 6 % gravity and 9 % friction.
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 23.75f, rig.control.status().velocity);
  TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 6.0f));
  ASSERT_NOTICE(MotorTestDone, rig);
  TEST_ASSERT_TRUE(rig.call(2));
  TEST_ASSERT_FALSE(rig.control.status().openLoop);
}

void test_motor_test_stops_below_level_3_on_every_motor() {
  for (float topSpeed : {40.0f, 95.0f, 200.0f, 320.0f}) {
    for (float timeConstant : {0.05f, 0.12f}) {
      SimulatedLift s;
      s.topSpeed = topSpeed;
      s.timeConstant = timeConstant;
      Rig rig = at_level_1(s);
      rig.highest = rig.sim.y;
      rig.control.testMotor(100.0f, true);
      TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 6.0f));
      rig.run(1.0f);
      ASSERT_NOTICE(MotorTestDone, rig);
      TEST_ASSERT_TRUE(rig.highest > 150.0f);
      TEST_ASSERT_TRUE(rig.highest < rig.sim.top);
    }
  }
}

void test_motor_test_with_cabin_needs_a_known_position() {
  Rig rig;
  rig.control.testMotor(40.0f, true);
  ASSERT_STATE(Idle, rig);
  ASSERT_NOTICE(LearnFirst, rig);
  TEST_ASSERT_TRUE(rig.learn());
  Rig restarted(rig.sim, rig.control.settings());
  restarted.control.findDeadZone(true);
  ASSERT_STATE(Idle, restarted);
  ASSERT_NOTICE(HomeFirst, restarted);
}

void test_motor_test_without_cabin_works_before_set_up() {
  Rig rig(bare_motor());
  rig.control.testMotor(100.0f, false);
  TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 6.0f));
  ASSERT_NOTICE(MotorTestDone, rig);
  TEST_ASSERT_TRUE(rig.sim.y > 400.0f);
  TEST_ASSERT_FALSE(rig.control.status().homed);
}

void test_forgotten_cabin_ends_the_test_at_the_first_switch() {
  Rig rig = at_level_1();
  rig.highest = rig.sim.y;
  rig.control.testMotor(100.0f, false);
  TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 6.0f));
  rig.run(1.0f);
  ASSERT_NOTICE(CabinStillOn, rig);
  TEST_ASSERT_TRUE(rig.highest < 20.0f);
}

void test_forgotten_cabin_at_level_3_is_not_driven_into_the_frame() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());  // ends at level 3
  rig.run(0.5f);
  const float parked = rig.sim.y;
  rig.control.testMotor(100.0f, false);
  ASSERT_STATE(Idle, rig);
  ASSERT_NOTICE(CabinStillOn, rig);
  rig.run(1.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, parked, rig.sim.y);
}

void test_dead_zone_is_where_the_cabin_starts_to_move() {
  Rig rig = at_level_1();
  rig.control.findDeadZone(true);
  float duty = 0.0f;
  while (rig.state() == State::MotorTest) {
    duty = rig.drive.duty;
    rig.tick();
  }
  ASSERT_NOTICE(MotorTestDone, rig);
  // Simulated plant: 14 % stiction plus 6 % gravity.
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 20.0f, duty);
}

void test_dead_zone_search_gives_up() {
  SimulatedLift s = bare_motor();
  s.powerOff = true;
  Rig rig(s);
  rig.control.findDeadZone(false);
  TEST_ASSERT_TRUE(rig.runUntil(State::Idle, 12.0f));
  ASSERT_NOTICE(DeadZoneNotFound, rig);
}

void test_any_button_stops_a_motor_test() {
  Rig rig = at_level_1();
  rig.control.testMotor(40.0f, true);
  rig.run(0.5f);
  rig.press(2);
  ASSERT_STATE(Idle, rig);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.drive.duty);
}

void test_motor_test_the_wrong_way_is_a_fault() {
  Rig rig = at_level_1();
  rig.sim.motorReversed = true;
  rig.control.testMotor(40.0f, true);
  TEST_ASSERT_FALSE(rig.runUntil(State::Idle, 6.0f));
  ASSERT_FAULT(WrongDirection, rig);
}

// The driver rule that matters most: never reverse a turning motor.
void test_motor_is_never_reversed_at_speed() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.learn());
  rig.control.setGains({40.0f, 0.0f, 0.0f});
  int direction = 0;
  int zeroTicks = 0;
  const auto check = [&](float duration) {
    for (float t = 0.0f; t < duration; t += kControlDt) {
      rig.tick();
      const float duty = rig.drive.duty;
      const int now = duty > 0.0f ? 1 : (duty < 0.0f ? -1 : 0);
      if (now == 0) {
        ++zeroTicks;
        continue;
      }
      if (direction != 0 && now != direction) TEST_ASSERT_TRUE(zeroTicks > 0);
      direction = now;
      zeroTicks = 0;
    }
  };
  rig.control.goToFloor(1);
  check(0.8f);
  rig.control.goToFloor(3);
  check(6.0f);
  rig.control.stop();
  rig.control.startTune(60.0f);
  check(15.0f);
  rig.control.goToFloor(1);
  check(0.3f);
  rig.control.stop();
  rig.control.testMotor(60.0f, true);
  check(3.0f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_driver_stays_off_after_power_on);
  RUN_TEST(test_buttons_do_nothing_before_levels_are_learned);
  RUN_TEST(test_jog_stops_when_the_page_goes_quiet);
  RUN_TEST(test_jog_power_is_capped);
  RUN_TEST(test_jog_stops_at_end_switch);
  RUN_TEST(test_learning_measures_every_level);
  RUN_TEST(test_learning_works_from_any_starting_height);
  RUN_TEST(test_call_after_restart_homes_first_then_goes_there);
  RUN_TEST(test_any_button_stops_learning);
  RUN_TEST(test_true_travel_rescales_heights);
  RUN_TEST(test_every_call_parks_on_the_switch);
  RUN_TEST(test_new_call_midway_changes_destination);
  RUN_TEST(test_move_right_after_learning_starts_at_the_real_height);
  RUN_TEST(test_smooth_mode_stays_near_its_speed_limit);
  RUN_TEST(test_pushing_the_cabin_brings_the_pid_back);
  RUN_TEST(test_too_little_gain_times_out_instead_of_waiting_forever);
  RUN_TEST(test_stop_brakes_then_releases);
  RUN_TEST(test_power_limit_is_respected);
  RUN_TEST(test_reversed_encoder_is_caught_and_fixable);
  RUN_TEST(test_reversed_motor_is_caught_and_fixable);
  RUN_TEST(test_motor_reversed_after_learning_is_not_called_overtravel);
  RUN_TEST(test_both_reversed_is_caught_at_the_top_switch);
  RUN_TEST(test_missing_motor_power_is_caught);
  RUN_TEST(test_dead_encoder_is_caught);
  RUN_TEST(test_broken_middle_switch_is_reported);
  RUN_TEST(test_broken_bottom_switch_ends_homing);
  RUN_TEST(test_position_error_at_a_switch_forces_homing);
  RUN_TEST(test_lift_recovers_after_running_past_the_end);
  RUN_TEST(test_calls_are_refused_during_a_fault);
  RUN_TEST(test_repeated_wiring_setting_keeps_learned_levels);
  RUN_TEST(test_auto_tune_gives_working_gains_on_every_motor);
  RUN_TEST(test_auto_tune_stays_away_from_the_switches);
  RUN_TEST(test_any_button_stops_tuning);
  RUN_TEST(test_tuning_needs_a_known_position);
  RUN_TEST(test_motor_test_runs_at_a_fixed_duty_from_the_first_tick);
  RUN_TEST(test_motor_test_stops_below_level_3_on_every_motor);
  RUN_TEST(test_motor_test_with_cabin_needs_a_known_position);
  RUN_TEST(test_motor_test_without_cabin_works_before_set_up);
  RUN_TEST(test_forgotten_cabin_ends_the_test_at_the_first_switch);
  RUN_TEST(test_forgotten_cabin_at_level_3_is_not_driven_into_the_frame);
  RUN_TEST(test_dead_zone_is_where_the_cabin_starts_to_move);
  RUN_TEST(test_dead_zone_search_gives_up);
  RUN_TEST(test_any_button_stops_a_motor_test);
  RUN_TEST(test_motor_test_the_wrong_way_is_a_fault);
  RUN_TEST(test_motor_is_never_reversed_at_speed);
  return UNITY_END();
}
