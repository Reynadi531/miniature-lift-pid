#include <unity.h>

#include "DriveGuard.h"
#include "MotionProfile.h"
#include "Pid.h"
#include "RelayTuner.h"

using namespace lift;

void setUp() {}
void tearDown() {}

constexpr float kDt = 0.01f;
constexpr Limits kFull{-100.0f, 100.0f};

void test_terms_follow_their_gains() {
  Pid pid;
  const auto t = pid.update({2.0f, 1.0f, 0.5f}, 10.0f, -4.0f, kDt, kFull);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 20.0f, t.p);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.1f, t.i);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, -2.0f, t.d);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 18.1f, t.out);
}

void test_integral_does_not_wind_up_while_saturated() {
  Pid pid;
  const Gains g{5.0f, 10.0f, 0.0f};
  Pid::Terms t;
  for (int i = 0; i < 500; ++i) t = pid.update(g, 100.0f, 0.0f, kDt, kFull);
  TEST_ASSERT_EQUAL_FLOAT(100.0f, t.out);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, t.i);
}

void test_changing_ki_does_not_jump_the_output() {
  Pid pid;
  for (int i = 0; i < 100; ++i) pid.update({0, 10.0f, 0}, 2.0f, 0, kDt, kFull);
  const float before = pid.update({0, 10.0f, 0}, 0.0f, 0, kDt, kFull).out;
  const float after = pid.update({0, 40.0f, 0}, 0.0f, 0, kDt, kFull).out;
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, before, after);
}

void test_ki_of_zero_removes_the_integral_term() {
  Pid pid;
  for (int i = 0; i < 100; ++i) pid.update({0, 10.0f, 0}, 2.0f, 0, kDt, kFull);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pid.update({0, 0, 0}, 2, 0, kDt, kFull).out);
}

void test_integral_empties_when_that_direction_is_blocked() {
  Pid pid;
  for (int i = 0; i < 200; ++i) pid.update({1, 10, 0}, -2.0f, 0, kDt, kFull);
  const auto t = pid.update({1, 10, 0}, 1.5f, 0, kDt, Limits{0.0f, 100.0f});
  TEST_ASSERT_EQUAL_FLOAT(0.0f, t.i);
  TEST_ASSERT_TRUE(t.out > 0.0f);
}

void test_ramp_respects_limits_and_lands_on_target() {
  MotionProfile ramp;
  ramp.reset(0.0f);
  float previousSpeed = 0.0f;
  for (int i = 0; i < 1000; ++i) {
    ramp.step(150.0f, 50.0f, 150.0f, kDt);
    TEST_ASSERT_TRUE(ramp.position() <= 150.001f);
    TEST_ASSERT_TRUE(ramp.velocity() <= 50.001f);
    TEST_ASSERT_TRUE(fabsf(ramp.velocity() - previousSpeed) <= 3.01f);
    previousSpeed = ramp.velocity();
  }
  TEST_ASSERT_EQUAL_FLOAT(150.0f, ramp.position());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, ramp.velocity());
}

void test_ramp_can_turn_around_midway() {
  MotionProfile ramp;
  ramp.reset(0.0f);
  for (int i = 0; i < 100; ++i) ramp.step(300.0f, 50.0f, 150.0f, kDt);
  for (int i = 0; i < 1000; ++i) ramp.step(0.0f, 50.0f, 150.0f, kDt);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, ramp.position());
}

void test_guard_brakes_before_reversing() {
  DriveGuard guard;
  TEST_ASSERT_EQUAL_FLOAT(60.0f, guard.apply(60.0f, 80.0f, kDt));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, guard.apply(-60.0f, 80.0f, kDt));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, guard.apply(-60.0f, 40.0f, kDt));
  TEST_ASSERT_EQUAL_FLOAT(-60.0f, guard.apply(-60.0f, 2.0f, kDt));
}

void test_guard_always_gives_one_tick_at_zero() {
  DriveGuard guard;
  guard.apply(10.0f, 0.0f, kDt);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, guard.apply(-10.0f, 0.0f, kDt));
  TEST_ASSERT_EQUAL_FLOAT(-10.0f, guard.apply(-10.0f, 0.0f, kDt));
}

void test_guard_does_not_block_forever() {
  DriveGuard guard;
  guard.apply(60.0f, 80.0f, kDt);
  float out = 0.0f;
  for (int i = 0; i < 20; ++i) out = guard.apply(-60.0f, 80.0f, kDt);
  TEST_ASSERT_EQUAL_FLOAT(-60.0f, out);
}

void test_tuning_rules_match_the_textbook() {
  const Gains zn = gainsFor(TuneRule::ZieglerNicholsPid, 10.0f, 0.5f);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 6.0f, zn.kp);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 24.0f, zn.ki);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.375f, zn.kd);
  const Gains p = gainsFor(TuneRule::ZieglerNicholsP, 10.0f, 0.5f);
  TEST_ASSERT_EQUAL_FLOAT(5.0f, p.kp);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, p.ki);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, p.kd);
}

// Integrator with lag, y'' = (K u - y') / T, has a known ultimate gain only in
// combination with a delay, so check the relay against its own prediction:
// the measured Ku and Tu must describe the point where the plant phase is -180.
void test_relay_finds_ultimate_point_of_known_plant() {
  constexpr float kGain = 1.0f;
  constexpr float kLag = 0.1f;
  constexpr int kDelayTicks = 5;
  RelayTuner tuner;
  tuner.begin(100.0f, 50.0f, 40.0f);
  float y = 100.0f;
  float v = 0.0f;
  float delayed[kDelayTicks] = {};
  int slot = 0;
  for (int i = 0; i < 4000; ++i) {
    const float u = tuner.update(y, kDt);
    const float applied = delayed[slot];
    delayed[slot] = u;
    slot = (slot + 1) % kDelayTicks;
    v += kDt * (kGain * applied - v) / kLag;
    y += kDt * v;
    if (tuner.status() != RelayTuner::Status::Running) break;
  }
  TEST_ASSERT_TRUE(tuner.status() == RelayTuner::Status::Done);
  const TuneResult r = tuner.result();
  const float w = 2.0f * static_cast<float>(M_PI) / r.tu;
  const float plant =
      kGain / (w * sqrtf(1.0f + w * w * kLag * kLag));
  // The describing function is an approximation; 15% is typical for it.
  TEST_ASSERT_FLOAT_WITHIN(0.15f, 1.0f, plant * r.ku);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_terms_follow_their_gains);
  RUN_TEST(test_integral_does_not_wind_up_while_saturated);
  RUN_TEST(test_changing_ki_does_not_jump_the_output);
  RUN_TEST(test_ki_of_zero_removes_the_integral_term);
  RUN_TEST(test_integral_empties_when_that_direction_is_blocked);
  RUN_TEST(test_ramp_respects_limits_and_lands_on_target);
  RUN_TEST(test_ramp_can_turn_around_midway);
  RUN_TEST(test_guard_brakes_before_reversing);
  RUN_TEST(test_guard_always_gives_one_tick_at_zero);
  RUN_TEST(test_guard_does_not_block_forever);
  RUN_TEST(test_tuning_rules_match_the_textbook);
  RUN_TEST(test_relay_finds_ultimate_point_of_known_plant);
  return UNITY_END();
}
