#pragma once

#include <stdint.h>

namespace lift {

constexpr int kFloorCount = 3;

// PID gains in the units the web page shows. Output is motor duty in percent.
struct Gains {
  float kp;  // % per mm
  float ki;  // % per mm per second
  float kd;  // % per mm/s
};

enum class MoveMode : uint8_t {
  Step,    // the target jumps to the floor
  Smooth,  // the target follows a speed and acceleration limited ramp
};

// Everything that survives a restart.
struct Settings {
  // Safe starting point for any likely motor. Auto-tune finds better ones.
  Gains gains{6.0f, 6.0f, 0.6f};
  MoveMode mode = MoveMode::Step;
  float speedMmS = 50.0f;
  float accelMmS2 = 150.0f;
  float maxDuty = 100.0f;

  // Cabin travel between its resting places at level 1 and level 3.
  float travelMm = 300.0f;
  bool travelMeasured = false;

  // Encoder counts above the point where the level 1 switch closes.
  bool floorsLearned = false;
  int32_t middleCounts = 0;
  int32_t topCounts = 0;

  bool invertMotor = false;
  bool invertEncoder = false;

  bool displayUpsideDown = false;
  bool displayBacklight = true;
};

struct Limits {
  float min;
  float max;
  float clamp(float v) const { return v < min ? min : (v > max ? max : v); }
};

constexpr Limits kKpLimits{0.0f, 100.0f};
constexpr Limits kKiLimits{0.0f, 500.0f};
constexpr Limits kKdLimits{0.0f, 20.0f};
constexpr Limits kSpeedLimits{5.0f, 500.0f};
constexpr Limits kAccelLimits{10.0f, 5000.0f};
constexpr Limits kMaxDutyLimits{20.0f, 100.0f};
constexpr Limits kTravelLimits{50.0f, 2000.0f};
constexpr Limits kTuneDutyLimits{20.0f, 100.0f};
constexpr Limits kJogDutyLimits{10.0f, 60.0f};
constexpr Limits kMotorTestDutyLimits{1.0f, 100.0f};

struct Inputs {
  int32_t counts = 0;
  bool limit[kFloorCount] = {};   // true = cabin on the switch
  bool button[kFloorCount] = {};  // true = pressed
};

struct Drive {
  float duty = 0.0f;     // -100..100, positive drives RPWM (up)
  bool enabled = false;  // false = driver off, motor free
};

enum class State : uint8_t {
  Idle,
  Homing,
  Learning,
  Moving,
  Holding,
  TuneApproach,
  Tuning,
  Jogging,
  MotorTest,
  Fault,
};

enum class Fault : uint8_t {
  None,
  MotorStalled,
  WrongDirection,
  BottomSwitchMissing,
  MiddleSwitchMissing,
  TopSwitchMissing,
  PositionLost,
  Overtravel,
};

// One-off messages for the person at the controls.
enum class Notice : uint8_t {
  None,
  LearnFirst,
  HomeFirst,
  Busy,
  ClearFaultFirst,
  HomeDone,
  LearnDone,
  MoveTimedOut,
  TuneDone,
  TuneNoOscillation,
  TuneDrifted,
  RelearnNeeded,
  MotorTestDone,
  CabinStillOn,
  DeadZoneNotFound,
};

struct Sample {
  uint32_t ms;
  uint32_t moveId;  // 0 unless a floor call or a motor test is running
  float setpoint;
  float position;
  float duty;
  float p;
  float i;
  float d;
};

}  // namespace lift
