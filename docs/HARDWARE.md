# Hardware

The firmware targets the PlatformIO `esp32dev` board. The project target is a 30-pin ESP32-WROOM-32 development board and a 27 × 9 serpentine SK6812 RGBW matrix with 243 pixels. Pin assignments below are from [BoardConfig.h](../include/BoardConfig.h).

| Function | ESP32 GPIO | Baseline |
| --- | --- | --- |
| Matrix data | 23 | Production uses GRBW. Wokwi uses GRB. |
| I²C SDA / SCL | 21 / 22 | Intended for BH1750 and BME280 |
| LD2410C RX / TX / OUT | 16 / 17 / 25 | UART assignment at 256000 baud and presence output input |
| SELECT / PLUS / MINUS / SET / AUX | 32 / 33 / 26 / 14 / 13 | Inputs with internal pull-ups, switches to ground |

[diagram.json](../diagram.json) models the ESP32, RGB matrix and five buttons. ButtonService enables the internal pull-ups and treats a grounded input as pressed.
A button held during initialization is ignored until released. Menu logic, live ambient sensing and radar-driven behavior remain future work. The earlier README lists MAX6675 as an option. The board header and build dependencies now point to BME280 for the environmental I²C sensor, with final physical selection unverified.

The design target is a regulated 5 V, 10 A supply with a proposed 74AHCT125 level shifter. Firmware limits estimated matrix current to 8 A using 20 mA per active color channel at full scale and 1 mA idle per pixel. These are model inputs. Confirm actual current, supply and ground distribution, voltage drop, signal integrity, matrix orientation and all peripheral wiring during commissioning. The simulator power connections describe the virtual circuit.

## Manual button validation

Open a fresh Wokwi simulator tab with the Basic firmware and watch serial output for
`[BUTTON]` lines. Tap each button and expect `Pressed` followed by `ShortPress` on
release. Hold SELECT, SET or AUX for at least three seconds and expect one `LongPress`
and no `ShortPress` on release. Hold PLUS or MINUS and expect `Repeat` after 500 ms
and every 150 ms thereafter, with no `LongPress` or release action. Hold two buttons
together to check independent timing. Start a fresh simulation with a button held to
check that releasing it produces no event. Durations start from the debounced press.
Serial output is best effort when the transmit buffer is busy.

## Flash layout

Production and Wokwi use the ESP32 Arduino framework's `min_spiffs.csv` on 4 MiB Flash.
Each OTA app slot is 1,920 KiB, up from 1,280 KiB. LittleFS uses the legacy `spiffs`
partition label. The physical migration requires a new partition table and filesystem image.
[Deployment procedure](DEVELOPMENT.md#migrating-a-physical-device-to-step-241)

| Partition | Offset | Capacity |
| --- | ---: | ---: |
| NVS, including credentials | `0x9000` | 20 KiB |
| OTA data | `0xE000` | 8 KiB |
| `app0` | `0x10000` | 1,920 KiB |
| `app1` | `0x1F0000` | 1,920 KiB |
| LittleFS (`spiffs`) | `0x3D0000` | 128 KiB |
| Core dump | `0x3F0000` | 64 KiB |
