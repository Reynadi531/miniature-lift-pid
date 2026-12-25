# Flash the ready-made firmware

For the DOIT ESP32 DevKit V1. You do not need PlatformIO or the source code.

**Keep the cabin clear of the frame while flashing.** The motor driver pins are not held LOW at that moment.

## Choose a file

| You want to | File | Address | Saved settings |
| --- | --- | --- | --- |
| Set up a new ESP32, or start over | `firmware-full.bin` | `0x0` | Erased |
| Update a lift that already runs this firmware | `firmware.bin` | `0x10000` | Kept |

The saved settings are the gains, the motor and encoder directions, and the learned levels.

## Flash from the browser

1. Open **[Espressif's web flasher](https://espressif.github.io/esptool-js/)** in Chrome or Edge on a computer.
2. Connect the ESP32 by USB, press **Connect** and pick its serial port. If it does not connect, hold the **BOOT** button on the board while connecting.
3. Under **Program**, set **Flash Address** to the address from the table. The page suggests `0x1000`, which is wrong for these files.
4. Choose the file. Leave **Erase all** unticked if you want to keep the settings.
5. Press **Program** and wait until it finishes. Press the **EN** button on the board if the lift does not start.

## Flash from the command line

Install [esptool](https://docs.espressif.com/projects/esptool/en/latest/esp32/) with `pip install esptool`, then run one of these in the folder with the files:

```sh
esptool --chip esp32 write-flash 0x0 firmware-full.bin    # new ESP32, or start over
esptool --chip esp32 write-flash 0x10000 firmware.bin     # update, keeps the settings
```

Add `--port COM5` or `--port /dev/ttyUSB0` after `esp32` if esptool picks the wrong port.

## Wi-Fi password

The ready-made firmware uses the network name and password from `include/Config.h` in the repository, so anyone can look them up, join the hotspot and move the lift. Before showing the lift in public, change the password there and build the firmware on your own computer.

## Other files

| File | Use |
| --- | --- |
| `bootloader.bin`, `partitions.bin`, `boot_app0.bin` | The other parts of `firmware-full.bin`, as separate files |
| `flash_args` | The address of each separate file. `esptool --chip esp32 write-flash "@flash_args"` writes them all and keeps the settings |
| `firmware.elf` | Turns the addresses in a crash log into source lines. Not for flashing |
