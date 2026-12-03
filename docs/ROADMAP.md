# Roadmap

## Completed in the baseline

- Display and graphics foundations, event infrastructure, date/time views, Wi-Fi and NTP.
- Configurable view sequencing and event-driven modal views.
- Steps 23.1–23.11 established typed configuration, validation, LittleFS persistence and recovery, NVS credentials, manager integration and separate production/Wokwi filesystem inputs with shared automation.

## Next work

1. **Step 23.12 — Diagnostics simplification.** Inventory both existing macros, gated declarations, definitions and startup calls. Map existing coverage to Basic, Extended and Full before editing. Preserve POST and protect live LittleFS config and NVS from regression tests. The ConfigurationManager integration test assumes an empty filesystem, while current images ship with `/config.json`. Give it isolated state and verify all three levels plus the production and Wokwi build paths. Record actual executions and sizes.
2. **Step 24 — WeatherService.** Design the provider, network behavior, configuration and event contract before implementation. Coordinate the published temperature data with the existing outdoor view.
3. **Later features.** Environmental sensing and automatic brightness, presence-driven behavior, physical controls and settings UI, and Google Calendar integration remain candidate work. Confirm order and requirements separately. Physical commissioning remains open.
