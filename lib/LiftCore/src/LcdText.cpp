#include "LcdText.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace lift {

namespace {

const char* faultLine(Fault fault) {
  switch (fault) {
    case Fault::MotorStalled: return "Motor not moving";
    case Fault::WrongDirection: return "Wrong direction";
    case Fault::BottomSwitchMissing: return "No L1 switch";
    case Fault::MiddleSwitchMissing: return "No L2 switch";
    case Fault::TopSwitchMissing: return "No L3 switch";
    case Fault::PositionLost: return "Position lost";
    case Fault::Overtravel: return "Went past end";
    case Fault::None: break;
  }
  return "Fault";
}

}  // namespace

LcdText lcdText(const Status& s, const Settings& settings, const char* ssid,
                const char* address) {
  char top[40] = "";
  char bottom[40] = "";
  const int height = static_cast<int>(lroundf(s.position));
  const int duty = static_cast<int>(lroundf(s.duty));
  // A tilde marks heights that rest on the assumed travel, not a measured one.
  const char* about = settings.travelMeasured ? "" : "~";

  switch (s.state) {
    case State::Idle:
      if (!settings.floorsLearned) {
        snprintf(top, sizeof top, "WiFi: %s", ssid);
        snprintf(bottom, sizeof bottom, "%s", address);
      } else if (!s.homed) {
        snprintf(top, sizeof top, "Press a button");
        snprintf(bottom, sizeof bottom, "to find level 1");
      } else {
        if (s.atFloor) {
          snprintf(top, sizeof top, "Level %d", s.atFloor);
        } else {
          snprintf(top, sizeof top, "Between levels");
        }
        snprintf(bottom, sizeof bottom, "%s%d mm", about, height);
      }
      break;
    case State::Homing:
      snprintf(top, sizeof top, "Finding level 1");
      if (s.targetFloor) {
        snprintf(bottom, sizeof bottom, "then level %d", s.targetFloor);
      }
      break;
    case State::Learning:
      snprintf(top, sizeof top, "Learning levels");
      snprintf(bottom, sizeof bottom, "Any button=stop");
      break;
    case State::Moving:
      snprintf(top, sizeof top, "Going to level %d", s.targetFloor);
      snprintf(bottom, sizeof bottom, "%s%d mm %+d%%", about, height, duty);
      break;
    case State::Holding:
      snprintf(top, sizeof top, "At level %d", s.targetFloor);
      snprintf(bottom, sizeof bottom, "%s%d mm e%+.1f", about, height,
               static_cast<double>(s.moveTo - s.position));
      break;
    case State::TuneApproach:
    case State::Tuning:
      snprintf(top, sizeof top, "Auto-tune %d/%d", s.tuneCycle,
               RelayTuner::kCyclesNeeded);
      snprintf(bottom, sizeof bottom, "Any button=stop");
      break;
    case State::Jogging:
      snprintf(top, sizeof top, "Motor test %+d%%", duty);
      snprintf(bottom, sizeof bottom, "count %ld", static_cast<long>(s.counts));
      break;
    case State::MotorTest:
      snprintf(top, sizeof top, "Motor test %+d%%", duty);
      snprintf(bottom, sizeof bottom, "Any button=stop");
      break;
    case State::Fault:
      snprintf(top, sizeof top, "%s", faultLine(s.fault));
      snprintf(bottom, sizeof bottom, "Any button=reset");
      break;
  }

  LcdText text;
  snprintf(text.line[0], sizeof text.line[0], "%-16.16s", top);
  snprintf(text.line[1], sizeof text.line[1], "%-16.16s", bottom);
  return text;
}

}  // namespace lift
