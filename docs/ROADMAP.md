# Roadmap

## Completed in the baseline

- Display and graphics foundations, event infrastructure, date/time views, Wi-Fi and NTP.
- Configurable view sequencing and event-driven modal views.
- Steps 23.1–23.11 established typed configuration, validation, LittleFS persistence and recovery, NVS credentials, manager integration and separate production/Wokwi filesystem inputs with shared automation.
- Step 23.12 implemented the three diagnostic levels, independent POST and isolated regression fixtures. See [project status](PROJECT_STATUS.md) for the validation results and the outstanding simulator flash comparison.

## Next work

1. **Step 24 — WeatherService.** Design the provider, network behavior, configuration and event contract before implementation. Coordinate the published temperature data with the existing outdoor view.
2. **Later features.** Environmental sensing and automatic brightness, presence-driven behavior, physical controls and settings UI, and Google Calendar integration remain candidate work. Confirm order and requirements separately. Physical commissioning remains open.
