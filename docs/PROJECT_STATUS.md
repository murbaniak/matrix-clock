# Project status

Step 24 is implemented in the working tree on `main` at `5953d88`. The next implementation
task is **Step 25 — ButtonService**. See the [roadmap](ROADMAP.md) and
[development guide](DEVELOPMENT.md#weather-validation).

## Build evidence

The temperature view separation on `main` at `914a379` keeps the renderer shared. Outdoor
listens for `WeatherChanged`, and indoor uses the simulated 23 °C value until Step 31.
Production and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`. Both used
63,060 bytes of static RAM, with 1,156,302 and 1,156,462 bytes of Flash respectively.
Wokwi Extended also compiled in the isolated build directory with `DIAGNOSTICS_LEVEL=1`,
using 51,080 bytes of static RAM and 781,810 bytes of Flash. The framebuffer regressions
were compiled without execution. No simulator run was made for this separation, and the
default build directories retain Basic firmware.

The temperature layout follow-up on `main` at `914a379` keeps a one-pixel border with both
icons and centers values that need the icon's space. A source-based pixel calculation checked
the requested examples from `0°` to `104°`, including negative and unavailable readings.
Production Basic and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`.
Both used 63,060 bytes of static RAM and 1,156,158 and 1,156,282 bytes of Flash respectively.
Wokwi Extended compiled the framebuffer regression checks with `DIAGNOSTICS_LEVEL=1` in an
isolated build directory, using 51,080 bytes of static RAM and 781,470 bytes of Flash.
Extended was not executed. The default build directories contain Basic firmware.

PlatformIO resolved Espressif32 8.0.0 and Arduino ESP32 3.3.12. Verified with
`pio run -e esp32dev` and `pio run -e esp32dev_wokwi`. Wokwi validation used separate local
`PLATFORMIO_BUILD_DIR` values and first prepared each filesystem with
`pio run -e esp32dev_wokwi -t buildfs`. Extended and Full set `PLATFORMIO_BUILD_SRC_FLAGS`
to `-D DIAGNOSTICS_LEVEL=1` and `-D DIAGNOSTICS_LEVEL=2` respectively.

| Build | Static RAM | Application Flash |
| --- | ---: | ---: |
| Production Basic | 63,060 bytes | 1,156,138 bytes |
| Wokwi Basic | 63,060 bytes | 1,156,262 bytes |
| Wokwi Extended | 51,080 bytes | 780,098 bytes |
| Wokwi Full | 51,080 bytes | 869,642 bytes |

Production adds 1,644 bytes of static RAM and 139,703 bytes of Flash over Step 23.12.
The partition tables matched across all four builds. Production has 154,582 bytes free in
the 1,310,720-byte app slot.

## Runtime evidence

- On disposable Wokwi Basic flash, POST, LittleFS, Wi-Fi and NTP started normally with the
  shipped unresolved schema 2 location. Validated HTTPS resolved CH 8001 to Zurich, and
  ConfigurationManager committed the location. An earlier runtime iteration reused the
  resolved location on an ESP32 reboot in the same simulation.
- The Wokwi Basic run retrieved 2.3 °C from Open-Meteo and displayed 2° in the Outdoor
  temperature view. The first fetch reported
  176,760 bytes free heap, 71,292 bytes minimum heap and 2,880 bytes WeatherService stack
  headroom. The display reported 30.0 to 30.1 FPS during requests with 1,848 bytes stack
  headroom after running the display sequence.
- Extended passed all 11 suites after the migration save fix. The isolated integration fixture
  recovered a v1 backup, verified the v2 primary and original backup, and confirmed that test
  credentials survived. It also exercised stale resolution rejection and failed persistence.
- Full passed all 11 suites. It completed 100 serializer round trips, both 100-iteration
  storage stress groups and credential repetition checks. LittleFS reported 12,288 bytes
  used before and after the storage suite.
- The default Wokwi build was restored to Basic with `pio run -e esp32dev_wokwi -t buildfs`
  followed by `pio run -e esp32dev_wokwi` with the temporary build overrides cleared.
- A raw before/after export of live simulator flash and application NVS remains outstanding,
  as does a timed simulator outage through stale expiry and recovery. The
  [development guide](DEVELOPMENT.md#weather-validation) describes those checks. Physical LED
  color order, Wi-Fi/NTP, peripherals, and on-device persistence still need commissioning evidence.
