# Miniature Lift PID

A miniature lift with three floors. An ESP32 drives a geared DC motor and uses PID position control to stop the cabin at the floor selected by a push button. A limit switch at each floor confirms the cabin position, and a 16x2 LCD shows the lift status.

The firmware is built with PlatformIO (Arduino framework, board `esp32doit-devkit-v1`).

## Hardware

| Part | Role |
| --- | --- |
| DOIT ESP32 DevKit V1 (30-pin) | Controller |
| BTS7960 module (IBT-2) | Motor driver |
| JGA25-370 12 V gear motor with Hall encoder | Lift motor and position feedback |
| 3 push buttons | Level 1, 2 and 3 selection |
| 3 limit switches | Cabin detection at level 1, 2 and 3 |
| 16x2 I2C LCD, 3.3 V | Status display |

See the **[hardware specification](docs/hardware.md)** for the full parts list, pin map, wiring tables and power-on checklist. Read it before connecting power.

## Wiring overview

```mermaid
flowchart LR
    PSU["12 V supply"] --> FUSE["Fuse"] -->|"12 V to B+"| DRV["BTS7960 (IBT-2)"]
    REG["Regulated 5 V supply"] -->|"5 V to VIN"| ESP["ESP32 DevKit V1"]
    ESP -->|"3.3 V to VCC"| DRV
    ESP -->|"3.3 V"| LCD["LCD 16x2 I2C"]
    ESP -->|"3.3 V to encoder"| MOT["JGA25-370 motor<br/>+ encoder"]

    BTN["Buttons, level 1 / 2 / 3"] -->|"GPIO 14, 13, 19"| ESP
    LIM["Limit switches, level 1 / 2 / 3"] -->|"GPIO 25, 27, 26"| ESP
    ESP -->|"RPWM 18, LPWM 23, EN 2"| DRV
    DRV -->|"M+ / M-"| MOT
    MOT -->|"Encoder A / B<br/>GPIO 32, 33"| ESP
    ESP <-->|"SDA 21, SCL 22"| LCD
```

All grounds are connected together.

## Position sensing

The encoder gives the PID loop the cabin position between floors. The limit switches only report that the cabin is at a floor, so they do not replace the encoder. Level 1 also serves as the home position for resetting the encoder count after power-on.

## Known limitations

- **Homing needed after power-on.** The encoder only measures relative movement, so the cabin must first move down slowly to the level 1 switch.
- **Limit switches act through firmware only.** They do not cut motor power directly, so a firmware fault can still drive the cabin into the frame. Keep the 12 V supply within reach while tuning.
- **Broken limit switch wires are not detected.** The switches are wired normally open, so a broken wire looks the same as a cabin that has not arrived.
- **No pull-downs on the motor driver pins.** The control pins are not held LOW by hardware while the ESP32 starts, so the firmware must set them LOW first.
- **Gear ratio to be confirmed.** The motor is listed as 60 RPM or 1:30, and these may describe two different motors. The ratio does not change the wiring, but the firmware needs it to convert encoder counts into lift height.
