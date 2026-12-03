# Project status

Step 23.12 is implemented in the working tree. Build and simulator validation ran on 2026-12-03 against `main` at `b60108d8591813ed0fb50c3f830d08d8977e55ae` plus those changes. See the [roadmap](ROADMAP.md) and [build and simulator commands](DEVELOPMENT.md#diagnostics).

POST and the existing display performance reporting remain active. Production and ordinary Wokwi use Basic diagnostics. Explicit Extended and Full Wokwi builds run regressions before the application tasks. The separate filesystem inputs, shared deployment hook and OTA partitions from Step 23.11 remain in use.

The next implementation task is **Step 24 — WeatherService**.

## Build evidence

PlatformIO resolved Espressif32 8.0.0 and Arduino ESP32 3.3.12. Sizes are reported static RAM and application Flash.

| Build | Static RAM | Application Flash |
| --- | ---: | ---: |
| Production Basic | 61,416 bytes | 1,016,435 bytes |
| Wokwi Basic | 61,416 bytes | 1,016,563 bytes |
| Wokwi Extended | 46,216 bytes | 504,890 bytes |
| Wokwi Full | 46,216 bytes | 596,366 bytes |

The app slot remains 1,310,720 bytes. Production uses 244 more Flash bytes than the Step 23.11 baseline of 1,016,191 bytes, with the same static RAM and 294,285 bytes free in the app slot. The diagnostic images link only their diagnostic startup path. Level 3 failed compilation with the intended error. The production map and ELF showed the Basic reporter and no regression entry points or sampled fixture strings.

## Runtime evidence

- Wokwi Basic completed POST, loaded the bundled primary configuration, emitted the health summary and ran the display sequence. The simulator also reported Wi-Fi connection and NTP synchronization.
- Wokwi Extended and Full each passed all 10 suites and waited for reset. Full completed 100 serializer round trips, both 100-iteration storage stress groups, and the credential repetition checks. LittleFS reported 12,288 bytes used before and after the storage suite.
- The regression runs used disposable Wokwi flash images. Each bundled image contained the exact source JSON. The [test paths and NVS namespace](CONFIGURATION.md#regression-fixtures) were verified by source inspection. A byte-for-byte comparison of live simulator flash and application NVS before and after regression execution remains outstanding.
- Physical LED color order, hardware Wi-Fi/NTP, peripherals, and on-device persistence and recovery still need commissioning evidence.
