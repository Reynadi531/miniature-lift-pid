#include <Arduino.h>

#include "Config.h"
#include "ControlLoop.h"
#include "Display.h"
#include "MotorDriver.h"
#include "SettingsStore.h"
#include "WebPanel.h"

static MotorDriver motor;
static SettingsStore store;
static ControlLoop control(motor);
static Display display;
static WebPanel panel(control);

void setup() {
  motor.begin();  // must stay first, see docs/hardware.md

  Serial.begin(115200);
  control.begin(store.load());
  display.begin();
  panel.begin();
  Serial.printf("\nWi-Fi: %s  password: %s  page: http://192.168.4.1\n",
                config::kWifiName, config::kWifiPassword);
}

// Everything here may be slow. The motor is handled in ControlLoop's own task.
void loop() {
  const ControlLoop::Snapshot now = control.snapshot();
  store.poll(now.settings, now.status);
  display.poll(now.status, now.settings);
  panel.poll(now, display.address());
  delay(5);
}
