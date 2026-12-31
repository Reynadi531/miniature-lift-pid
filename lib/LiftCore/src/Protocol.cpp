#include "Protocol.h"

#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

namespace lift {

namespace {

const char* name(State state) {
  switch (state) {
    case State::Idle: return "idle";
    case State::Homing: return "homing";
    case State::Learning: return "learning";
    case State::Moving: return "moving";
    case State::Holding: return "holding";
    case State::TuneApproach: return "tuneApproach";
    case State::Tuning: return "tuning";
    case State::Jogging: return "jogging";
    case State::MotorTest: return "motorTest";
    case State::Fault: return "fault";
  }
  return "";
}

const char* name(Fault fault) {
  switch (fault) {
    case Fault::None: return "";
    case Fault::MotorStalled: return "motorStalled";
    case Fault::WrongDirection: return "wrongDirection";
    case Fault::BottomSwitchMissing: return "bottomSwitchMissing";
    case Fault::MiddleSwitchMissing: return "middleSwitchMissing";
    case Fault::TopSwitchMissing: return "topSwitchMissing";
    case Fault::PositionLost: return "positionLost";
    case Fault::Overtravel: return "overtravel";
  }
  return "";
}

const char* name(Notice notice) {
  switch (notice) {
    case Notice::None: return "";
    case Notice::LearnFirst: return "learnFirst";
    case Notice::HomeFirst: return "homeFirst";
    case Notice::Busy: return "busy";
    case Notice::ClearFaultFirst: return "clearFaultFirst";
    case Notice::HomeDone: return "homeDone";
    case Notice::LearnDone: return "learnDone";
    case Notice::MoveTimedOut: return "moveTimedOut";
    case Notice::TuneDone: return "tuneDone";
    case Notice::TuneNoOscillation: return "tuneNoOscillation";
    case Notice::TuneDrifted: return "tuneDrifted";
    case Notice::RelearnNeeded: return "relearnNeeded";
    case Notice::MotorTestDone: return "motorTestDone";
    case Notice::CabinStillOn: return "cabinStillOn";
    case Notice::DeadZoneNotFound: return "deadZoneNotFound";
  }
  return "";
}

const char* name(TuneRule rule) {
  switch (rule) {
    case TuneRule::TyreusLuyben: return "tyreusLuyben";
    case TuneRule::ZieglerNicholsPid: return "zieglerNicholsPid";
    case TuneRule::ZieglerNicholsPi: return "zieglerNicholsPi";
    case TuneRule::ZieglerNicholsP: return "zieglerNicholsP";
  }
  return "";
}

// As double, so ArduinoJson prints 149.1 and not 149.100006.
double rounded(float value, int decimals) {
  const double scale = pow(10.0, decimals);
  return round(value * scale) / scale;
}

int bits(const bool (&flags)[kFloorCount]) {
  int mask = 0;
  for (int i = 0; i < kFloorCount; ++i) mask |= flags[i] ? 1 << i : 0;
  return mask;
}

size_t finish(const JsonDocument& doc, char* out, size_t capacity) {
  if (measureJson(doc) + 1 > capacity) return 0;
  return serializeJson(doc, out, capacity);
}

bool readNumber(JsonVariantConst value, float& out) {
  if (!value.is<float>()) return false;
  out = value.as<float>();
  return isfinite(out);
}

}  // namespace

const char* parseCommand(const char* json, size_t length, Command& out) {
  JsonDocument doc;
  if (deserializeJson(doc, json, length)) return "Message is not valid JSON.";
  const char* cmd = doc["cmd"] | "";
  Command c;

  if (!strcmp(cmd, "goto")) {
    c.type = Command::Type::GoToFloor;
    c.floor = doc["floor"] | 0;
    if (c.floor < 1 || c.floor > kFloorCount) return "Level must be 1, 2 or 3.";
  } else if (!strcmp(cmd, "stop")) {
    c.type = Command::Type::Stop;
  } else if (!strcmp(cmd, "home")) {
    c.type = Command::Type::Home;
  } else if (!strcmp(cmd, "learn")) {
    c.type = Command::Type::LearnFloors;
  } else if (!strcmp(cmd, "clearFault")) {
    c.type = Command::Type::ClearFault;
  } else if (!strcmp(cmd, "tune")) {
    c.type = Command::Type::Tune;
    if (!readNumber(doc["duty"], c.value)) return "Test power is missing.";
  } else if (!strcmp(cmd, "jog")) {
    c.type = Command::Type::Jog;
    if (!readNumber(doc["duty"], c.value)) return "Motor power is missing.";
  } else if (!strcmp(cmd, "gains")) {
    c.type = Command::Type::SetGains;
    if (!readNumber(doc["kp"], c.gains.kp) ||
        !readNumber(doc["ki"], c.gains.ki) ||
        !readNumber(doc["kd"], c.gains.kd)) {
      return "Kp, Ki and Kd must all be numbers.";
    }
  } else if (!strcmp(cmd, "motion")) {
    c.type = Command::Type::SetMotion;
    const char* mode = doc["mode"] | "";
    if (!strcmp(mode, "smooth")) {
      c.mode = MoveMode::Smooth;
    } else if (!strcmp(mode, "step")) {
      c.mode = MoveMode::Step;
    } else {
      return "Target mode must be step or smooth.";
    }
    if (!readNumber(doc["speed"], c.speedMmS) ||
        !readNumber(doc["accel"], c.accelMmS2) ||
        !readNumber(doc["maxDuty"], c.maxDuty)) {
      return "Speed, acceleration and power limit must all be numbers.";
    }
  } else if (!strcmp(cmd, "travel")) {
    c.type = Command::Type::SetTravel;
    if (!readNumber(doc["mm"], c.value) || c.value < kTravelLimits.min ||
        c.value > kTravelLimits.max) {
      return "Travel must be between 50 and 2000 mm.";
    }
  } else if (!strcmp(cmd, "wiring")) {
    c.type = Command::Type::SetWiring;
    if (!doc["invertMotor"].is<bool>() || !doc["invertEncoder"].is<bool>()) {
      return "Motor and encoder direction are missing.";
    }
    c.invertMotor = doc["invertMotor"];
    c.invertEncoder = doc["invertEncoder"];
  } else if (!strcmp(cmd, "display")) {
    c.type = Command::Type::SetDisplay;
    if (!doc["upsideDown"].is<bool>() || !doc["backlight"].is<bool>()) {
      return "Display direction and backlight are missing.";
    }
    c.upsideDown = doc["upsideDown"];
    c.backlight = doc["backlight"];
  } else if (!strcmp(cmd, "motorTest") || !strcmp(cmd, "deadZone")) {
    const bool ramp = !strcmp(cmd, "deadZone");
    c.type = ramp ? Command::Type::FindDeadZone : Command::Type::TestMotor;
    if (!ramp && !readNumber(doc["duty"], c.value)) {
      return "Motor power is missing.";
    }
    // No default: a wrong guess would run the cabin into the frame.
    if (!doc["cabin"].is<bool>()) return "Say if the cabin is on the cable.";
    c.cabinOn = doc["cabin"];
  } else {
    return "Unknown command.";
  }

  out = c;
  return nullptr;
}

void apply(const Command& c, LiftController& lift) {
  switch (c.type) {
    case Command::Type::GoToFloor: lift.goToFloor(c.floor); break;
    case Command::Type::Stop: lift.stop(); break;
    case Command::Type::Home: lift.home(); break;
    case Command::Type::LearnFloors: lift.learnFloors(); break;
    case Command::Type::Tune: lift.startTune(c.value); break;
    case Command::Type::Jog: lift.jog(c.value); break;
    case Command::Type::ClearFault: lift.clearFault(); break;
    case Command::Type::SetGains: lift.setGains(c.gains); break;
    case Command::Type::SetMotion:
      lift.setMotion(c.mode, c.speedMmS, c.accelMmS2, c.maxDuty);
      break;
    case Command::Type::SetTravel: lift.setTravel(c.value); break;
    case Command::Type::SetWiring:
      lift.setWiring(c.invertMotor, c.invertEncoder);
      break;
    case Command::Type::SetDisplay:
      lift.setDisplay(c.upsideDown, c.backlight);
      break;
    case Command::Type::TestMotor: lift.testMotor(c.value, c.cabinOn); break;
    case Command::Type::FindDeadZone: lift.findDeadZone(c.cabinOn); break;
  }
}

size_t writeConfig(const Settings& s, const Status& status, char* out,
                   size_t capacity) {
  JsonDocument doc;
  doc["type"] = "config";
  doc["kp"] = rounded(s.gains.kp, 3);
  doc["ki"] = rounded(s.gains.ki, 3);
  doc["kd"] = rounded(s.gains.kd, 3);
  doc["mode"] = s.mode == MoveMode::Smooth ? "smooth" : "step";
  doc["speed"] = rounded(s.speedMmS, 1);
  doc["accel"] = rounded(s.accelMmS2, 1);
  doc["maxDuty"] = rounded(s.maxDuty, 0);
  doc["travel"] = rounded(s.travelMm, 1);
  doc["travelMeasured"] = s.travelMeasured;
  doc["learned"] = s.floorsLearned;
  doc["invertMotor"] = s.invertMotor;
  doc["invertEncoder"] = s.invertEncoder;
  doc["displayUpsideDown"] = s.displayUpsideDown;
  doc["displayBacklight"] = s.displayBacklight;
  doc["countsPerMm"] = rounded(status.countsPerMm, 2);
  JsonArray floors = doc["floors"].to<JsonArray>();
  for (float mm : status.floorMm) floors.add(rounded(mm, 1));
  return finish(doc, out, capacity);
}

size_t writeTune(const Status& status, char* out, size_t capacity) {
  const TuneResult& r = status.tune;
  JsonDocument doc;
  doc["type"] = "tune";
  doc["seq"] = status.tuneSeq;
  doc["ku"] = rounded(r.ku, 2);
  doc["tu"] = rounded(r.tu, 3);
  doc["amplitude"] = rounded(r.amplitude, 2);
  doc["bias"] = rounded(r.bias, 1);
  JsonArray rules = doc["rules"].to<JsonArray>();
  for (int i = 0; i < kTuneRuleCount; ++i) {
    const TuneRule rule = static_cast<TuneRule>(i);
    const Gains g = gainsFor(rule, r.ku, r.tu);
    JsonObject entry = rules.add<JsonObject>();
    entry["id"] = name(rule);
    entry["kp"] = rounded(g.kp, 2);
    entry["ki"] = rounded(g.ki, 2);
    entry["kd"] = rounded(g.kd, 3);
  }
  return finish(doc, out, capacity);
}

size_t writeLive(const Status& s, const Sample* samples, size_t count,
                 int lcdAddress, char* out, size_t capacity) {
  JsonDocument doc;
  doc["type"] = "live";
  doc["state"] = name(s.state);
  doc["fault"] = name(s.fault);
  doc["notice"] = name(s.notice);
  doc["noticeSeq"] = s.noticeSeq;
  doc["homed"] = s.homed;
  doc["target"] = s.targetFloor;
  doc["at"] = s.atFloor;
  doc["limits"] = bits(s.inputs.limit);
  doc["buttons"] = bits(s.inputs.button);
  doc["counts"] = s.counts;
  doc["pos"] = rounded(s.position, 1);
  doc["vel"] = rounded(s.velocity, 0);
  doc["duty"] = rounded(s.duty, 0);
  doc["tuneCycle"] = s.tuneCycle;
  doc["tuneCycles"] = RelayTuner::kCyclesNeeded;
  doc["lcd"] = lcdAddress;
  JsonObject move = doc["move"].to<JsonObject>();
  move["id"] = s.moveId;
  move["from"] = rounded(s.moveFrom, 2);
  move["to"] = rounded(s.moveTo, 2);
  move["openLoop"] = s.openLoop;
  JsonArray list = doc["samples"].to<JsonArray>();
  for (size_t i = 0; i < count; ++i) {
    const Sample& p = samples[i];
    JsonArray row = list.add<JsonArray>();
    row.add(p.ms);
    row.add(p.moveId);
    row.add(rounded(p.setpoint, 2));
    row.add(rounded(p.position, 2));
    row.add(rounded(p.duty, 1));
    row.add(rounded(p.p, 1));
    row.add(rounded(p.i, 1));
    row.add(rounded(p.d, 1));
  }
  return finish(doc, out, capacity);
}

size_t writeError(const char* message, char* out, size_t capacity) {
  JsonDocument doc;
  doc["type"] = "error";
  doc["message"] = message;
  return finish(doc, out, capacity);
}

}  // namespace lift
