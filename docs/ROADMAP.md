# Roadmap

## Completed in the baseline

- Display and graphics foundations, event infrastructure, date/time views, Wi-Fi and NTP.
- Configurable view sequencing and event-driven modal views.
- Steps 23.1–23.11 established typed configuration, validation, LittleFS persistence and recovery, NVS credentials, manager integration and separate production/Wokwi filesystem inputs with shared automation.
- Step 23.12 implemented the three diagnostic levels, independent POST and isolated regression fixtures. See [project status](PROJECT_STATUS.md) for the validation results and the outstanding simulator flash comparison.
- Step 24 added device location, schema 2 migration, Open-Meteo weather and an event-driven outdoor temperature display. See [project status](PROJECT_STATUS.md) for validation.
- Step 24.1 increased both OTA app slots to 1,920 KiB and sized LittleFS for configuration storage. See the [flash layout](HARDWARE.md#flash-layout) and [deployment procedure](DEVELOPMENT.md#migrating-a-physical-device-to-step-241).
- Step 25 added GPIO polling, independent debouncing and typed button events. See the [manual button checks](HARDWARE.md#manual-button-validation).
- Step 26 added SELECT navigation and a temporary settings modal.
- Step 26.1 added manual-only entries, the manual timeout and schema 3 migration.
- Step 26.2 added configurable view colors and relative brightness with schema 4 migration.
- Step 26.3 completed generic content alignment and automatic scrolling with schema 5 migration and manual Wokwi validation.

## Next work

1. **Step 26.4** adds manual brightness adjustment in five-percentage-point steps, a visual feedback overlay, and deferred persistence. Automatic brightness correction uses ten-percentage-point steps when implemented. See the [input decisions](DECISIONS.md#step-26-input-decisions).
2. **Subsequent increments** complete the settings menu.
3. **After the settings menu is functional**, integrate ambient light and presence sensing.
4. **Other backlog work** includes an OpenWeather adapter, runtime location and provider selection, evaluation of a local web configuration interface, and Google Calendar integration. Physical commissioning remains open.

## Weather and indoor display backlog

- Outdoor humidity view.
- Apparent temperature view.
- Wind speed view.
- Weather condition view with weather icons and day/night variants.
- Indoor humidity view after the Step 31 indoor sensor service.
- Evaluate shared rendering for the indoor and outdoor humidity views.

Use existing service events wherever possible. These views should require no additional API requests or background tasks.
