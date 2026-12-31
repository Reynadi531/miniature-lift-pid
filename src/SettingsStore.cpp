#include "SettingsStore.h"

#include <Preferences.h>

namespace {
constexpr char kNamespace[] = "lift";

bool atRest(lift::State state) {
  return state == lift::State::Idle || state == lift::State::Holding ||
         state == lift::State::Fault;
}
}  // namespace

lift::Settings SettingsStore::load() {
  lift::Settings s;
  Preferences p;
  if (!p.begin(kNamespace, true)) return s;  // nothing saved yet
  s.gains.kp = lift::kKpLimits.clamp(p.getFloat("kp", s.gains.kp));
  s.gains.ki = lift::kKiLimits.clamp(p.getFloat("ki", s.gains.ki));
  s.gains.kd = lift::kKdLimits.clamp(p.getFloat("kd", s.gains.kd));
  s.mode = p.getBool("smooth", false) ? lift::MoveMode::Smooth
                                      : lift::MoveMode::Step;
  s.speedMmS = lift::kSpeedLimits.clamp(p.getFloat("speed", s.speedMmS));
  s.accelMmS2 = lift::kAccelLimits.clamp(p.getFloat("accel", s.accelMmS2));
  s.maxDuty = lift::kMaxDutyLimits.clamp(p.getFloat("maxDuty", s.maxDuty));
  s.travelMm = lift::kTravelLimits.clamp(p.getFloat("travel", s.travelMm));
  s.travelMeasured = p.getBool("measured", s.travelMeasured);
  s.floorsLearned = p.getBool("learned", s.floorsLearned);
  s.middleCounts = p.getInt("middle", s.middleCounts);
  s.topCounts = p.getInt("top", s.topCounts);
  s.invertMotor = p.getBool("invMotor", s.invertMotor);
  s.invertEncoder = p.getBool("invEncoder", s.invertEncoder);
  s.displayUpsideDown = p.getBool("lcdTurned", s.displayUpsideDown);
  s.displayBacklight = p.getBool("lcdLight", s.displayBacklight);
  p.end();
  return s;
}

void SettingsStore::poll(const lift::Settings& s, const lift::Status& status) {
  if (status.settingsRev == savedRev_ || !atRest(status.state)) return;
  Preferences p;
  if (!p.begin(kNamespace, false)) return;
  p.putFloat("kp", s.gains.kp);
  p.putFloat("ki", s.gains.ki);
  p.putFloat("kd", s.gains.kd);
  p.putBool("smooth", s.mode == lift::MoveMode::Smooth);
  p.putFloat("speed", s.speedMmS);
  p.putFloat("accel", s.accelMmS2);
  p.putFloat("maxDuty", s.maxDuty);
  p.putFloat("travel", s.travelMm);
  p.putBool("measured", s.travelMeasured);
  p.putBool("learned", s.floorsLearned);
  p.putInt("middle", s.middleCounts);
  p.putInt("top", s.topCounts);
  p.putBool("invMotor", s.invertMotor);
  p.putBool("invEncoder", s.invertEncoder);
  p.putBool("lcdTurned", s.displayUpsideDown);
  p.putBool("lcdLight", s.displayBacklight);
  p.end();
  savedRev_ = status.settingsRev;
}
