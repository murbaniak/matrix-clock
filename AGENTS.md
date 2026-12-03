# Matrix Clock engineering guide

Start with [project status](docs/PROJECT_STATUS.md) and the [roadmap](docs/ROADMAP.md). Read the relevant technical docs before editing and compare them with the current checkout. Record the branch and commit used for verification.

- Keep changes scoped and simple. Follow existing C++ naming and formatting. Preserve the ESP32 resource budget, partition layout and dependency choices unless the task explicitly changes them.
- Preserve task ownership and queue boundaries. Keep rendering and event dispatch on the display task after startup. Keep blocking network work on service tasks. Check ownership before exposing mutable state to another task.
- Keep typed configuration, validated LittleFS persistence and NVS credentials separate. Keep real credentials and personal configuration out of tracked files and logs. Isolate tests from live configuration and credential storage.
- Keep production and Wokwi profiles distinct. Build both when changing shared code. Record actual commands, build sizes and functional results separately. Reserve hardware claims for runs on physical hardware.
- Update project status after implementation, the roadmap when scope or priorities change, and the decisions log when making significant design choices. Keep affected technical docs with the implementation change.

See [architecture](docs/ARCHITECTURE.md), [hardware](docs/HARDWARE.md), [configuration](docs/CONFIGURATION.md), [development](docs/DEVELOPMENT.md) and [decisions](docs/DECISIONS.md).
