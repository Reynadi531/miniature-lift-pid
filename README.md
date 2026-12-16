# Miniature Lift PID

A miniature lift with three floors. An ESP32 drives a geared DC motor and uses PID position control to stop the cabin at the floor selected by a push button. A limit switch at each floor confirms the cabin position, and a 16x2 LCD shows the lift status.

The firmware is built with PlatformIO (Arduino framework, board `esp32doit-devkit-v1`).

## Components

| Qty | Part | Role |
| --- | --- | --- |
| 1 | ESP32 DevKit V1 | Controller |
| 1 | BTS7960 module (IBT-2) | Motor driver |
| 1 | JGA25-370 12 V gear motor **with Hall encoder** (6 wires) | Lift motor and position feedback |
| 3 | Momentary push button, normally open | Level 1, 2 and 3 selection |
| 3 | Limit switch with roller lever (COM / NO / NC) | Cabin detection at level 1, 2 and 3 |
| 1 | 16x2 LCD with I2C backpack (PCF8574) | Status display |
| 1 | 12 V DC supply, 3 A or more | Motor power |
| 1 | 12 V to 5 V buck converter, 1 A or more | ESP32 and LCD power |
| 1 | Bidirectional I2C level shifter (BSS138 type) | 5 V LCD to 3.3 V ESP32 |
| 1 | 10 kΩ resistor | Keeps the motor driver disabled during boot |
| 1 | Fuse, about 3 A | Protects the 12 V motor line |

> **Check the motor before wiring.** The PID loop needs the encoder. A JGA25-370 with only two wires has no position feedback and cannot be used with this wiring.

## Wiring overview

```mermaid
flowchart LR
    PSU["12 V supply"] --> FUSE["Fuse"] --> DRV["BTS7960"]
    PSU --> BUCK["Buck converter<br/>12 V to 5 V"]
    BUCK -->|"5 V to VIN"| ESP["ESP32 DevKit V1"]
    BUCK -->|5 V| LCD["LCD 16x2 + I2C backpack"]

    BTN["Buttons, level 1 / 2 / 3"] -->|"GPIO 18, 19, 23"| ESP
    LIM["Limit switches, level 1 / 2 / 3"] -->|"GPIO 13, 16, 17"| ESP
    ESP -->|"GPIO 25, 26, 27"| DRV
    DRV -->|"M+ / M-"| MOT["JGA25-370 motor"]
    MOT -->|"Encoder A / B<br/>GPIO 32, 33"| ESP
    ESP <-->|"GPIO 21, 22"| LS["Level shifter"]
    LS <--> LCD
```

All grounds are connected together: 12 V supply, buck converter, ESP32, BTS7960, encoder, LCD, level shifter, buttons and limit switches.

## ESP32 pin map

| GPIO | Connects to | Direction | Notes |
| --- | --- | --- | --- |
| 25 | BTS7960 `RPWM` | Output | PWM, one direction (up) |
| 26 | BTS7960 `LPWM` | Output | PWM, other direction (down) |
| 27 | BTS7960 `R_EN` and `L_EN` | Output | Both enables tied together, 10 kΩ pull-down to GND |
| 32 | Encoder channel A | Input | |
| 33 | Encoder channel B | Input | |
| 18 | Button, level 1 | Input | `INPUT_PULLUP`, pressed = LOW |
| 19 | Button, level 2 | Input | `INPUT_PULLUP`, pressed = LOW |
| 23 | Button, level 3 | Input | `INPUT_PULLUP`, pressed = LOW |
| 13 | Limit switch, level 1 (bottom) | Input | `INPUT_PULLUP`, cabin present = HIGH |
| 16 | Limit switch, level 2 (middle) | Input | `INPUT_PULLUP`, cabin present = HIGH |
| 17 | Limit switch, level 3 (top) | Input | `INPUT_PULLUP`, cabin present = HIGH |
| 21 | LCD `SDA` | I2C | Through the level shifter |
| 22 | LCD `SCL` | I2C | Through the level shifter |

None of these are boot strapping pins, so a held button, pressed limit switch or connected module does not affect startup or flashing.

## Connections by module

### Power

| From | To |
| --- | --- |
| 12 V supply + | Fuse, then BTS7960 `B+` |
| 12 V supply + | Buck converter `IN+` |
| 12 V supply - | BTS7960 `B-` and buck converter `IN-` |
| Buck converter `OUT+` (5 V) | ESP32 `VIN`, LCD `VCC`, level shifter `HV` |
| Buck converter `OUT-` | Common GND |
| ESP32 `3V3` | BTS7960 `VCC`, encoder `VCC`, level shifter `LV` |

### BTS7960 motor driver

| BTS7960 pin | Connects to |
| --- | --- |
| `RPWM` | GPIO 25 |
| `LPWM` | GPIO 26 |
| `R_EN`, `L_EN` | GPIO 27, with 10 kΩ to GND |
| `R_IS`, `L_IS` | Not connected |
| `VCC` | ESP32 `3V3` |
| `GND` | Common GND |
| `B+`, `B-` | Fused 12 V, supply GND |
| `M+`, `M-` | Motor wires |

`VCC` only powers the logic buffer on the module. Running it at 3.3 V matches its input thresholds to the ESP32 outputs.

### JGA25-370 motor and encoder

| Motor wire | Connects to |
| --- | --- |
| Motor + | BTS7960 `M+` |
| Motor - | BTS7960 `M-` |
| Encoder `VCC` | ESP32 `3V3` |
| Encoder `GND` | Common GND |
| Encoder A (`C1`) | GPIO 32 |
| Encoder B (`C2`) | GPIO 33 |

Wire colors differ between sellers. Follow the labels printed on the encoder board or the seller's diagram, because 12 V on an encoder wire will destroy the encoder.

Power the encoder from 3.3 V, not 5 V, so that its signals stay safe for the ESP32.

### Buttons

Each button connects its GPIO to GND. The ESP32 internal pull-ups are used, so no external resistors are needed.

| Button | One side | Other side |
| --- | --- | --- |
| Level 1 | GPIO 18 | GND |
| Level 2 | GPIO 19 | GND |
| Level 3 | GPIO 23 | GND |

On a four-leg tactile button, use two diagonally opposite legs.

### Limit switches

Each switch is wired between its GPIO and GND through the normally closed (`NC`) contact. The internal pull-ups are used, so no external resistors are needed.

| Limit switch | `COM` | `NC` | `NO` |
| --- | --- | --- | --- |
| Level 1 (bottom) | GND | GPIO 13 | Not connected |
| Level 2 (middle) | GND | GPIO 16 | Not connected |
| Level 3 (top) | GND | GPIO 17 | Not connected |

| Switch state | GPIO reads |
| --- | --- |
| Cabin not at this level | LOW |
| Cabin at this level | HIGH |
| Wire broken or unplugged | HIGH |

With `NC` wiring, a broken wire reads the same as a pressed switch, so the firmware can stop the motor instead of missing the end of travel.

Mounting:

- Place the level 1 and level 3 switches so they trigger before the cabin reaches the frame, with some room left for it to slow down.
- The cabin must be able to pass the level 2 switch in both directions, so mount it beside the cabin path and let the roller ride over a small cam or tab on the cabin.
- Route the switch wires away from the motor wires to reduce false triggers.

The limit switches do not replace the encoder. They only report that the cabin is at a floor, while the PID loop needs the position between floors as well. Level 1 also serves as the home position for resetting the encoder count after power-on.

### LCD 16x2 with I2C backpack

| LCD pin | Level shifter | ESP32 |
| --- | --- | --- |
| `SDA` | `HV1` / `LV1` | GPIO 21 |
| `SCL` | `HV2` / `LV2` | GPIO 22 |
| `VCC` | `HV` | None, use 5 V from the buck converter |
| `GND` | `GND` | `GND` |

The backpack pulls SDA and SCL up to its own `VCC`. With the LCD at 5 V, a direct connection would put 5 V on ESP32 pins that are rated for 3.3 V, so the level shifter is required.

The I2C address is usually `0x27` or `0x3F`. If the backlight is on but no text appears, adjust the contrast potentiometer on the backpack.

## Before powering on

1. Set the buck converter to 5.0 V with a multimeter **before** connecting the ESP32.
2. Check that there is no short between 12 V and GND, 5 V and GND, or 3.3 V and GND.
3. Confirm that all grounds are connected together.
4. Disconnect the buck converter from `VIN` while the ESP32 is powered over USB, unless your board is known to isolate the two supplies.
5. Press each limit switch by hand and confirm that its GPIO changes from LOW to HIGH.
6. Run the first motor test with the cabin detached. If the motor turns the wrong way, swap `M+` and `M-`. If the encoder count then decreases while moving up, swap encoder A and B.

## Known limitations

- **Homing needed after power-on.** The encoder only measures relative movement, so the cabin must first move down slowly to the level 1 switch.
- **Limit switches act through firmware only.** They do not cut motor power directly, so a firmware fault can still drive the cabin into the frame. Keep the 12 V supply within reach while tuning.
- **Gear ratio to be confirmed.** The motor is listed as 60 RPM or 1:30, and these may describe two different motors. The ratio does not change the wiring, but the firmware needs it to convert encoder counts into lift height.
