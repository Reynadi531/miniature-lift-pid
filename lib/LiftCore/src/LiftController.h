#pragma once

#include "DriveGuard.h"
#include "LiftTypes.h"
#include "MotionProfile.h"
#include "Pid.h"
#include "RelayTuner.h"

namespace lift {

// Fixed control period. tick() must be called at this rate.
constexpr float kControlDt = 0.01f;

struct Status {
  State state = State::Idle;
  Fault fault = Fault::None;
  Notice notice = Notice::None;
  uint32_t noticeSeq = 0;  // changes whenever a notice is raised

  bool homed = false;
  int targetFloor = 0;  // 1..3, 0 = none
  int atFloor = 0;      // 1..3 from the limit switches, 0 = between floors
  Inputs inputs;
  int32_t counts = 0;  // after the encoder direction setting is applied

  float position = 0.0f;
  float velocity = 0.0f;
  float duty = 0.0f;
  float floorMm[kFloorCount] = {};
  float countsPerMm = 1.0f;

  uint32_t moveId = 0;  // changes on every floor call or motor test that starts
  bool openLoop = false;  // moveId is a motor test, so the PID is not involved
  float moveFrom = 0.0f;
  float moveTo = 0.0f;

  int tuneCycle = 0;
  uint32_t tuneSeq = 0;  // changes whenever a new tuning result is ready
  TuneResult tune;

  uint32_t settingsRev = 0;  // changes whenever settings change
};

// The lift's behaviour, free of any hardware access: inputs in, motor duty out.
// Not thread safe; one task owns it.
class LiftController {
 public:
  explicit LiftController(const Settings& settings);

  Drive tick(const Inputs& raw);

  void goToFloor(int floor);
  void stop();
  void home();
  void learnFloors();
  void startTune(float relayDuty);
  // Runs the motor directly for a wiring check. Must be repeated within
  // kJogTimeoutS or the motor stops.
  void jog(float duty);
  // Runs the motor up at a fixed duty, without the PID, to measure its speed and
  // time constant. With the cabin on the cable the run ends below level 3.
  void testMotor(float duty, bool cabinOn);
  // Raises the duty slowly from zero until the motor starts to turn.
  void findDeadZone(bool cabinOn);
  void clearFault();

  void setGains(const Gains& gains);
  void setMotion(MoveMode mode, float speedMmS, float accelMmS2, float maxDuty);
  void setTravel(float mm);
  void setWiring(bool invertMotor, bool invertEncoder);
  void setDisplay(bool upsideDown, bool backlight);

  const Settings& settings() const { return settings_; }
  const Status& status() const { return status_; }
  Sample sample(uint32_t ms) const;
  bool inMotion() const;

  // The end switches close slightly before the cabin's resting place, so the
  // switch stays pressed while the cabin is parked.
  static constexpr float kPressDepthMm = 2.0f;
  static constexpr float kArriveToleranceMm = 1.0f;
  static constexpr float kMoveTimeoutS = 20.0f;
  static constexpr float kJogTimeoutS = 0.4f;
  static constexpr float kMotorTestS = 5.0f;
  // Used until the learning run has measured the real value. Matches 11 pulses
  // per motor turn, a 1:30 gearbox and a 30 mm drum.
  static constexpr float kAssumedCountsPerMm = 14.0f;

 private:
  enum class Phase : uint8_t { LeaveBottom, SeekBottom, SeekTop };

  void enter(State next);
  void raise(Notice notice);
  void trip(Fault fault);
  void settingsChanged();
  void updateGeometry();
  void updatePosition();
  void readInputs(const Inputs& raw);
  void handleButtons();

  bool ready();
  void beginMove(int floor);
  void beginMotorTest(float duty, bool ramp, bool cabinOn);
  void beginSeek(State state);
  void reachedBottom();
  void reachedTop();

  float tickSeek();
  float tickMove();
  float tickHold();
  float tickTuneApproach();
  float tickTune();
  float tickJog();
  float tickMotorTest();

  float seekSpeed() const;
  float slowDrive(float speedMmS);
  Limits allowedDuty() const;
  bool positionPlausible();
  void watchMotor(float duty, float threshold);

  Settings settings_;
  Status status_;
  Inputs inputs_;
  Inputs previous_;

  // Set at start-up and when the encoder direction flips: take the next count
  // as it is instead of reading the jump as motion.
  bool resync_ = true;
  bool everDriven_ = false;
  int32_t zeroCounts_ = 0;   // count at which the level 1 switch closed
  int32_t lastCounts_ = 0;

  Pid pid_;
  Pid::Terms terms_;
  MotionProfile profile_;
  DriveGuard guard_;
  RelayTuner tuner_;

  float setpoint_ = 0.0f;
  float stateTime_ = 0.0f;
  float settledTime_ = 0.0f;

  Phase phase_ = Phase::SeekBottom;
  int pendingFloor_ = 0;
  float seekStart_ = 0.0f;
  float slowIntegral_ = 0.0f;
  bool topWasClear_ = false;
  bool middleSeen_ = false;
  bool middleLeft_ = false;
  int32_t middleEnter_ = 0;
  int32_t middleExit_ = 0;

  float relayDuty_ = 0.0f;
  float tuneCentre_ = 0.0f;
  float tuneRoom_ = 0.0f;

  float jogDuty_ = 0.0f;
  float jogAge_ = 0.0f;

  float testDuty_ = 0.0f;
  bool testRamp_ = false;
  bool testCabinOn_ = false;
  bool testLimits_[kFloorCount] = {};  // switches as they were at the start

  float watchTime_ = 0.0f;
  float watchStart_ = 0.0f;
  int watchDirection_ = 0;
};

}  // namespace lift
