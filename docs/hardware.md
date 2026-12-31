# Hardware specification

Parts, pin assignments and wiring for the miniature lift. For a project overview, see the [README](../README.md).

This follows the revised ESP32 wiring reference (3 buttons + IBT-2), with two differences: the BTS7960 `VCC` runs from 3.3 V instead of 5 V, and no pull-down resistors are fitted on GPIO 2, 18 and 23.

"U3 pin" is the pin number on the schematic symbol of the ESP32 DevKit V1 (30-pin). The board itself is labelled by GPIO, for example `D18` for GPIO 18.

## Components

| Qty | Ref | Part | Specification |
| --- | --- | --- | --- |
| 1 | U3 | DOIT ESP32 DevKit V1 | 30-pin version, 5 V into `VIN`, 3.3 V logic |
| 1 | - | BTS7960 module (IBT-2) | 3.3 V logic supply, 12 V motor supply |
| 1 | J1 | JGA25-370 gear motor with Hall encoder | 12 V motor, encoder powered from 3.3 V, 6 wires |
| 1 | J3 | 16x2 I2C LCD | Must run from 3.3 V, with onboard I2C pull-ups to 3.3 V |
| 3 | J5, J6, J7 | Limit switch with roller lever | Normally open (`NO`) contact used |
| 3 | Button_1 to Button_3 | Momentary push button | Normally open |
| 1 | - | 12 V DC supply | 3 A or more, and above the motor stall current |
| 1 | - | Regulated 5 V supply | 1 A or more, for example a 12 V to 5 V buck converter |
| 1 | - | Fuse on the 12 V motor line | Sized for the supply and the motor stall current |

> **Check the motor before wiring.** The PID loop needs the encoder. A JGA25-370 with only two wires has no position feedback and cannot be used here.

## ESP32 pin map

| GPIO | U3 pin | Signal | Connects to | Direction | Notes |
| --- | --- | --- | --- | --- | --- |
| 18 | 9 | `RPWM` | BTS7960 `RPWM` | Output | PWM, one direction (up) |
| 23 | 15 | `LPWM` | BTS7960 `LPWM` | Output | PWM, other direction (down) |
| 2 | 4 | `MOTOR_EN` | BTS7960 `R_EN` and `L_EN` | Output | HIGH = driver enabled |
| 32 | 21 | `ENC_A` | Encoder channel A | Input | |
| 33 | 22 | `ENC_B` | Encoder channel B | Input | |
| 14 | 26 | `BTN_1` | Button, level 1 | Input | `INPUT_PULLUP`, pressed = LOW |
| 13 | 28 | `BTN_2` | Button, level 2 | Input | `INPUT_PULLUP`, pressed = LOW |
| 19 | 10 | `BTN_3` | Button, level 3 | Input | `INPUT_PULLUP`, pressed = LOW |
| 25 | 23 | `LIMIT_BOTTOM` | Limit switch, level 1 | Input | `INPUT_PULLUP`, cabin present = LOW |
| 27 | 25 | `LIMIT_MIDDLE` | Limit switch, level 2 | Input | `INPUT_PULLUP`, cabin present = LOW |
| 26 | 24 | `LIMIT_TOP` | Limit switch, level 3 | Input | `INPUT_PULLUP`, cabin present = LOW |
| 21 | 11 | `I2C_SDA` | LCD `SDA` | I2C | 3.3 V only |
| 22 | 14 | `I2C_SCL` | LCD `SCL` | I2C | 3.3 V only |

The limit switch GPIOs do not follow floor order: 26 is the **top** switch and 27 is the **middle** one.

GPIO 2 needs extra care:

- It is a boot strapping pin and must not be pulled HIGH during flashing. If uploads fail, disconnect the wire to `R_EN` / `L_EN` and try again.
- It also drives the onboard LED on most DevKit V1 boards. Do not run a blink sketch or use `LED_BUILTIN` with the driver connected, because it enables the motor driver.

## Power

| Rail | Connects to | U3 pin |
| --- | --- | --- |
| +12 V | BTS7960 `B+` (`VM+`), through the fuse | Not connected |
| +5 V | ESP32 `VIN` | 30 |
| +3.3 V | ESP32 `3V3` to BTS7960 `VCC`, encoder `VCC` and LCD `VCC` | 1 |
| GND | All grounds: both supplies, ESP32, BTS7960, encoder, LCD, buttons, limit switches | 2 and 29 |

Motor current flows only between the 12 V supply, the driver and the motor, never through the ESP32.

## BTS7960 motor driver (IBT-2)

| Pin | Label | Connects to |
| --- | --- | --- |
| 1 | `RPWM` | GPIO 18 |
| 2 | `LPWM` | GPIO 23 |
| 3 | `R_EN` | GPIO 2 |
| 4 | `L_EN` | GPIO 2 (shared with `R_EN`) |
| 5 | `R_IS` | Not connected |
| 6 | `L_IS` | Not connected |
| 7 | `VCC` | ESP32 `3V3` |
| 8 | `GND` | Common GND |
| 9 | `M-` | Motor, J1 pin 2 |
| 10 | `M+` | Motor, J1 pin 1 |
| 11 | `B+` (`VM+`) | Fused +12 V |
| 12 | `B-` (`VM-`) | 12 V supply negative, common GND |

Pin numbers can differ between modules, so follow the labels printed on yours.

`VCC` only powers the logic side of the module. Running it at 3.3 V matches its input thresholds to the ESP32 outputs, so the control signals connect directly. Do not move `VCC` to 5 V: a 74HC244 input buffer at 5 V may need about 3.5 V to read HIGH, which the ESP32 cannot supply.

No external pull-downs are fitted on the control pins, so GPIO 18 and 23 are not held at a fixed level until the firmware configures them. Set all three control pins LOW as the first step in `setup()`, and keep the cabin clear of the frame during power-on, reset and flashing.

Driving rules for the firmware:

1. At startup, set GPIO 2, 18 and 23 LOW before anything else.
2. While GPIO 2 is HIGH, apply PWM to only one of GPIO 18 or 23.
3. Stop the motor before reversing direction.
4. Set GPIO 2 LOW to disable the motor drive.

## Motor and encoder (J1)

| J1 pin | Signal | Connects to |
| --- | --- | --- |
| 1 | `M+` | BTS7960 `M+` |
| 2 | `M-` | BTS7960 `M-` |
| 3 | `ENC_A` | GPIO 32 |
| 4 | `ENC_B` | GPIO 33 |
| 5 | `+3V3` | ESP32 `3V3` (encoder `VCC`) |
| 6 | `GND` | Common GND (encoder `GND`) |

- The motor wires go only to the driver outputs. Neither one connects to 12 V or GND directly.
- Power the encoder from 3.3 V, not 5 V, so its signals stay safe for the ESP32.
- Wire colors differ between sellers. Follow the labels on the encoder board or the seller's diagram, because 12 V on an encoder wire can destroy the encoder.

## LCD (J3)

| J3 pin | Signal | Connects to |
| --- | --- | --- |
| 1 | `GND` | Common GND |
| 2 | `+3V3` | ESP32 `3V3` |
| 3 | `SDA` | GPIO 21 |
| 4 | `SCL` | GPIO 22 |

The LCD connects directly to the ESP32, so it must run from 3.3 V and have onboard I2C pull-ups to 3.3 V. No external I2C resistors are used. Never pull SDA or SCL up to 5 V. Many 16x2 modules are made for 5 V and show little or no contrast at 3.3 V, so check the rating before buying.

With a PCF8574 backpack, the I2C address is usually `0x27` or `0x3F`. If the backlight is on but no text appears, adjust the contrast potentiometer on the backpack.

The LCD may be mounted upside down. Tick **Display mounted upside down** on the Set-up page to turn the text. The LCD has no command for this and holds only 8 custom characters, so the firmware turns the letters itself. Screens that need more than 8 are shown in capitals, and a few characters may look slightly different.

**Display backlight on**, on the same page, switches the backlight through the backpack. This needs the backpack's backlight jumper in place. Contrast cannot be set from the page, because it comes from the potentiometer and not from the ESP32.

## Limit switches (J5, J6, J7)

| Connector | Level | `NO` (signal) | `COM` | `NC` |
| --- | --- | --- | --- | --- |
| J5 | 1 (bottom) | GPIO 25 | GND | Not connected |
| J7 | 2 (middle) | GPIO 27 | GND | Not connected |
| J6 | 3 (top) | GPIO 26 | GND | Not connected |

| Switch state | GPIO reads |
| --- | --- |
| Cabin not at this level | HIGH |
| Cabin at this level | LOW |
| Wire broken or unplugged | HIGH |

> **A broken wire is not detected.** It reads the same as "cabin not at this level", so the firmware would miss the end of travel. Test every switch by hand before each session, and have the firmware stop the motor if a move takes too long.

Mounting:

- Place the bottom and top switches so they trigger before the cabin reaches the frame, with some room left for it to slow down.
- The cabin must pass the middle switch in both directions. Mount the switch beside the cabin path and let the roller ride over a small cam or tab on the cabin.
- Route the switch wires away from the motor wires to reduce false triggers.

## Push buttons

| Button | Level | Signal side | Other side |
| --- | --- | --- | --- |
| Button_1 | 1 | GPIO 14 | GND |
| Button_2 | 2 | GPIO 13 | GND |
| Button_3 | 3 | GPIO 19 | GND |

On a four-leg tactile button, check which legs are paired. Two diagonally opposite legs are normally a safe choice.

The buttons and limit switches use the ESP32 internal pull-ups, so they need no external resistors.

## Before powering on

1. Set the 5 V supply to 5.0 V with a multimeter **before** connecting the ESP32.
2. Check that there is no short between 12 V and GND, 5 V and GND, or 3.3 V and GND.
3. Confirm that all grounds are connected together.
4. Confirm that the BTS7960 `VCC` is on the ESP32 `3V3` pin, not on 5 V.
5. Disconnect the 5 V supply from `VIN` while the ESP32 is powered over USB, unless your board is known to isolate the two supplies.
6. Press each limit switch by hand and confirm that its GPIO changes from HIGH to LOW.
7. With the cabin detached, reset the ESP32 a few times and confirm that the motor stays still.
8. Run the first motor test with the cabin still detached. If the motor turns the wrong way, swap `M+` and `M-`. If the encoder count then decreases while moving up, swap encoder A and B.
