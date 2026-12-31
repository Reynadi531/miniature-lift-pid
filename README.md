# Miniature Lift PID

A miniature lift with three floors. An ESP32 drives a geared DC motor and uses PID position control to stop the cabin at the floor selected by a push button. A limit switch at each floor confirms the cabin position, and a 16x2 LCD shows the lift status.

The lift opens its own Wi-Fi hotspot with a control page. The page draws the cabin height against its target, shows what the P, I and D terms each add, lets you change the gains while the lift runs, and can tune them automatically.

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

## Build and flash

Install [PlatformIO](https://platformio.org/), then run in this folder:

```sh
pio run -t upload      # build and flash
pio device monitor     # serial log, 115200 baud
pio test -e native     # test the control logic on this computer, no ESP32 needed
```

The page is part of the firmware, so one upload installs everything. Keep the cabin clear of the frame while flashing, because the motor driver pins are not held LOW at that moment.

### Ready-made firmware

GitHub Actions tests and builds the firmware on every push to `main` and every pull request. To flash it without PlatformIO, use [Espressif's web flasher](https://espressif.github.io/esptool-js/) or `esptool`, and follow the **[flashing guide](docs/flashing.md)**.

- **Latest build:** open a run on the [Actions page](https://github.com/Reynadi531/miniature-lift-pid/actions/workflows/firmware.yml) and download its artifact. This needs a GitHub login.
- **Releases:** pushing a tag that starts with `v` also publishes the files on the [Releases page](https://github.com/Reynadi531/miniature-lift-pid/releases).

```sh
git tag v1.0.0
git push origin v1.0.0
```

## First run

1. Join the Wi-Fi network **MiniLift**, password `minilift`. It has no internet access, so choose to stay connected if your phone asks.
2. Open **http://192.168.4.1**. A new lift opens on the Set-up page.
3. Press every switch and button by hand until each one shows "Works". If the LCD is mounted upside down, tick **Display mounted upside down**.
4. Take the cabin off the cable and hold **Hold to run up** for a moment. Answer which way it went, and the page corrects the motor and encoder directions.
5. Put the cabin back and press **Learn the levels**. The cabin moves slowly to level 1, then up to level 3, and measures where each switch closes.
6. Measure the real distance the cabin travels from level 1 to level 3 and enter it. Until then the lift assumes 300 mm and marks heights as estimates.
7. Call any level, then use **Auto-tune** on the Run page.

Settings are kept after power-off. Change the network name and password in [`include/Config.h`](include/Config.h).

> **Anyone with the hotspot password can move the lift.** Change it before showing the lift in public.

## Showing how PID behaves

- **Step or Smooth.** Step makes the target jump to the new level, which shows the classic step response. Smooth moves the target at a set speed and acceleration, like a real lift.
- **Switch the I or D term off** to see what each one does. With P alone the cabin can stop short of the level.
- **Compare moves** keeps the last 8 calls with rise time, overshoot, settling time and final error, and overlays up to 3 of them. Each can be saved as CSV, with height, speed, error and the P, I and D terms over time.
- **Auto-tune** swings the cabin a few millimetres between two levels, measures the ultimate gain and period (relay method), and offers four sets of gains. Tyreus-Luyben overshoots least. Run it again after changing the cabin weight, the cable or the travel, because the gains are per millimetre.
- **Keys** 1, 2 and 3 call a level. Esc stops the lift.

## Data for the report

The **Report** page collects the measurements for the lab report and saves each table as CSV, with the same columns and headings. Values stay in the browser that recorded them, so use one device for all measurements.

| CSV | Where the values come from |
| --- | --- |
| Table 3.2, transient response | A move chosen in the **Report** column of **Compare moves** on the Run page |
| Table 3.3, motor against duty cycle, and dead zone | **Motor test**, once each for no cabin, 0 g and 100 g. Voltage and current are typed in |
| Table 3.4, K and time constant | The 0 g runs of the motor test at 40, 60 and 80% |
| Table 3.5, closed-loop step | A move between levels, chosen the same way. VL53L0X and ruler heights are typed in |
| Graph 3.3, speed and error over time | One move without load and one with load, chosen the same way |

1. Enter the real travel first (Set-up, step 4). Every value in mm depends on it.
2. Run the motor test before tuning. It runs the motor without the PID, always upwards. With the cabin on the cable it starts from level 1 and stops below level 3. For **No cabin**, take the cable off the drum too.
3. Check **Encoder counts per drum turn**. It scales every rpm. The page shows the drum diameter that follows from it, which you can compare with the real drum.
4. Set **Load in the cabin** before a call, so the move is recorded with its load. Use the Step target for Tables 3.2 and 3.5.
5. If Excel uses a decimal comma, choose **1,5** under **Numbers in CSV**.

How the values are defined:

- **Td, Tr, Tp, Ts:** time to 50% of the distance, from 10% to 90%, to the highest point of the overshoot, and until the cabin stays within 2%. A dash means it did not happen.
- **SSE:** target minus height at the end of the move. **OS:** how far the cabin went past the target.
- **Time response** in Table 3.5 is Ts.
- **Dead zone:** power rises by 5% per second, and the value is the power at which the drum starts to turn.

## Code layout

| Path | Contents |
| --- | --- |
| `lib/LiftCore/` | PID, motion profile, auto-tune, lift states, faults and messages. No hardware code, so it runs in the tests |
| `src/` | ESP32 side: motor, sensors, 100 Hz control task, display, saved settings, hotspot and web server |
| `web/` | The control page, built into the firmware. No internet needed |
| `test/` | Tests of `LiftCore` against a simulated lift |
| `include/Config.h` | Pins, Wi-Fi name and password |

The page uses the Barlow typeface, under the [SIL Open Font License](web/barlow-LICENSE.txt).

## Position sensing

The encoder gives the PID loop the cabin position between floors. The limit switches only report that the cabin is at a floor, so they do not replace the encoder. Level 1 also serves as the home position for resetting the encoder count after power-on.

The learning run counts encoder pulses between the switches, so the firmware does not need the gear ratio or the drum diameter.

## Known limitations

- **Not yet tried on the real lift.** The control logic and the page were tested against a simulated lift. The default gains are a starting point, so run Auto-tune.
- **No current or distance sensor.** Motor current and VL53L0X heights are typed in on the Report page, and current over time cannot be saved.
- **Homing needed after power-on.** The encoder only measures relative movement, so the first call moves the cabin down slowly to the level 1 switch before going to its level.
- **Limit switches act through firmware only.** They do not cut motor power directly, so a firmware fault can still drive the cabin into the frame. Keep the 12 V supply within reach while tuning.
- **Broken limit switch wires are not detected at once.** The switches are wired normally open, so a broken wire looks the same as a cabin that has not arrived. The lift stops with a fault when the motor stalls or the cabin runs too far. Test the switches on the Set-up page before each session.
- **No pull-downs on the motor driver pins.** The control pins are not held LOW by hardware while the ESP32 starts, so the firmware sets them LOW first.
- **Motor speed to be confirmed.** The motor is listed as 60 RPM or 1:30, and these may describe two different motors. The firmware works with either, but the top speed and the best gains differ.
