#include "LiftController.h"

#include <math.h>

namespace lift {

namespace {

constexpr float kVelocityFilterS = 0.03f;

constexpr float kSettleSpeedMmS = 3.0f;
constexpr float kSettleTimeS = 0.25f;
constexpr float kReengageMm = 2.5f;

// Homing, learning and approaching the tuning height.
constexpr float kSeekSpeedMmS = 25.0f;
// Before the first learning run the scale is a guess, and with a high-ratio
// gearbox the cabin really moves at about a third of this.
constexpr float kFirstSeekSpeedMmS = 35.0f;
constexpr float kSlowMaxDuty = 60.0f;
constexpr float kSlowKp = 0.4f;  // % per mm/s
constexpr float kSlowKi = 2.5f;  // % per mm/s per second
constexpr float kSeekTimeoutS = 60.0f;
constexpr float kFirstSeekTimeoutS = 120.0f;

constexpr float kOvertravelMm = 10.0f;
constexpr float kSwitchMismatchMm = 12.0f;

// The motor counts as not moving when it is pushed this hard for this long
// without progress.
constexpr float kStallDuty = 50.0f;
constexpr float kStallTimeS = 0.6f;
constexpr float kStallProgressMm = 0.5f;
constexpr float kWrongWayMm = 1.5f;

constexpr float kTuneMaxDeviationMm = 40.0f;

// Room left below level 3 when a motor test cuts the power: a fixed part, and a
// part that grows with speed because the cabin still coasts.
constexpr float kTestMarginMm = 10.0f;
constexpr float kTestBrakeS = 0.15f;
constexpr float kDeadZoneRampPerS = 5.0f;  // % duty per second
constexpr float kDeadZoneMaxDuty = 50.0f;
constexpr float kDeadZoneMovedMm = 0.5f;

// After a stop the motor is braked this long, then the driver is switched off.
constexpr float kBrakeBeforeReleaseS = 1.0f;

}  // namespace

LiftController::LiftController(const Settings& settings) : settings_(settings) {
  updateGeometry();
}

// ---------------------------------------------------------------- main tick

Drive LiftController::tick(const Inputs& raw) {
  readInputs(raw);
  handleButtons();
  stateTime_ += kControlDt;

  float duty = 0.0f;
  switch (status_.state) {
    case State::Idle:
    case State::Fault:
      break;
    case State::Homing:
    case State::Learning:
      duty = tickSeek();
      break;
    case State::Moving:
      duty = tickMove();
      break;
    case State::Holding:
      duty = tickHold();
      break;
    case State::TuneApproach:
      duty = tickTuneApproach();
      break;
    case State::Tuning:
      duty = tickTune();
      break;
    case State::Jogging:
      duty = tickJog();
      break;
    case State::MotorTest:
      duty = tickMotorTest();
      break;
  }

  // A tick can end in a stop or a fault. Never carry its duty past that point.
  if (!inMotion()) duty = 0.0f;
  duty = guard_.apply(duty, status_.velocity, kControlDt);
  status_.duty = duty;

  const bool resting =
      status_.state == State::Idle || status_.state == State::Fault;
  Drive drive;
  drive.duty = settings_.invertMotor ? -duty : duty;
  everDriven_ = everDriven_ || !resting;
  drive.enabled =
      !resting || (everDriven_ && stateTime_ < kBrakeBeforeReleaseS);
  return drive;
}

void LiftController::readInputs(const Inputs& raw) {
  previous_ = inputs_;
  inputs_ = raw;
  if (settings_.invertEncoder) inputs_.counts = -raw.counts;
  if (resync_) {
    previous_ = inputs_;
    lastCounts_ = inputs_.counts;
    resync_ = false;
  }

  const int32_t delta = inputs_.counts - lastCounts_;
  lastCounts_ = inputs_.counts;
  const float speed = delta / status_.countsPerMm / kControlDt;
  const float blend = kControlDt / (kVelocityFilterS + kControlDt);
  status_.velocity += blend * (speed - status_.velocity);
  updatePosition();

  status_.inputs = inputs_;
  status_.counts = inputs_.counts;
  status_.atFloor = 0;
  for (int i = 0; i < kFloorCount; ++i) {
    if (inputs_.limit[i]) status_.atFloor = i + 1;
  }
}

void LiftController::handleButtons() {
  for (int i = 0; i < kFloorCount; ++i) {
    if (!inputs_.button[i] || previous_.button[i]) continue;
    switch (status_.state) {
      case State::Fault:
        clearFault();
        return;
      // These runs were started from the web page. The panel buttons are the
      // nearest thing to an emergency stop, so any of them ends the run.
      case State::Learning:
      case State::TuneApproach:
      case State::Tuning:
      case State::Jogging:
      case State::MotorTest:
        stop();
        return;
      default:
        goToFloor(i + 1);
        return;
    }
  }
}

// ----------------------------------------------------------------- commands

void LiftController::goToFloor(int floor) {
  if (floor < 1 || floor > kFloorCount) return;
  if (status_.state == State::Homing) {
    pendingFloor_ = floor;
    status_.targetFloor = floor;
    return;
  }
  const bool canRetarget =
      status_.state == State::Moving || status_.state == State::Holding;
  if (!canRetarget && !ready()) return;
  if (!settings_.floorsLearned) {
    raise(Notice::LearnFirst);
    return;
  }
  if (!status_.homed) {
    beginSeek(State::Homing);
    pendingFloor_ = floor;
    status_.targetFloor = floor;
    return;
  }
  beginMove(floor);
}

void LiftController::stop() {
  if (status_.state == State::Fault || status_.state == State::Idle) return;
  enter(State::Idle);
}

void LiftController::home() {
  if (ready()) beginSeek(State::Homing);
}

void LiftController::learnFloors() {
  if (ready()) beginSeek(State::Learning);
}

void LiftController::startTune(float relayDuty) {
  if (!ready()) return;
  if (!settings_.floorsLearned) {
    raise(Notice::LearnFirst);
    return;
  }
  if (!status_.homed) {
    raise(Notice::HomeFirst);
    return;
  }

  // Oscillate halfway between two floors, clear of every switch lever.
  const float* f = status_.floorMm;
  const bool lowerGap = status_.position < f[1];
  const float bottom = lowerGap ? f[0] : f[1];
  const float top = lowerGap ? f[1] : f[2];
  relayDuty_ = kTuneDutyLimits.clamp(relayDuty);
  tuneCentre_ = 0.5f * (bottom + top);
  tuneRoom_ = fminf(0.35f * (top - bottom), kTuneMaxDeviationMm);
  status_.tuneCycle = 0;
  enter(State::TuneApproach);
}

void LiftController::jog(float duty) {
  if (status_.state != State::Jogging) {
    if (!ready()) return;
    enter(State::Jogging);
  }
  const float size = kJogDutyLimits.clamp(fabsf(duty));
  jogDuty_ = duty < 0.0f ? -size : size;
  jogAge_ = 0.0f;
}

void LiftController::testMotor(float duty, bool cabinOn) {
  beginMotorTest(kMotorTestDutyLimits.clamp(duty), false, cabinOn);
}

void LiftController::findDeadZone(bool cabinOn) {
  beginMotorTest(0.0f, true, cabinOn);
}

void LiftController::clearFault() {
  if (status_.state != State::Fault) return;
  status_.fault = Fault::None;
  enter(State::Idle);
}

void LiftController::setGains(const Gains& gains) {
  settings_.gains.kp = kKpLimits.clamp(gains.kp);
  settings_.gains.ki = kKiLimits.clamp(gains.ki);
  settings_.gains.kd = kKdLimits.clamp(gains.kd);
  settingsChanged();
}

void LiftController::setMotion(MoveMode mode, float speedMmS, float accelMmS2,
                               float maxDuty) {
  if (mode == MoveMode::Smooth && settings_.mode != MoveMode::Smooth) {
    profile_.reset(status_.position);
  }
  settings_.mode = mode;
  settings_.speedMmS = kSpeedLimits.clamp(speedMmS);
  settings_.accelMmS2 = kAccelLimits.clamp(accelMmS2);
  settings_.maxDuty = kMaxDutyLimits.clamp(maxDuty);
  settingsChanged();
}

void LiftController::setTravel(float mm) {
  // The scale of every height changes, so the cabin must not be under control.
  if (status_.state == State::Holding) stop();
  if (!ready()) return;
  settings_.travelMm = kTravelLimits.clamp(mm);
  settings_.travelMeasured = true;
  settingsChanged();
}

void LiftController::setWiring(bool invertMotor, bool invertEncoder) {
  if (status_.state == State::Holding) stop();
  if (!ready()) return;
  if (invertMotor == settings_.invertMotor &&
      invertEncoder == settings_.invertEncoder) {
    return;
  }
  const bool hadFloors = settings_.floorsLearned;
  settings_.invertMotor = invertMotor;
  settings_.invertEncoder = invertEncoder;
  // Heights learned with the old directions no longer describe the lift.
  settings_.floorsLearned = false;
  status_.homed = false;
  resync_ = true;
  settingsChanged();
  if (hadFloors) raise(Notice::RelearnNeeded);
}

void LiftController::setDisplay(bool upsideDown, bool backlight) {
  settings_.displayUpsideDown = upsideDown;
  settings_.displayBacklight = backlight;
  settingsChanged();
}

// ------------------------------------------------------- homing and learning

void LiftController::beginSeek(State state) {
  enter(state);
  status_.homed = false;
  phase_ = inputs_.limit[0] ? Phase::LeaveBottom : Phase::SeekBottom;
  seekStart_ = status_.position;
  topWasClear_ = !inputs_.limit[2];
}

float LiftController::tickSeek() {
  if (!inputs_.limit[2]) topWasClear_ = true;
  const float travelled = fabsf(status_.position - seekStart_);
  const float expected = 1.25f * settings_.travelMm + 20.0f;
  const bool tooFar = settings_.floorsLearned && travelled > expected;
  const bool tooLong =
      stateTime_ >
      (settings_.floorsLearned ? kSeekTimeoutS : kFirstSeekTimeoutS);
  float speed = 0.0f;

  switch (phase_) {
    case Phase::LeaveBottom:
      // Back off first, so zero is always taken where the switch closes on the
      // way down and not somewhere inside its lever travel.
      if (!inputs_.limit[0]) {
        phase_ = Phase::SeekBottom;
        slowIntegral_ = 0.0f;
      }
      speed = seekSpeed();
      break;

    case Phase::SeekBottom:
      if (inputs_.limit[0]) {
        reachedBottom();
        return 0.0f;
      }
      if (inputs_.limit[2] && topWasClear_) {
        trip(Fault::WrongDirection);
        return 0.0f;
      }
      if (tooFar || tooLong) {
        trip(Fault::BottomSwitchMissing);
        return 0.0f;
      }
      speed = -seekSpeed();
      break;

    case Phase::SeekTop:
      if (inputs_.limit[1]) {
        if (!middleSeen_) middleEnter_ = inputs_.counts;
        middleSeen_ = true;
        middleLeft_ = false;
      } else if (middleSeen_ && !middleLeft_) {
        middleExit_ = inputs_.counts;
        middleLeft_ = true;
      }
      if (inputs_.limit[2]) {
        reachedTop();
        return 0.0f;
      }
      if (tooFar || tooLong) {
        trip(Fault::TopSwitchMissing);
        return 0.0f;
      }
      speed = seekSpeed();
      break;
  }

  const float duty = slowDrive(speed);
  watchMotor(duty, kStallDuty);
  return duty;
}

void LiftController::reachedBottom() {
  zeroCounts_ = inputs_.counts;
  updatePosition();

  if (status_.state == State::Learning) {
    phase_ = Phase::SeekTop;
    seekStart_ = status_.position;
    stateTime_ = 0.0f;
    slowIntegral_ = 0.0f;
    middleSeen_ = middleLeft_ = false;
    return;
  }

  status_.homed = true;
  const int floor = pendingFloor_;
  if (floor != 0) {
    beginMove(floor);
  } else {
    enter(State::Idle);
    raise(Notice::HomeDone);
  }
}

void LiftController::reachedTop() {
  if (!middleSeen_ || !middleLeft_) {
    trip(Fault::MiddleSwitchMissing);
    return;
  }
  settings_.middleCounts = (middleEnter_ + middleExit_) / 2 - zeroCounts_;
  settings_.topCounts = inputs_.counts - zeroCounts_;
  settings_.floorsLearned = true;
  status_.homed = true;
  settingsChanged();
  enter(State::Idle);
  raise(Notice::LearnDone);
}

float LiftController::seekSpeed() const {
  return settings_.floorsLearned ? kSeekSpeedMmS : kFirstSeekSpeedMmS;
}

// Holds a low speed whatever the gear ratio, friction and cabin weight are, so
// homing works before the position PID has been tuned.
float LiftController::slowDrive(float speedMmS) {
  const float error = speedMmS - status_.velocity;
  const Limits range{-kSlowMaxDuty, kSlowMaxDuty};
  slowIntegral_ = range.clamp(slowIntegral_ + kSlowKi * error * kControlDt);
  return range.clamp(slowIntegral_ + kSlowKp * error);
}

// ------------------------------------------------------------- PID movement

void LiftController::beginMove(int floor) {
  enter(State::Moving);
  status_.targetFloor = floor;
  ++status_.moveId;
  status_.openLoop = false;
  status_.moveFrom = status_.position;
  status_.moveTo = status_.floorMm[floor - 1];
  profile_.reset(status_.position);
}

float LiftController::tickMove() {
  if (!positionPlausible()) return 0.0f;

  const float target = status_.moveTo;
  float setpointSpeed = 0.0f;
  if (settings_.mode == MoveMode::Smooth) {
    profile_.step(target, settings_.speedMmS, settings_.accelMmS2, kControlDt);
    setpoint_ = profile_.position();
    setpointSpeed = profile_.velocity();
  } else {
    setpoint_ = target;
  }

  terms_ = pid_.update(settings_.gains, setpoint_ - status_.position,
                       setpointSpeed - status_.velocity, kControlDt,
                       allowedDuty());
  const float duty = terms_.out;
  watchMotor(duty, fminf(kStallDuty, 0.9f * settings_.maxDuty));
  if (status_.state != State::Moving) return 0.0f;

  const bool close = fabsf(target - status_.position) <= kArriveToleranceMm;
  const bool still = fabsf(status_.velocity) < kSettleSpeedMmS;
  settledTime_ = close && still ? settledTime_ + kControlDt : 0.0f;
  if (settledTime_ >= kSettleTimeS) {
    enter(State::Holding);
    return 0.0f;
  }
  if (stateTime_ > kMoveTimeoutS) {
    enter(State::Idle);
    raise(Notice::MoveTimedOut);
    return 0.0f;
  }
  return duty;
}

float LiftController::tickHold() {
  if (!positionPlausible()) return 0.0f;
  setpoint_ = status_.moveTo;
  // Parked with the motor braked. If the cabin is pushed or sinks, the PID
  // takes over again.
  if (fabsf(setpoint_ - status_.position) > kReengageMm) {
    enter(State::Moving);
    profile_.reset(status_.position);
  }
  return 0.0f;
}

// Past level 1 or level 3 the motor may only drive back towards the shaft. The
// PID gets this as its output range, so its integral does not wind up against
// the end either.
Limits LiftController::allowedDuty() const {
  const bool pastTop = status_.position >= status_.floorMm[kFloorCount - 1];
  const bool pastBottom = status_.position <= status_.floorMm[0];
  return Limits{pastBottom ? 0.0f : -settings_.maxDuty,
                pastTop ? 0.0f : settings_.maxDuty};
}

bool LiftController::positionPlausible() {
  const float bottom = status_.floorMm[0];
  const float top = status_.floorMm[kFloorCount - 1];
  const float y = status_.position;
  if ((inputs_.limit[0] && y > bottom + kSwitchMismatchMm) ||
      (inputs_.limit[2] && y < top - kSwitchMismatchMm)) {
    status_.homed = false;
    trip(Fault::PositionLost);
    return false;
  }
  const bool belowEnd = y < bottom - kOvertravelMm;
  const bool aboveEnd = y > top + kOvertravelMm;
  if (belowEnd || aboveEnd) {
    // Homing again is the way back: it drives the cabin off the end switch and
    // rules out a cable that went slack and wound up wrongly.
    status_.homed = false;
    // Overshoot ends beyond the target. Leaving through the other end means the
    // motor ran backwards, and lower gains would not help.
    const float distance = status_.moveTo - status_.moveFrom;
    const bool backwards = (status_.state == State::Moving ||
                            status_.state == State::MotorTest) &&
                           ((belowEnd && distance > 0.0f) ||
                            (aboveEnd && distance < 0.0f));
    trip(backwards ? Fault::WrongDirection : Fault::Overtravel);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------- auto-tune

float LiftController::tickTuneApproach() {
  if (!positionPlausible()) return 0.0f;
  setpoint_ = tuneCentre_;
  const float error = tuneCentre_ - status_.position;
  const bool close = fabsf(error) < kArriveToleranceMm;
  settledTime_ = close ? settledTime_ + kControlDt : 0.0f;
  if (settledTime_ >= kSettleTimeS) {
    tuner_.begin(tuneCentre_, relayDuty_, tuneRoom_);
    enter(State::Tuning);
    return 0.0f;
  }
  if (close) {
    slowIntegral_ = 0.0f;
    return 0.0f;
  }
  const float duty = slowDrive(error > 0.0f ? kSeekSpeedMmS : -kSeekSpeedMmS);
  watchMotor(duty, kStallDuty);
  return duty;
}

float LiftController::tickTune() {
  if (!positionPlausible()) return 0.0f;
  setpoint_ = tuneCentre_;
  const float duty = tuner_.update(status_.position, kControlDt);
  status_.tuneCycle = tuner_.cyclesDone();

  switch (tuner_.status()) {
    case RelayTuner::Status::Running:
      watchMotor(duty, fminf(kStallDuty, 0.9f * relayDuty_));
      return duty;
    case RelayTuner::Status::Done:
      status_.tune = tuner_.result();
      ++status_.tuneSeq;
      enter(State::Idle);
      raise(Notice::TuneDone);
      break;
    case RelayTuner::Status::NoOscillation:
      enter(State::Idle);
      raise(Notice::TuneNoOscillation);
      break;
    case RelayTuner::Status::Drifted:
      enter(State::Idle);
      raise(Notice::TuneDrifted);
      break;
  }
  return 0.0f;
}

// ---------------------------------------------------------------------- jog

float LiftController::tickJog() {
  jogAge_ += kControlDt;
  if (jogAge_ > kJogTimeoutS) {
    enter(State::Idle);
    return 0.0f;
  }
  if (jogDuty_ > 0.0f && inputs_.limit[2]) return 0.0f;
  if (jogDuty_ < 0.0f && inputs_.limit[0]) return 0.0f;
  return jogDuty_;
}

// --------------------------------------------------------------- motor test

void LiftController::beginMotorTest(float duty, bool ramp, bool cabinOn) {
  if (!ready()) return;
  if (cabinOn && !settings_.floorsLearned) {
    raise(Notice::LearnFirst);
    return;
  }
  if (cabinOn && !status_.homed) {
    raise(Notice::HomeFirst);
    return;
  }
  // At level 3 no switch would change on the way into the frame.
  if (!cabinOn && inputs_.limit[kFloorCount - 1]) {
    raise(Notice::CabinStillOn);
    return;
  }
  // The time constant is read from the first tick, so the guard must not hold
  // the motor back because it last ran the other way.
  if (status_.duty == 0.0f && fabsf(status_.velocity) < kSettleSpeedMmS) {
    guard_.reset();
  }
  enter(State::MotorTest);
  testDuty_ = duty;
  testRamp_ = ramp;
  testCabinOn_ = cabinOn;
  for (int i = 0; i < kFloorCount; ++i) testLimits_[i] = inputs_.limit[i];
  ++status_.moveId;
  status_.openLoop = true;
  status_.moveFrom = status_.position;
  status_.moveTo = status_.floorMm[kFloorCount - 1];
  // The drum turns without the cabin, so the count no longer says where it is.
  if (!cabinOn) status_.homed = false;
}

float LiftController::tickMotorTest() {
  bool done = false;
  if (testCabinOn_) {
    if (!positionPlausible()) return 0.0f;
    const float room = status_.floorMm[kFloorCount - 1] - status_.position;
    const float coast = fmaxf(status_.velocity, 0.0f) * kTestBrakeS;
    done = inputs_.limit[2] || room < kTestMarginMm + coast;
  } else {
    // Nothing should touch the switches now. If one changes, the cabin is still
    // on the cable and nothing else would stop it at the frame.
    for (int i = 0; i < kFloorCount; ++i) {
      if (inputs_.limit[i] == testLimits_[i]) continue;
      enter(State::Idle);
      raise(Notice::CabinStillOn);
      return 0.0f;
    }
  }

  if (testRamp_) {
    testDuty_ = kDeadZoneRampPerS * stateTime_;
    done = done || status_.position - status_.moveFrom >= kDeadZoneMovedMm;
    if (!done && testDuty_ > kDeadZoneMaxDuty) {
      enter(State::Idle);
      raise(Notice::DeadZoneNotFound);
      return 0.0f;
    }
  } else {
    done = done || stateTime_ > kMotorTestS;
  }
  if (done) {
    enter(State::Idle);
    raise(Notice::MotorTestDone);
    return 0.0f;
  }
  watchMotor(testDuty_, kStallDuty);
  return testDuty_;
}

// ------------------------------------------------------------------ helpers

bool LiftController::inMotion() const {
  switch (status_.state) {
    case State::Homing:
    case State::Learning:
    case State::Moving:
    case State::TuneApproach:
    case State::Tuning:
    case State::Jogging:
    case State::MotorTest:
      return true;
    default:
      return false;
  }
}

bool LiftController::ready() {
  if (status_.state == State::Fault) {
    raise(Notice::ClearFaultFirst);
    return false;
  }
  if (inMotion()) {
    raise(Notice::Busy);
    return false;
  }
  return true;
}

void LiftController::enter(State next) {
  status_.state = next;
  stateTime_ = 0.0f;
  settledTime_ = 0.0f;
  slowIntegral_ = 0.0f;
  watchTime_ = 0.0f;
  watchDirection_ = 0;
  pendingFloor_ = 0;
  pid_.reset();
  terms_ = Pid::Terms();
  if (next != State::Moving && next != State::Holding) status_.targetFloor = 0;
}

void LiftController::raise(Notice notice) {
  status_.notice = notice;
  ++status_.noticeSeq;
}

void LiftController::trip(Fault fault) {
  enter(State::Fault);
  status_.fault = fault;
}

void LiftController::settingsChanged() {
  updateGeometry();
  ++status_.settingsRev;
}

void LiftController::updateGeometry() {
  // The level 1 and level 3 switches each close kPressDepthMm before the cabin
  // is parked, so they are that much closer together than the parked positions.
  const float switchSpan = settings_.travelMm - 2.0f * kPressDepthMm;
  const bool usable = settings_.floorsLearned && settings_.topCounts > 0;
  const float oldScale = status_.countsPerMm;
  status_.countsPerMm =
      usable ? settings_.topCounts / switchSpan : kAssumedCountsPerMm;
  status_.floorMm[0] = 0.0f;
  status_.floorMm[1] =
      usable ? settings_.middleCounts / status_.countsPerMm + kPressDepthMm
             : 0.5f * settings_.travelMm;
  status_.floorMm[2] = settings_.travelMm;

  // Heights already on record are in the old scale. A move that starts before
  // the next tick must not see them.
  status_.velocity *= oldScale / status_.countsPerMm;
  updatePosition();
}

void LiftController::updatePosition() {
  status_.position =
      (inputs_.counts - zeroCounts_) / status_.countsPerMm + kPressDepthMm;
}

void LiftController::watchMotor(float duty, float threshold) {
  const int direction = duty >= threshold ? 1 : (duty <= -threshold ? -1 : 0);
  if (direction == 0 || direction != watchDirection_) {
    watchDirection_ = direction;
    watchTime_ = 0.0f;
    watchStart_ = status_.position;
    return;
  }
  watchTime_ += kControlDt;
  if (watchTime_ < kStallTimeS) return;

  const float progress = direction * (status_.position - watchStart_);
  if (progress < -kWrongWayMm) {
    trip(Fault::WrongDirection);
  } else if (progress < kStallProgressMm) {
    trip(Fault::MotorStalled);
  } else {
    watchTime_ = 0.0f;
    watchStart_ = status_.position;
  }
}

Sample LiftController::sample(uint32_t ms) const {
  const bool controlled =
      status_.state == State::Moving || status_.state == State::Holding ||
      status_.state == State::TuneApproach || status_.state == State::Tuning;
  const bool running =
      status_.state == State::Moving || status_.state == State::MotorTest;
  return Sample{ms,
                running ? status_.moveId : 0,
                controlled ? setpoint_ : status_.position,
                status_.position,
                status_.duty,
                terms_.p,
                terms_.i,
                terms_.d};
}

}  // namespace lift
