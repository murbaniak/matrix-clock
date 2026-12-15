# Step 38.4 software release candidate

Accepted for [Step 32 commissioning](HARDWARE.md#step-32-commissioning-order).
Physical assembly and acceptance are pending. This record identifies a
software candidate for the bench. Final release remains gated on physical
results and disposition of the resulting findings.

## Baseline and provenance

Source baseline `main` at `e2e511e23b44d599c120c3b83a59a0acd4900b53`,
with a clean tree before this documentation increment. Production Basic
uses `esp32dev` and `data/config.json`. Wokwi Basic uses
`esp32dev_wokwi` and `data_wokwi/config.json`. Both use the shared `web/`
sources. The accepted Step 38.3 command was
`pio run -e esp32dev -e esp32dev_wokwi -j 6` with diagnostic overrides cleared.

| Metric | Production Basic | Wokwi Basic |
| --- | ---: | ---: |
| Static RAM | 77,116 B | 75,812 B |
| Application flash | 1,399,370 B | 1,381,846 B |
| Packaged configuration defaults | 10,008 B | 10,009 B |

Schema 20 allows 16,384 B per configuration file. Both partition binaries
match the [configured 4 MiB layout](HARDWARE.md#flash-layout), with 1,966,080 B
per app slot and 131,072 B for LittleFS. Actual controller flash capacity must
be identified on the bench. Shared compressed web assets total 29,387 B
against a 32,768 B budget, leaving 3,381 B.

The accepted build resolved PlatformIO Espressif32 8.0.0, Arduino-ESP32
3.3.12 (framework package 4.30312.261116, ESP-IDF 5.5.5), Xtensa GCC 14.2.0+20260121,
esptool 5.4.0 and mklittlefs 2.3 (package 1.203.210628). PlatformIO Core
6.2.0 was checked during candidate preparation. Application dependencies
resolved to NeoPixelBus 2.8.4, BH1750 1.3.0, ArduinoJson 7.4.3 and
Adafruit BME280 Library 2.3.0. Record any dependency resolution changes if
the candidate is reconstructed.

The Step 38.3 build log records both successful firmware builds and
up-to-date verified LittleFS images. Firmware timestamps follow the
current firmware sources and sizes match the recorded output. This
identifies the local artifacts using the build evidence and the checkout.
The firmware does not provide a cryptographically embedded Git identifier.
Both on-disk filesystem SHA-256 hashes and the fingerprints recomputed
from the current inputs match the respective `littlefs.verified` receipts.
The Wokwi manifest resolves to its own complete flash set. Preparation
reused all images without writing or rebuilding them.

## Artifact identities

The local archive at `.pio/release-candidates/step38/` holds the original
Step 38 artifacts from `.pio/build/`, the LittleFS receipts, the build log and
the SHA-256 inventory. The archived Wokwi configuration records the original
build paths. The active workspace now uses separate outputs.

| Path | Bytes | SHA-256 |
| --- | ---: | --- |
| `.pio/release-candidates/step38/esp32dev/firmware.bin` | 1,430,176 | `48d41a55950e41fc80508f34fd5059e3542303bda7d65f132148d444d6e27697` |
| `.pio/release-candidates/step38/esp32dev/firmware.elf` | 20,059,248 | `3f471a73b6b5fdfd05ec424d2d4290a6ac4ce12b0f9dc3d503ee85892e41b488` |
| `.pio/release-candidates/step38/esp32dev/littlefs.bin` | 131,072 | `324e13b710ed3efde206ce3f88da846cfaa8eccf2c406af99d3a4c788ccdfaa3` |
| `.pio/release-candidates/step38/esp32dev_wokwi/firmware.bin` | 1,412,000 | `445e25f09cba4fda85cd425d0d03f48302d6a55e4991cc1a4b45e1b6199d4c13` |
| `.pio/release-candidates/step38/esp32dev_wokwi/firmware.elf` | 19,897,496 | `3a1a89837338d9d8fe4d819c22697eb2c2ff362f2f7b99a94384099547649d2b` |
| `.pio/release-candidates/step38/esp32dev_wokwi/littlefs.bin` | 131,072 | `3799a2ec0090857b0b2f8e855e99e829599e4ac3083c602ae0380d5606007559` |
| `bootloader.bin` in both build directories | 23,520 | `f7ec7b7d9026e12dd3616bf79cee0e78974a2605afbc2863fcfb0ac9aeb159d4` |
| `partitions.bin` in both build directories | 3,072 | `0a8b5720e7b77ff11f1462458c3a509dee79224e5279898f26d6a2e3ae0517b7` |
| Arduino framework `tools/partitions/boot_app0.bin`, also copied into the Wokwi build | 8,192 | `f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0` |

Use the [Production deployment and recovery procedure](DEVELOPMENT.md#production-deployment-and-recovery).
Keep artifacts, verification receipts and build logs together outside tracked
source so the accepted bundle can be identified if local builds replace it.

## Consolidated acceptance

| Area | Reused evidence |
| --- | --- |
| Firmware and packaging | Accepted Step 38.3 Production and Wokwi Basic builds. Both LittleFS images verified with common gzip assets and profile-specific defaults. |
| Focused host coverage | Configuration migration, explicit empty text, rendering and timeline continuity, scroll completion, Wi-Fi setup success dwell and replacement, AUX gesture routing and shared confirmation. Native services and electrical behaviour require the bench. |
| Web frontend | JavaScript syntax, 14 frontend host tests, mocked Chromium appearance and cross-page draft regressions, manual responsive layout and fieldset visual acceptance. |
| Migration and persistence | Accepted schema 17–20 migration increments, configuration reload and factory reset, deterministic backup recovery and Wokwi persistence across restart. Physical interrupted writes and power loss remain Step 32. |
| Manual Wokwi Basic | Step 37 integration 12/12. Step 38.2 Wi-Fi notification 12/12. Step 38.3 release input 10/10. |

See the [acceptance history](PROJECT_STATUS.md#step-375-integration-and-final-validation)
and [Step 38 evidence](PROJECT_STATUS.md#steps-381-and-382-software-integration).
The latest accepted observations are the two Step 38.2 snapshots. They
recorded 89,864 and 89,796 B free heap, cumulative minima of 22,696 and
22,660 B, largest blocks of 81,908 and 77,812 B, and display/Weather/HTTP
stack headroom of 1,164/3,036/6,284 and 1,320/3,224/6,248 B. Both used
73,728 of 131,072 B LittleFS and were NTP synchronized. These samples do
not characterize simultaneous allocation peaks or sustained stability.

The Wokwi transmission findings, RMT cache-safety hazard, separate pre-POST
restart stall, UX-27 uptime, RT-03 clock checks and RES-01 remain open for
physical evidence. Physical provisioning, network changes, GRBW rendering
and sensor acceptance also remain pending. Any correction to RMT, operation
scheduling, task stacks, acquisition recovery or native persistence remains
conditional on that evidence. No accepted regression or simulator run was
repeated for this candidate record.
