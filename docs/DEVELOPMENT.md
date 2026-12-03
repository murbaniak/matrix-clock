# Development

Use PlatformIO with the Arduino ESP32 framework. The project declares NeoPixelBus, BH1750, ArduinoJson and Adafruit BME280 in [platformio.ini](../platformio.ini). The last recorded builds resolved Espressif32 8.0.0 and Arduino ESP32 3.3.12. The dependency declarations are unpinned, so record what resolves when reproducing a build.

```powershell
pio run -e esp32dev
pio run -e esp32dev_wokwi
```

| Environment | Filesystem input | Notes |
| --- | --- | --- |
| `esp32dev` | `data/` | Physical ESP32 profile |
| `esp32dev_wokwi` | `data_wokwi/` | Simulation flag set, diagnostics and stress flags explicitly zero |

[configure_wokwi.py](../scripts/configure_wokwi.py) selects Wokwi's data tree before building. [prepare_filesystem.py](../scripts/prepare_filesystem.py) checks for the selected config and builds LittleFS when the image is missing or `config.json` is newer. Changes to other bundled files require an explicit `pio run -e <environment> -t buildfs`. [prepare_wokwi.py](../scripts/prepare_wokwi.py) stages `boot_app0.bin` and checks the firmware and flash artifacts after filesystem preparation.

Launch Wokwi from the project in VS Code after building the simulation environment. [wokwi.toml](../wokwi.toml) points at the Wokwi ELF and [flasher_args.json](../flasher_args.json), which stages the bootloader at `0x1000`, partition table at `0x8000`, OTA initialization at `0xe000`, app at `0x10000` and LittleFS at `0x290000` in the 4 MB simulator layout. Recheck those offsets if the board or partition table changes.

## Device and validation

On an intended physical target, `pio run -e esp32dev -t upload` flashes firmware. `pio run -e esp32dev -t uploadfs` separately writes the filesystem image and replaces the on-device filesystem contents. Preserve device settings before using it. Open serial output with `pio device monitor -e esp32dev` at 115200 baud.

The boot POST is independent of regression diagnostics. Existing test sources live in [src/diagnostics](../src/diagnostics). Several startup calls are commented out, while the configuration-manager integration call remains behind `ENABLE_DIAGNOSTICS`. A successful build alone does not exercise those suites. For runtime validation capture serial output and separately record Wokwi or physical results.
