# Matrix Clock Engineering Guide

## Strict Token & Execution Guardrails
- **Files:** ONLY read files explicitly named in the prompt. NEVER read, list, or search inside `.pio/`, `build/`, `.git/`, `data/`, `data_wokwi/`, or `docs/*` unless explicitly asked.
- **Builds & Tests:** NEVER run `pio run`, tests, or uploads unless explicitly asked to "build" or "verify". When asked, run **one** requested silent build (`pio run -s -e esp32dev_wokwi` or `pio run -s -e esp32dev`)—defaulting to `esp32dev_wokwi` unless `esp32dev` is specified.
- **Docs:** NEVER update `docs/PROJECT_STATUS.md`, `docs/ROADMAP.md`, or `docs/DECISIONS.md` unless explicitly asked to "finalize" or update docs.
- **Output:** Keep explanations under 3 sentences. Show only minimal diffs or changed functions—never rewrite whole files. Stop immediately after the single requested change.

## Core Architecture & Safety Rules
- Keep changes scoped and simple, following existing C++ naming/formatting and preserving the ESP32 resource budget (`min_spiffs.csv`), partition layout, and `lib_deps` (`NeoPixelBus`, `BH1750`, `ArduinoJson`, `Adafruit BME280 Library`).
- Preserve task ownership and queue boundaries: keep rendering/event dispatch on the display task after startup, keep blocking network work on service tasks, and check ownership before sharing mutable state.
- Keep typed configuration, validated LittleFS persistence, and NVS credentials separate. Never put real credentials or personal config in tracked files or logs.
- Keep Production (`esp32dev`) and Wokwi (`esp32dev_wokwi`) profiles distinct (`esp32dev` includes authenticated REST/web admin; `esp32dev_wokwi` keeps localhost forwarding and `WOKWI_SIMULATION=1`). Preserve Basic (0), Extended (1), and Full (2).

