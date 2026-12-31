#pragma once

#include <stddef.h>

#include "LiftController.h"

// JSON messages exchanged with the web page over the WebSocket.
namespace lift {

struct Command {
  enum class Type : uint8_t {
    GoToFloor,
    Stop,
    Home,
    LearnFloors,
    Tune,
    Jog,
    ClearFault,
    SetGains,
    SetMotion,
    SetTravel,
    SetWiring,
    SetDisplay,
    TestMotor,
    FindDeadZone,
  };

  Type type = Type::Stop;
  int floor = 0;
  // Duty for Tune, Jog and TestMotor, millimetres for SetTravel.
  float value = 0.0f;
  Gains gains{0.0f, 0.0f, 0.0f};
  MoveMode mode = MoveMode::Step;
  float speedMmS = 0.0f;
  float accelMmS2 = 0.0f;
  float maxDuty = 0.0f;
  bool invertMotor = false;
  bool invertEncoder = false;
  bool upsideDown = false;
  bool backlight = true;
  bool cabinOn = true;
};

// Returns nullptr on success, or a sentence explaining what was wrong.
const char* parseCommand(const char* json, size_t length, Command& out);

void apply(const Command& command, LiftController& lift);

// Each writer returns the length written, or 0 if the buffer was too small.
size_t writeConfig(const Settings& settings, const Status& status, char* out,
                   size_t capacity);
size_t writeTune(const Status& status, char* out, size_t capacity);
size_t writeLive(const Status& status, const Sample* samples, size_t count,
                 int lcdAddress, char* out, size_t capacity);
size_t writeError(const char* message, char* out, size_t capacity);

}  // namespace lift
