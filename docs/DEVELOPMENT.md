# Development

Use PlatformIO with the Arduino ESP32 framework. The project declares NeoPixelBus, BH1750, ArduinoJson and Adafruit BME280 in [platformio.ini](../platformio.ini). The last recorded builds resolved Espressif32 8.0.0 and Arduino ESP32 3.3.12. The dependency declarations are unpinned, so record what resolves when reproducing a build.

```powershell
pio run -e esp32dev
pio run -e esp32dev_wokwi
```

| Environment | Filesystem input | Notes |
| --- | --- | --- |
| `esp32dev` | `data/` | Physical ESP32 profile |
| `esp32dev_wokwi` | `data_wokwi/` | Simulation flag set, Basic diagnostics by default |

[configure_wokwi.py](../scripts/configure_wokwi.py) selects Wokwi's data tree before building. [prepare_filesystem.py](../scripts/prepare_filesystem.py) checks for the selected config and builds LittleFS when the image is missing or `config.json` is newer. Changes to other bundled files require an explicit `pio run -e <environment> -t buildfs`. [prepare_wokwi.py](../scripts/prepare_wokwi.py) stages `boot_app0.bin` and checks the firmware and flash artifacts after filesystem preparation.

Launch Wokwi from the project in VS Code after building the simulation environment. [wokwi.toml](../wokwi.toml) points at the Wokwi ELF and [flasher_args.json](../flasher_args.json), which stages the bootloader at `0x1000`, partition table at `0x8000`, OTA initialization at `0xe000`, app at `0x10000` and LittleFS at `0x290000` in the 4 MB simulator layout. Recheck those offsets if the board or partition table changes.

## Device and validation

On an intended physical target, `pio run -e esp32dev -t upload` flashes firmware. `pio run -e esp32dev -t uploadfs` separately writes the filesystem image and replaces the on-device filesystem contents. Preserve device settings before using it. Open serial output with `pio device monitor -e esp32dev` at 115200 baud.

## Diagnostics

| Level | Coverage |
| --- | --- |
| 0 Basic | Startup health summary plus existing display task reporting. Application runs normally. |
| 1 Extended | Essential power, event, display, validation, JSON, storage, credential and manager regressions. |
| 2 Full | Extended plus exhaustive cases, maximum-size configuration, recovery, schema protection, storage failures and existing stress and memory stability checks. |

Use the same Wokwi environment for all levels so the flash manifest and filesystem hooks stay in sync.
POST runs first at every level. A regression image runs its suites once and waits for reset without
starting Wi-Fi, date/time or display application tasks.

```powershell
# Basic production and Basic Wokwi
pio run -e esp32dev
pio run -e esp32dev_wokwi

# Extended Wokwi
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D DIAGNOSTICS_LEVEL=1'
pio run -e esp32dev_wokwi

# Full Wokwi
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D DIAGNOSTICS_LEVEL=2'
pio run -e esp32dev_wokwi

# Negative compile check. Expected error says DIAGNOSTICS_LEVEL must be 0, 1 or 2.
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D DIAGNOSTICS_LEVEL=3'
pio run -e esp32dev_wokwi

# Restore Basic Wokwi artifacts after diagnostics
Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS
pio run -e esp32dev_wokwi
```

When switching diagnostic levels or rebuilding firmware, stop the simulation and close the Wokwi
simulator tab completely. After the build succeeds, launch **Wokwi: Start Simulator** in VS Code
to open a fresh tab. Resetting or restarting the simulated ESP32 in an existing tab may continue
to run the previously loaded firmware, even after a successful clean rebuild. This happened when
switching from Extended (level 1) to Basic (level 0). Closing and reopening the simulator tab
resolved the issue without requiring firmware or build configuration changes.

At level 0 capture POST, the configuration
profile and revision, `[HEALTH]` and the normal display statistics. Confirm the configured
display sequence starts. At levels 1 and 2 capture each suite result and the aggregate, then
confirm the firmware waits for reset. Full output also includes the existing stress and heap
summaries. A skipped or incomplete result requires investigation.

For runtime isolation evidence, use disposable simulator flash. Compare the presence and file
bytes of the three live config paths, and compare the application NVS namespace before and after
the regression boot using read-only inspection of the simulator flash. Where the runner cannot
export flash, record that runtime comparison as pending. See [fixture paths](CONFIGURATION.md#regression-fixtures).
