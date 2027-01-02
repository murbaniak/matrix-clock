# Project status

AR-07.26.3 notification migration is functionally complete within the reported
host and Wokwi Basic scope. See the
[notification migration closure](#ar-072639-notification-migration-closure) and
[execution order](ROADMAP.md#integrated-checkpoint-and-next-work).

The D32 software stabilization cycle is complete through D32-01.6.7.13.8.
See the [D32 defect and acceptance record](#d32-software-stabilization).

Step 39.4 and its completed substeps are closed. Functional acceptance and
final integrated Wokwi acceptance passed, including the reported firmware
version and percentage glyph. See the [closure record](#step-394-final-acceptance).

Step 39.3 is implemented and [open for manual acceptance](DEVELOPMENT.md#step-393-weather-acceptance). See the verification record at the end of this file.

Steps 33–37 and 38.1–38.3 are complete within their accepted software and
Wokwi scopes. Step 38.4 and parent Step 38 are complete. The
[software candidate](RELEASE_CANDIDATE.md) is accepted for commissioning.
Step 32 remains open for final hardware assembly, peripherals, electrical
validation and sustained resource testing. D32-05 application investigation is
complete, and native acceptance remains deferred.
Retain diagnostics through commissioning. Steps 39.5 and 39.6 are functionally
closed. BOW-01 and BOW-04 are closed.

## AR-07.26.3.2–3.4 event scheduler checkpoint

The completed scope covers scheduler startup integration, the DateTime and
button notification migrations, and the scheduler and display stack
refactors. The architecture and deferred migration stages are recorded in
[ADR revision 9](EVENT_SCHEDULER_ADR_Rev9.md#23-final-implementation-roadmap-and-remaining-verification).

### Verification

| Check | Reported result |
| --- | --- |
| Production source reviews | PASS |
| DateTimeService host tests | PASS |
| EventScheduler host tests | 118/118 PASS |
| ButtonService host tests | 8/8 PASS |
| Wokwi Basic build and functional regression | PASS |
| SELECT navigation, Settings interaction, PLUS/MINUS repeat and configured AUX short, double and long gestures | PASS |

### Final resource baseline

| Metric | Reported value | Requirement or target |
| --- | ---: | ---: |
| Static RAM | 90,104 B | |
| Flash | 1,480,585 B | |
| Compressed web assets | 48,319 B | |
| LittleFS image | 131,072 B | |
| Minimum REST heap | 8,252 B | ≥ 8,192 B |
| Recovered REST heap after startup | 75,376 B | |
| Largest free block | 38,900 B | |
| Display stack headroom | 1,268 B | ≥ 1,024 B |
| Weather stack headroom | 3,080 B | ≥ 2,048 B |
| HTTP stack headroom | 2,116 B | ≥ 2,048 B |
| Normal display frame rate | 30 FPS | 30 FPS |

The `dispatchPending()` stack frame decreased from 368 B to 192 B and
`DisplayEngine::run()` decreased from 896 B to 608 B. Display stack headroom
observed after Settings progressed from 804 B to 980 B to 1,268 B, recovering
464 B in total. The optimizations added no static RAM or task stack allocation.

### Open observations and deferrals

- Minimum REST heap cleared its threshold by 60 B and HTTP stack headroom by
  68 B. The largest free block was reduced. Monitor fragmentation during
  integration. The reported block size alone does not establish the ADR's
  equivalent-workload comparison.
- Temporary FPS reductions had no confirmed cause.
- Intermittent 1–2 second AUX and SELECT response latency could not be
  reproduced subsequently. Monitor during final integration. No priority or
  corrective changes were approved.
- An unassigned AUX double press exhibits short-press behaviour. Configured
  gestures passed, and no regression was demonstrated.
- Deferred obsolete host fixture corrections include the WeatherService fixture
  with missing `AutomaticBrightnessTest.h` and the Wi-Fi fixture's
  `ConfigurationManager` constructor issue.
- Native hardware validation remains deferred.

### AR-07.26.3.9 notification migration closure

AR-07.26.3.5–3.8 implementation and functional verification are complete.

| Check | Reported result |
| --- | --- |
| TS-01–09 | PASS. Zero C++ `new` allocations in callbacks and getters. Host sizes were 112 B for `TelemetrySnapshot` and 208 B for `TelemetryService`. |
| TS-10 | Startup PASS. |
| TS-11–13 | PASS for observable subsets only. See [runner observability limits](DEVELOPMENT.md#notification-regression). |
| TS-14 | Functional PASS. EventScheduler ES-INFRA and ES01–20 passed with inline enabled and disabled. TelemetryService host regression passed. |
| TS-15 | Resource measurement PASS. Final resource acceptance remains open. |
| Latest Wokwi Basic build | 89,944 B static RAM and 1,481,721 B flash. |

IF-R01 recorded a 3,636 B minimum free heap and a DateTime publication failure
during concurrent weather retrieval and HTTP activity. TS-14 reached 3,184 B
minimum free heap and recorded one publication failure. TS15-R01 recorded a
progressive 1,600 B heap reduction over five configuration mutations and
restoration, still unrecovered after 30 seconds. Retained allocations or a
leak are possible. The root cause remains unconfirmed.

Final memory and resource acceptance is deferred until legacy infrastructure
removal and AR-07.26.9.2–9.3. Continue monitoring the intermittent button latency
and temporary FPS reductions recorded above. Obsolete host fixture corrections
and native hardware verification remain outstanding.

## BOW-01 and BOW-04 checkpoint

BOW-01 is **CLOSED**, with functional and Wokwi operational acceptance **PASS**.
BT12 configuration isolation passed 12/12. BT13 final acceptance recorded
14 PASS, 1 DEFERRED and 0 PENDING. The shared Web UI status bar passed functional
acceptance.

BOW-04 is **CLOSED**, with functional and Wokwi acceptance **PASS**.
Source acceptance passed 14/14, compilation and packaging 6/6, functional
validation 22/22, runtime control stability 10/10, and REST and persistence
isolation 20/20. The final layout was visually accepted. The runtime control
flickering correction was accepted.
[Web controls](WEB_INTERFACE.md#display-runtime-controls) ·
[REST contract](REST_API.md#display-runtime-commands)

### Resource baseline

| Checkpoint | Static RAM | Firmware | Raw Web assets | Compressed Web assets |
| --- | ---: | ---: | ---: | ---: |
| Step 39.6 | 84,952 B | 1,460,421 B | 168,967 B | 44,061 B |
| BOW-01 final | 84,968 B | 1,462,133 B | 183,420 B | 47,580 B |
| BOW-04 final | 84,968 / 327,680 B | 1,462,477 / 1,966,080 B | 186,535 B | 48,319 / 65,536 B |

BOW-01 LittleFS runtime usage was 106,496 / 131,072 B. BOW-04 compressed asset
headroom was 17,217 B. Final `buildfs` succeeded in 6.247 seconds and the
verified LittleFS image was 131,072 B. The BOW-04 firmware figures come from the
successful firmware build. Subsequent corrections were frontend-only.

| Final asset | Raw | Gzip |
| --- | ---: | ---: |
| `index.html` | 22,997 B | 4,862 B |
| `styles.css` | 14,801 B | 3,550 B |
| `app.js` | 142,744 B | 37,518 B |
| `provision.html` | 5,993 B | 2,389 B |

### Runtime observations and native deferrals

| Metric | BOW-01 BT13 | BOW-04 final REST acceptance |
| --- | ---: | ---: |
| Free heap | 79,720 B | 78,916 → 77,112 B |
| Minimum free heap | 7,724 B | 7,708 B, unchanged |
| Largest free block | 51,188 B | 69,620 B, unchanged |
| Display / weather / HTTP stack headroom | 1,112 / 3,080 / 2,076 B | 1,048 / 3,080 / 2,172 B, unchanged |
| Rendering | 30 FPS | 30 FPS |
| Accepted / completed transmissions | 1,271 / 1,271 | 394 / 394 |
| Transmission failures / timeouts | 0 / 0 | 0 / 0 |

BT13 recorded six successful saves and zero failures, six completed flash
protection cycles and zero acquisition timeouts, a maximum save duration of
2,645 ms and a maximum flash protection duration of 2,592.591 ms. The scheduler
returned busy for 25 of 200 HTTP requests. BOW-04 REST acceptance confirmed
unchanged configuration revision, content, save counters and flash protection
counters.

The snapshots are from separate boot sessions. Evidence is insufficient to
establish a progressive leak, increased fragmentation or an architectural cause.
The following items remain deferred:

- D32-05.6 and SD-12-R01, including minimum heap below the 8,192 B target.
- Native dedicated RGBW white-channel and physical LED matrix pattern validation.
- BT06.10 intermittent LED test activation delay immediately after configuration Apply.
- Intermittent physical button responsiveness degradation in Wokwi, including
  possible accumulated presses executing rapidly afterward.
- Previously observed intermittent visual corruption.
- Native comparison of flash protection duration, resource use and responsiveness.

A common root cause remains unconfirmed. This checkpoint records prior
acceptance and measurements without new runtime validation.

## Earlier status and acceptance

During the earlier temporary execution order, Step 33 moved ahead of Step 32
while hardware delivery was pending. The [REST design](REST_API.md) and
[OpenAPI 3.1 contract](openapi.yaml) were approved against `main` at
`f587411`. Steps 33.2 and 33.3 are complete. Step 33.3 passed manual Wokwi acceptance
for the read-only API and configuration persistence. Step 33.4.1 is complete.
All 12 default-authentication groups passed in Wokwi.

Steps 27.3 and 27.3.1 are complete. All 42 manual Wokwi checks passed
(23 for Step 27.3 and 19 for Step 27.3.1). Final review used `main` at
`81d4f46` with both increments applied.

Step 27.4 is complete for the current development stage. The engineering review,
corrections, host regression results and partial Wokwi Basic baseline were accepted.
[Step 27.4 engineering review](STEP_27_4_REVIEW.md)

Step 27.5 and the overall Step 27 milestone are complete. All eight manual
acceptance tests for named colours passed. Final review used `main` at
`ccd4f0a` with the Step 27.5 changes applied.

Step 27.5 adds case-insensitive configuration colour names and canonical spelling
on save. Both profiles use exact palette matches where available. Schema 9 and
compiled factory colours remain unchanged. [JSON colour syntax](CONFIGURATION.md#json-colour-values)

### Step 27.5 validation

Built both LittleFS images with `pio run -e esp32dev -t buildfs` and
`pio run -e esp32dev_wokwi -t buildfs`. Both Basic targets passed
`pio run -e esp32dev -e esp32dev_wokwi`. Wokwi Extended compiled with
`pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
The normal Wokwi flash manifest points to Basic and overrides are clear.

| Firmware | Static RAM | App Flash | Flash change vs. Step 27.4 |
| --- | ---: | ---: | ---: |
| Production Basic | 64,732 B (19.8%) | 1,191,078 B (60.6%) | +340 B |
| Wokwi Basic | 64,732 B (19.8%) | 1,191,250 B (60.6%) | +336 B |
| Wokwi Extended | 52,536 B (16.0%) | 854,322 B (43.5%) | +3,872 B |

Static RAM is unchanged. Native host checks passed for all 21 names, mixed JSON,
malformed input, canonical output, exact profile comparisons and factory-default
round trips. The host also ran the production Wokwi RGB conversion with a stubbed
LED transport. Device regression fixtures compiled in Extended. Extended and
Full were not executed. No Wokwi session was started. Source review and
`git diff --check` passed. [Manual colour checks](DEVELOPMENT.md#named-colour-checks)

### Step 27.6 content-aware duration

Step 27.6 is complete and manually validated. All 17 acceptance tests passed.
The separate settings menu inactivity timeout check also passed and found no
defect. Final review used `main` at `61608a5` with Step 27.6 applied. The
validated Wokwi profile retains its 4,000 ms manual timeout and manual brightness
mode.

Schema 10 adds timed, content and extended policies. Scrolling text defaults to
extended. Other views keep their timed policy. Visible duration and scrolling
pause together behind settings and brightness overlays. Step 28 follows this increment. [Duration policy](CONFIGURATION.md#view-duration-policies)
[Manual checks](DEVELOPMENT.md#content-aware-view-duration-checks)

Both schema 10 LittleFS images built with `pio run -e esp32dev -t buildfs`
and `pio run -e esp32dev_wokwi -t buildfs`. Production and Wokwi Basic
passed `pio run -e esp32dev -e esp32dev_wokwi`. Wokwi Extended compiled
with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.

| Firmware | Static RAM | App Flash | Change vs. Step 27.5 |
| --- | ---: | ---: | --- |
| Production Basic | 65,012 B (19.8%) | 1,195,038 B (60.8%) | +280 B RAM, +3,960 B Flash |
| Wokwi Basic | 65,012 B (19.8%) | 1,195,210 B (60.8%) | +280 B RAM, +3,960 B Flash |
| Wokwi Extended | 52,816 B (16.1%) | 862,314 B (43.9%) | +280 B RAM, +7,992 B Flash |

Focused native host checks passed with the production scroller, renderer,
serializer and validator. They covered completion, content changes, visible
suspension, deadlines, rollover, schema 9 migration and schema 10 round trips.
A host fixture using the production DisplayEngine and task and LED doubles
passed automatic and manual timing, SELECT override, menu and overlay pause
and OFF reconciliation. Both migrated profiles matched their deployable
counterparts. Basic artifacts and the normal Wokwi manifest are ready, and
diagnostic overrides are clear. Source review and `git diff --check` passed.
No automated Wokwi session or Extended diagnostic suite ran during implementation.
Full diagnostics were not built. Finalisation used the recorded build results.

### Step 28 ambient light measurement

Step 28 is complete and manually accepted in Wokwi. Final review used `main`
at `9af43fc` with the Step 28 changes applied. Schema 11
moves ambient settings into `sensors.ambientLight`. Production uses the BH1750
and Wokwi uses simulated illumination and fault controls. Ambient light
measurements have no brightness effect. Step 29 is the next implementation step.
[Manual checks](DEVELOPMENT.md#ambient-light-manual-checks)

Focused host checks passed for sampling, invalid readings, stale data, recovery,
runtime settings, rollover, event replacement and retention, schema migration,
and validation. The host checks used a test sensor provider and semaphore
doubles.

Initial Wokwi manual validation found drifting lux with a stationary knob and
an incorrect minimum. The DevKit v1 diagram named the endpoints `34` and `35`
instead of `D34` and `D35`, leaving the potentiometer and fault switch inputs
unconnected. After the correction, all targeted manual Wokwi acceptance checks
passed, including stable stationary measurements, the full 0 to 1000 lux range,
sensor failure and automatic recovery. Compile-time checks also passed for the
12-bit ADC conversion endpoints and intermediate values.

Step 30.4 owns user-facing runtime sensor configuration and end-to-end persistence
validation. Disabling the sensor stops firmware reads and retries. Powering down
the physical BH1750 on disable remains minor technical debt.

| Firmware | Static RAM | App Flash | Change from Step 27.6 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 66,452 B (20.3%) | 1,222,026 B (62.2%) | +1,440 B / +26,988 B |
| Wokwi Basic | 65,164 B (19.9%) | 1,204,246 B (61.3%) | +152 B / +9,036 B |
| Wokwi Extended, compiled only | 52,864 B (16.1%) | 867,658 B (44.1%) | +48 B / +5,344 B |

Both Basic builds and LittleFS images were restored. The ambient task's
4,096-byte runtime stack is separate from static RAM. Event queue and retention
capacities are unchanged. Runtime stack usage remains unmeasured.

### Step 29 automatic brightness

Automatic brightness implementation is complete. Initial implementation used
`main` from `febdf5a`. Step 30.4 acceptance includes ambient disablement,
fallback and recovery.
The display task consumes retained ambient events. Automatic brightness uses
asymmetric sample-time filtering, a logarithmic calibration curve, correction,
limits and target hysteresis. Fresh invalid data holds the accepted target.
Sensor unavailability or expiry switches to fallback and the next usable
measurement reseeds the filter. The existing transition and power limiter still
apply. Schema 12 retains the user brightness settings and initializes the new
automatic policy during migration. Both deployable profiles are schema 12.

Focused native host checks passed for mapping, filtering, recovery, hysteresis,
configuration migration and round trips, and the existing brightness controls,
deferred-save timing, overlay and power limiting behavior.
[Manual validation](DEVELOPMENT.md#automatic-brightness-manual-checks)

| Firmware | Static RAM | App Flash | Change from Step 28 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,028 B (20.5%) | 1,229,466 B (62.5%) | +576 B / +7,440 B |
| Wokwi Basic | 65,740 B (20.1%) | 1,211,646 B (61.6%) | +576 B / +7,400 B |
| Wokwi Extended, compiled only | 53,256 B (16.3%) | 875,698 B (44.5%) | +392 B / +8,040 B |

Basic builds used `pio run -e esp32dev -e esp32dev_wokwi` with the normal
LittleFS automation. Extended used `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.
No complete diagnostic suites or automated Wokwi sessions ran.

### Step 29.1 correction grid

Automatic correction uses a 20% to 200% ten-point grid with a 100% default.
Persisted off-grid values such as 25% remain valid under schema 12. Short presses
and repeats align them only on adjustment. The existing boundary guard keeps
overlay feedback and leaves the deferred save deadline unchanged. Focused host
checks passed for the grid, production input routing and save scheduling, range
validation and schema 12 round trips.

| Firmware | Static RAM | App Flash | Flash change from Step 29 |
| --- | ---: | ---: | ---: |
| Production Basic | 67,028 B (20.5%) | 1,229,510 B (62.5%) | +44 B |
| Wokwi Basic | 65,740 B (20.1%) | 1,211,690 B (61.6%) | +44 B |
| Wokwi Extended, compiled only | 53,256 B (16.3%) | 875,870 B (44.5%) | +172 B |

Both Basic targets were built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled using `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.

### Step 29.2 shared brightness overlay

Step 29.2 is complete. All four manual Wokwi acceptance tests passed.
Final review used `main` at `febdf5a` with Steps 29 through 29.2 applied.
Manual brightness and automatic correction now show the same sun glyph and
percentage layout. Schema 12 and the overlay presentation settings are unchanged.
Focused host rendering checks passed for the scroll endpoint and extended
overlay lifetime of 100% and 200%.

| Firmware | Static RAM | App Flash |
| --- | ---: | ---: |
| Production Basic | 67,028 B (20.5%) | 1,229,502 B (62.5%) |
| Wokwi Basic | 65,740 B (20.1%) | 1,211,682 B (61.6%) |
| Wokwi Extended, compiled only | 53,256 B (16.3%) | 876,050 B (44.6%) |

Both Basic targets built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled using `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.

### Step 30.1 LD2410C presence acquisition

Step 30.1 is complete. Final review used `main` at `f60a768` with the
Step 30.1 changes applied. Production accepts basic and engineering
UART reports. Wokwi uses two switches to exercise the same monitor, event
publication and retry path. Schema 13 adds `sensors.presence` and migrates
the previous acquisition enablement. Display policy stays inactive until
Step 30.2. Step 30.4 owns user-facing runtime configuration and persistence.

Focused host tests passed for parser framing, absence and both target types,
freshness and rollover, retry, disable and re-enable, retained event replacement,
and configuration validation, migration and exact round trips.

All eight manual Wokwi acceptance tests passed.
[Manual checks](DEVELOPMENT.md#presence-sensor-manual-checks)

| Firmware | Static RAM | App Flash | Change from `f60a768` (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,052 B (20.5%) | 1,231,978 B (62.7%) | +24 B / +2,476 B |
| Wokwi Basic | 65,764 B (20.1%) | 1,213,850 B (61.7%) | +24 B / +2,168 B |
| Wokwi Extended, compiled only | 53,280 B (16.3%) | 879,058 B (44.7%) | +24 B / +3,008 B |

Both Basic targets used `pio run -e esp32dev -e esp32dev_wokwi`. Wokwi
Extended used `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.
The presence task allocates a separate 4,096-byte runtime stack.

### Step 30.2 presence-driven display inactivity

Step 30.2 is complete. All 17 manual Wokwi acceptance tests passed.
Final review used `main` at `3b698b7` with the Step 30.2 changes applied.
PresenceController runs on the display task. Fresh absence starts an inactivity
timer and selects DIMMED or OFF on expiry. Fresh presence and sensor failure
restore normal brightness. OFF blanks the LEDs and pauses normal presentation.
Menus and overlays use normal brightness. Normal brightness calculation and
event processing continue in all presence states.

Schema 13 is unchanged. The Wokwi deployable, factory and migration default
timeout is 30 seconds. Production remains at five minutes. Existing valid
schema 13 values retain their saved timeout. Step 30.3 owns button wake-up and
gesture consumption. Step 30.4 owns user-facing configuration and persistence.
[Manual checks](DEVELOPMENT.md#presence-driven-display-manual-checks)

Focused host checks passed for policy timing, rollover, dimming and fail-open
recovery, presentation timing and profile defaults. The display integration
check used the real display engine with a stubbed RGBW transport and scheduler
to verify a single black transfer, retained manual navigation, normal-brightness
overrides and continued automatic calculation while blanked. The isolated
configuration-manager migration fixture compiled in Wokwi Extended.

| Firmware | Static RAM | App Flash | Change from Step 30.1 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,148 B (20.5%) | 1,233,374 B (62.7%) | +96 B / +1,396 B |
| Wokwi Basic | 65,860 B (20.1%) | 1,215,282 B (61.8%) | +96 B / +1,432 B |
| Wokwi Extended, compiled only | 53,376 B (16.3%) | 882,890 B (44.9%) | +96 B / +3,832 B |

Both Basic builds used `pio run -e esp32dev -e esp32dev_wokwi`. Wokwi
Extended used `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in a separate build directory.

### Step 30.2.1 configuration and presentation model consolidation

Step 30.2.1 is complete. All 16 manual Wokwi acceptance tests passed.
Final review used `main` at `dcbfd69` with the Step 30.2.1 changes applied.
Schema 14 nests appearance under every normal view and groups the two overlays
under `display.overlays`. Both profiles and older schemas use the same typed
appearance model. Migration retains effective values, including saved presence
timeouts from schema 13. View sequencing and overlay priority are preserved.
[Manual checks](DEVELOPMENT.md#schema-14-presentation-manual-checks)

Focused native checks passed for both committed schema 13 profiles, customized
appearance, an older schema migration, exact round trips, invalid properties,
named and hexadecimal colours, targeted settings edits, factory defaults and
existing rendering and scroll timing. The broader device fixtures compiled in
Wokwi Extended. The previously deferred hardware checks remain open.

| Firmware | Static RAM | App Flash | Change from Step 30.2 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,156 B (20.5%) | 1,236,186 B (62.9%) | +8 B / +2,812 B |
| Wokwi Basic | 65,852 B (20.1%) | 1,218,102 B (62.0%) | −8 B / +2,820 B |
| Wokwi Extended, compiled only | 53,384 B (16.3%) | 889,714 B (45.3%) | +8 B / +6,824 B |

Both Basic builds used `pio run -e esp32dev -e esp32dev_wokwi`. Wokwi Extended
used `pio run -e esp32dev_wokwi` with `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`
in a separate build directory. Basic firmware and LittleFS images are ready.

### Step 30.3 button wake-up and interaction overrides

Step 30.3 is complete. All 25 manual Wokwi acceptance tests passed.
Final review used `main` at `0d68718` with the Step 30.3 changes applied.
Activity resets the inactivity timer. DIMMED gestures restore normal
brightness and act normally. An OFF press resumes presentation and reserves
the whole initiating gesture for wake only. Settings and brightness feedback
share one override and start a fresh absence timer when the last override ends.
Schema 14 and both profile defaults remain unchanged.
[Manual checks](DEVELOPMENT.md#button-wake-up-manual-checks)

Focused host checks passed for the per-button wake route, missing press and
terminal event recovery, overlapping gestures, activity timing across
rollover, overlay handoff, fail-open recovery, existing menu routing and
brightness feedback, and preserved presentation timing.

| Firmware | Static RAM | App Flash | Change from Step 30.2.1 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,156 B (20.5%) | 1,236,490 B (62.9%) | 0 B / +304 B |
| Wokwi Basic | 65,852 B (20.1%) | 1,218,438 B (62.0%) | 0 B / +336 B |
| Wokwi Extended, compiled only | 53,384 B (16.3%) | 890,822 B (45.3%) | 0 B / +1,108 B |

Basic builds used `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.

### Step 30.4 sensor configuration menus and finalisation

Step 30.4 is complete. All 36 manual Wokwi acceptance tests passed.
Final review used `main` at `838ba1c` with the Step 30.4 changes applied.
Sensors contains Presence and Ambient Light. Presence edits enablement,
inactivity timeout, inactive mode and dim brightness. Conditional visibility
does not discard values. Ambient Light edits enablement and displays raw lux
or measurement status. Confirmed edits use existing runtime reconciliation and
deferred persistence. Schema 14 and both profile defaults are unchanged.
[Manual checks](DEVELOPMENT.md#sensor-configuration-manual-checks)

Manual acceptance validated runtime sensor configuration and persistence
through the physical menu. The ambient light, automatic brightness and
presence detection functional implementation milestones are complete.

Focused host checks passed for menu navigation, all five editors, cancellation,
unchanged drafts, conditional visibility, hidden value retention, lux statuses
and scroll continuity, sensor recovery policies, automatic fallback and
interaction override timing. The isolated LittleFS fixture for deferred sensor
writes and preservation through an intervening brightness save compiled in
Extended.

| Firmware | Static RAM | App Flash | Change from Step 30.3 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,220 B (20.5%) | 1,238,190 B (63.0%) | +64 B / +1,700 B |
| Wokwi Basic | 65,916 B (20.1%) | 1,220,186 B (62.1%) | +64 B / +1,748 B |
| Wokwi Extended, compiled only | 53,432 B (16.3%) | 898,338 B (45.7%) | +48 B / +7,516 B |

Both Basic targets built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.
Basic images are ready and build overrides are clear.

### Step 31.1 indoor temperature acquisition

Step 31.1 is complete. The user reported that all 11 manual Wokwi acceptance
tests passed. Final review used `main` at `0d99f51` with the Step 31.1 changes
applied. Both profiles use schema 15 and the agreed defaults. A core 0 task
publishes retained measurements from the Production MAX6675 or the Wokwi ADC
and fault controls. Physical validation remains scheduled for Step 32.
[Manual checks](DEVELOPMENT.md#indoor-temperature-manual-checks)

Focused host checks passed using the monitor, protocol decoder, simulator mapping,
event queue and dispatcher, and configuration serializer. Coverage included
zero, conversion timing, failure and retry boundaries, stale readings, disable
and re-enable, timer rollover, retained replacement, and schema 14 migration of
both baseline profiles with lossless schema 15 round trips.

| Firmware | Static RAM | App Flash | Change from Step 30.4 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,276 B (20.5%) | 1,240,458 B (63.1%) | +56 B / +2,268 B |
| Wokwi Basic | 65,972 B (20.1%) | 1,222,218 B (62.2%) | +56 B / +2,032 B |
| Wokwi Extended, compiled only | 53,488 B (16.3%) | 902,066 B (45.9%) | +56 B / +3,728 B |

Both Basic profiles built with `pio run -e esp32dev -e esp32dev_wokwi`.
Production Basic was rebuilt with `pio run -e esp32dev` after a logging correction.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in a separate build directory.
The regular build directories contain Basic firmware and diagnostic overrides are clear.

### Step 31.2 indoor temperature view regression coverage

Step 31.2 is complete. All five manual Wokwi acceptance tests passed. Final
review used `main` at `27e8e33` with the Step 31.2 changes applied. Step 31.1
already satisfied the functional indoor view requirements. Step 31.2 adds two diagnostics with framebuffer comparisons. The
delivery test checks retained replay to a late subscriber, successive readings
including zero, invalid and unavailable states, recovery, and the configured
house icon and colours. The scrolling test uses a four-digit Fahrenheit
reading within the MAX6675 range and verifies progress across fresh samples
with identical formatted text and restart after a visible change.

Both new tests passed in the focused host harness. Wokwi Extended compiled with
`pio run -e esp32dev_wokwi` and `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`
in the isolated build directory. It used 53,488 B static RAM (16.3%) and
904,374 B application Flash (46.0%), unchanged RAM and 2,308 B more Flash than
Step 31.1. The full diagnostics suite was not executed. Production code,
schema 15 and Basic build inputs are unchanged. The standard firmware images
remain Basic and build overrides are clear.

Measurement freshness remains owned by the acquisition service. Step 31.4
will consider acquisition task liveness, including how to detect a producer
that stops publishing, and whether to centralise measurement freshness handling.

### Step 31.3 temperature sensor menu and formatting preferences

Step 31.3 is complete. Final review used `main` at baseline `447685f` with
the Step 31.3 changes applied. Format replaced Time and contains Time Format and
Temperature Unit. Sensors adds Temperature after Presence and Ambient Light.
The Temperature submenu provides an Enabled editor and a retained live
reading. The live screen displays up to two decimal places and an explicit unit,
or OFF, UNAVAILABLE, INVALID or STALE. The acquisition service and sensor
events continue to use Celsius.

Schema 16 consolidates units under `display.temperatureUnit` and migrates
the prior indoor preference. Confirmed settings reach the views without
waiting for a measurement and save through the existing deferred transaction.

Focused host checks passed for menu navigation and cancellation, retained
live readings and their statuses, scroll continuity, immediate updates in
both views, acquisition disablement and recovery, schema migration and
round trips for both profiles, and presence interaction override timing.

Production Basic and Wokwi Basic built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended built with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
Basic is installed in the normal build paths and the overrides are clear.

| Firmware | Static RAM | App Flash | Change from Step 31.2 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,324 B (20.5%) | 1,243,194 B (63.2%) | +48 B / +2,736 B |
| Wokwi Basic | 66,036 B (20.2%) | 1,224,994 B (62.3%) | +64 B / +2,776 B |
| Wokwi Extended, compile only | 53,536 B (16.3%) | 910,910 B (46.3%) | +48 B / +6,536 B |

All 26 manual Wokwi acceptance tests passed. Separately, the isolated
LittleFS persistence regression compiled in Extended. That automated fixture
still requires device-side execution.
[Manual checks](DEVELOPMENT.md#temperature-settings-manual-checks)

### Step 31.4.2 coalesced presence transitions

Step 31.4.2 is complete. Final review used `main` at baseline `9ef1e4f` with
the Step 31.4.2 changes applied. A present report could previously be
replaced by absence before dispatch, leaving the display timer anchored to an
expired earlier interval. The producer now attaches a wrapping transition
generation and continuous absence start. The controller recognises the new
interval and preserves a later local renewal. The ESP32 payload grew from
16 to 24 bytes within the existing 64-byte capacity. Schema 16 and the fixed
32-slot queue allocation remain unchanged.

Nine focused host checks passed, including deterministic queue replacement in
DIMMED and OFF, retained replay, local renewal, observation epochs and rollover,
gesture routing, and display presentation suspension.

Both Basic targets built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in the isolated build
directory. The standard build paths contain Basic firmware and overrides are clear.

| Firmware | Static RAM | App Flash | Change from Step 31.3 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,348 B (20.6%) | 1,243,398 B (63.2%) | +24 B / +204 B |
| Wokwi Basic | 66,060 B (20.2%) | 1,225,246 B (62.3%) | +24 B / +252 B |
| Wokwi Extended, compile only | 53,560 B (16.3%) | 913,358 B (46.5%) | +24 B / +2,448 B |

All 15 manual Wokwi acceptance tests passed.
[Manual checks](DEVELOPMENT.md#presence-transition-manual-checks)

### Independent technical review findings

| Finding | Status |
| --- | --- |
| P2 Presence transition loss through coalescing | Resolved in Step 31.4.2. The focused host regression coalesces a present-to-absent transition following expired absence and verifies the corrected deadline in DIMMED and OFF. |
| P2 Configuration ownership and REST concurrency | Owner-side configuration concurrency prerequisite resolved in Step 33.2. HTTP binding, bounded handler waits, read-only runtime snapshots and later JSON Merge Patch validation remain upcoming. |
| P3 Loop scrolling completion | Resolved in Step 31.4.4. Cumulative sampled coverage passed focused host checks and manual Wokwi acceptance. |
| Measurement freshness and acquisition task liveness | Measurement freshness resolved in Step 31.4.3, including producer silence and late retained delivery. Task liveness diagnosis and recovery remain open. |

### Step 31.4.3 shared measurement freshness

Step 31.4.3 is complete. Final review used `main` at baseline `fec1e9c` with
the Step 31.4.3 changes applied. The display dispatcher expires retained
measurements for indoor temperature, weather, ambient light and presence. No
new task, event type or queue allocation is required. Weather includes the
provider's remaining lifetime rather than starting a new timeout at dispatch.
Schema 16 and both hardware profiles are unchanged. Payload sizes on ESP32 are
16 B indoor, 40 B weather, 16 B ambient and 24 B presence, all within 64 B.

Eight focused host checks passed. The new dispatcher regression covers all four
streams, stale rendering, late replay, duplicate suppression, rollover, disabled
and invalid states, threshold changes, queued refresh ordering and recovery.
The existing acquisition, scrolling, brightness and presence coalescing checks
also passed. The display loop runs expiry independently of whether a frame renders.

Production and Wokwi Basic built with `pio run -e esp32dev -e esp32dev_wokwi`.
Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated directory.

| Firmware | Static RAM | App Flash | Change from Step 31.4.2 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,404 B (20.6%) | 1,245,190 B (63.3%) | +56 B / +1,792 B |
| Wokwi Basic | 66,116 B (20.2%) | 1,226,994 B (62.4%) | +56 B / +1,748 B |
| Wokwi Extended, compile only | 53,624 B (16.4%) | 922,826 B (46.9%) | +64 B / +9,468 B |

All 20 manual Wokwi acceptance tests passed. Both normal build paths contain
Basic firmware, and diagnostic overrides are clear. Task liveness diagnosis
and recovery remain outside this change.
[Manual checks](DEVELOPMENT.md#shared-measurement-freshness-manual-checks)

### Step 31.4.4 loop scrolling completion

Step 31.4.4 is complete. Final review used `main` at baseline `886242d` with
the Step 31.4.4 changes applied. A contiguous prefix previously lost
already presented ranges beyond a gap. Loop completion now accumulates
disjoint column coverage, counts both visible copies at a wrap and excludes
the blank gap. One display-owned tracker contains a 192-byte bitset and a
two-byte uncovered count. The maximum is 1,529 columns. Unsupported widths
stay incomplete and use the existing duration cap. Schema 16 is unchanged.

Eight focused host checks passed, including the 67-column defect, multiple
gaps filled across loops, repeat suppression, gap exclusion, configuration and
content resets, maximum and unsupported widths, activation latching, pause
continuity through settings, brightness and presence, once and bounce,
duration policies, and indoor temperature scroll continuity.

Production and Wokwi Basic built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
Both standard firmware paths contain Basic images with build overrides clear.

| Firmware | Static RAM | App Flash | Change from Step 31.4.3 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 67,660 B (20.6%) | 1,245,522 B (63.4%) | +256 B / +332 B |
| Wokwi Basic | 66,356 B (20.3%) | 1,227,286 B (62.4%) | +240 B / +292 B |
| Wokwi Extended, compile only | 53,864 B (16.4%) | 925,862 B (47.1%) | +240 B / +3,036 B |

All 18 manual Wokwi acceptance tests passed. The temporary Wokwi manual-view
timeout was restored to the profile default of 4,000 ms.
[Manual checks](DEVELOPMENT.md#loop-completion-manual-checks)

### Step 31.4.5 final technical review and milestone closure

Step 31.4.5 and Step 31 are complete. The source-only review used committed
`main` at `b2768453051c954304d9d739281536eafdca02df` and covered Steps 31.4.2?31.4.4.
No blocking correctness defect was identified. Step 32 physical hardware
integration and validation is temporarily deferred while delivery is pending.
Step 33 is next in execution order.

The presence producer records interval identity before coalescing. The display
task applies queued snapshots before expiring retained measurements. Stale
presence fails open, and a new producer epoch restores a fresh inactivity
interval while preserving any later local renewal. Expiry and recovery reach
temperature views while rendering is suspended. The content on the next rendered
frame determines whether incomplete loop coverage must reset. One display-owned
tracker preserves coverage across settings, brightness overlays and presence OFF.
The reviewed changes add no queue allocation, configuration writer, cross-task
configuration snapshot access or measurement persistence.

| Step | Manual Wokwi acceptance | Step 31.4 focused host checks |
| --- | ---: | ---: |
| 31.1 | 11/11 | |
| 31.2 | 5/5 | |
| 31.3 | 26/26 | |
| 31.4.2 | 15/15 | 9/9 |
| 31.4.3 | 20/20 | 8/8 |
| 31.4.4 | 18/18 | 8/8 |
| **Total** | **95/95** | **25/25** |

These are recorded results. Wokwi Extended was compile-only. Closure did not
rebuild firmware or repeat testing.

| Firmware | Static RAM used | Static RAM budget remaining | App Flash used | Change from Step 31.3 (RAM / Flash) |
| --- | ---: | ---: | ---: | ---: |
| Production Basic | 67,660 B (20.6%) | 260,020 B | 1,245,522 B (63.4%) | +336 B / +2,328 B |
| Wokwi Basic | 66,356 B (20.3%) | 261,324 B | 1,227,286 B (62.4%) | +320 B / +2,292 B |
| Wokwi Extended, compile only | 53,864 B (16.4%) | 273,816 B | 925,862 B (47.1%) | +328 B / +14,952 B |

Static headroom is the unused portion of the 327,680 B build-time RAM budget.
Actual runtime heap, largest contiguous free block, task stack headroom and
fragmentation require Step 32 measurements.

Both profiles retain schema 16 and Basic diagnostics as the default. The Wokwi
manual view timeout remains 4,000 ms. Step 33 REST prerequisites and service
liveness diagnosis and recovery remain open.

### Deferred to Step 32 physical hardware validation

Use the annotated `step-31-complete` tag at
`af66168f25f783aa5212a663103d5342e1f2d716` as the pre-REST baseline for
physical hardware validation and runtime resource measurements.

- Physical MAX6675 protocol and conversion timing, electrical behaviour and wiring,
  open thermocouple detection, and measurement accuracy.

- Physical LD2410C UART communication, radar performance and electrical validation.

- Physical BH1750 operation, alternate address, conversion timing, I²C timeout
  and electrical fault recovery.
- Native LittleFS and NVS interruption recovery on disposable storage.
- Native credential absence verification.
- Actual electrical power interruption testing.
- Investigation of peak allocations at the minimum free-heap point.
- Complete runtime heap and task stack measurements.
- Long-running stability and heap fragmentation assessment.

The consolidated [Step 32 checklist](ROADMAP.md#step-32-physical-hardware-validation-milestone)
also covers matrix integration, power, physical buttons, networking and OTA.
These checks are outstanding. The host-modeled failures and simulator measurements
are recorded separately from physical hardware evidence.

## Step 27.3.1 clock presentation and availability

Both clock formats use the same stationary numeric HH:MM layout. Schema 9 uses
one AUTO, MANUAL or OFF mode per view. The sequence retains ordering and duration.
Setting an unlisted view to AUTO appends its compiled default slot through the
same transaction. Wokwi's scrolling text is MANUAL, and the compiled reset defaults
retain their Step 27.3 behavior.

The 19 passing Step 27.3.1 checks cover mode changes and persistence, fallback selection while settings
or an overlay is active, and stationary clock rendering around noon and midnight.
[Menu checks](DEVELOPMENT.md#settings-menu-checks)

### Comparison with earlier releases

| Firmware | RAM vs. Step 27.2 | Flash vs. Step 27.2 | RAM vs. final Step 26.4 | Flash vs. final Step 26.4 |
| --- | ---: | ---: | ---: | ---: |
| Production Basic | -160 B | +9,796 B | +216 B | +19,676 B |
| Wokwi Basic | -160 B | +9,804 B | +216 B | +19,684 B |
| Wokwi Extended | -168 B | +19,416 B | +168 B | +34,584 B |

The Step 26.4 baseline includes the temporary AUX reboot change.

### Step 27.3.1 validation

The firmware profiles used schema 9 LittleFS images built with
`pio run -e esp32dev -t buildfs` and `pio run -e esp32dev_wokwi -t buildfs`.
Both Basic targets passed `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi`, using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in the isolated
`.pio/step241-extended` build directory. Extended and Full diagnostics were not
executed. The normal Wokwi flash manifest points to Basic and no overrides remain.

| Firmware | Static RAM | App Flash | Change from Step 27.3 |
| --- | ---: | ---: | --- |
| Production Basic | 64,340 B (19.6%) | 1,189,646 B (60.5%) | RAM ?200 B, Flash +3,232 B |
| Wokwi Basic | 64,340 B (19.6%) | 1,189,810 B (60.5%) | RAM ?200 B, Flash +3,252 B |
| Wokwi Extended | 52,296 B (16.0%) | 848,278 B (43.1%) | RAM ?200 B, Flash +7,388 B |

The targeted host check passed both deployable JSON profiles, schema 8 migration,
mode serialization and rejection of unknown modes, manual fallback selection and
clock hour conversion. The Extended fixtures also cover frame rendering and
atomic insertion with deferred persistence. Source review and `git diff --check` passed.

## Step 27.3 production menu

Step 27.3 introduced production Display, Views, Time and System settings along
with Restart and protected Factory Reset. Step 27.3.1 superseded its clock
presentation and availability model. The schema 8 build figures below are retained
for historical comparison.

Restart flushes confirmed settings and pending brightness changes before rebooting.
The temporary AUX reboot still bypasses this flush. Factory Reset restores compiled
profile defaults, clears application Wi-Fi credentials and discards deferred saves.
A durable NVS marker allows boot to complete an interrupted reset before normal
configuration or networking starts. Physical provisioning remains deferred.

### Step 27.3 validation

Both schema 8 LittleFS images built with `pio run -e <environment> -t buildfs`.
Production and Wokwi Basic built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
Extended and Full diagnostics were not executed. Normal firmware is Basic.

| Firmware | Static RAM | App Flash |
| --- | ---: | ---: |
| Production Basic | 64,540 B (19.7%) | 1,186,414 B (60.3%) |
| Wokwi Basic | 64,540 B (19.7%) | 1,186,558 B (60.4%) |
| Wokwi Extended | 52,496 B (16.0%) | 840,890 B (42.8%) |

Targeted host checks passed for settings bindings, midnight and noon formatting,
IPv4 rendering values, and confirmation gestures. Both profile JSON files were
compared against the baseline to verify all existing values were preserved.
Source review and `git diff --check` passed.

All 23 manual Wokwi validation items passed. Physical ESP32 validation remains outstanding.
[Menu checks](DEVELOPMENT.md#settings-menu-checks)
[Reset recovery](CONFIGURATION.md#factory-reset-and-restart)

## Step 27.2 validation

Both filesystem images were generated with `pio run -e <environment> -t buildfs`.
Production and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
Extended and Full diagnostics were not executed. Normal firmware remains Basic.

| Firmware | Static RAM used and change from Step 27.1 | App Flash used and change from Step 27.1 |
| --- | ---: | ---: |
| Production Basic | 64,500 B (19.7%, +200 B) | 1,179,850 B (60.0%, +6,144 B) |
| Wokwi Basic | 64,500 B (19.7%, +200 B) | 1,180,006 B (60.0%, +6,140 B) |
| Wokwi Extended | 52,464 B (16.0%, +144 B) | 828,862 B (42.2%, +7,576 B) |

Host checks passed for editor bounds, confirmation, cancellation, duplicate
submission and stale-result handling, and schema 7 editing-color compatibility.
A storage stub exercised the production ConfigurationManager's targeted application,
conflict rejection, brightness isolation, coalesced persistence, retry and reload.
The Extended build includes isolated LittleFS regression fixtures for device testing.

The user confirmed successful manual validation of Step 27.2. Physical ESP32 validation remains open. [Settings editor checks](DEVELOPMENT.md#settings-editor-checks)

## Step 27.1 validation

Schema 7 LittleFS images were built with `pio run -e <environment> -t buildfs`.
Production and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
Extended and Full diagnostics were not executed. The default firmware artifacts are Basic.

| Firmware | Static RAM used and change from Step 26.4 | App Flash used and change from Step 26.4 |
| --- | ---: | ---: |
| Production Basic | 64,300 B (19.6%, +176 B) | 1,173,706 B (59.7%, +3,736 B) |
| Wokwi Basic | 64,300 B (19.6%, +176 B) | 1,173,866 B (59.7%, +3,740 B) |
| Wokwi Extended | 52,320 B (16.0%, +192 B) | 821,286 B (41.8%, +7,592 B) |

Host checks passed for menu navigation and stack bounds, contextual gesture routing,
rendering and scrolling, timeout and rollover, explicit Exit, both deployable profiles,
menu configuration round-trip, timeout validation, and schema 6 migration. The host
used the production navigation, settings view, rendering and serializer code.

The user confirmed successful manual Wokwi validation of Step 27.1. Physical ESP32 validation remains open. [Settings menu checks](DEVELOPMENT.md#settings-menu-checks)

## Step 26.4 validation

Production and Wokwi Basic passed using `pio run -e esp32dev` and
`pio run -e esp32dev_wokwi`. Wokwi Extended passed compilation in
`.pio/step241-extended` using `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`.
Neither Extended nor Full diagnostics were executed. The normal firmware is Basic.

| Firmware | Static RAM used and change from Step 26.3 | App Flash used and change from Step 26.3 |
| --- | ---: | ---: |
| Production Basic | 64,124 B (19.6%, +432 B) | 1,169,870 B (59.5%, +4,408 B) |
| Wokwi Basic | 64,124 B (19.6%, +432 B) | 1,170,030 B (59.5%, +4,404 B) |
| Wokwi Extended | 52,128 B (15.9%, +432 B) | 813,370 B (41.4%, +6,176 B) |

Host checks passed for adjustment math, button gesture routing, overlay timing and
rendering, deferred saves, retry and in-progress update handling, both deployable
profiles, brightness round-trip serialization, and schema 5 migration. The isolated
persistence regression also compiles a brightness patch and reload check.

The user confirmed successful manual Wokwi validation of brightness adjustment, the
feedback overlay, and persistence across AUX software reboots. Physical validation remains open. [Brightness feedback checks](DEVELOPMENT.md#brightness-feedback-checks)

### Temporary AUX reboot

Both Basic profiles rebuilt successfully with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build directory.
The focused host check passed for a single AUX long-press action, a held input across
startup, and an unassigned short press. The temporary shortcut remains available for persistence checks.

| Firmware | Static RAM | App Flash |
| --- | ---: | ---: |
| Production Basic | 64,124 B | 1,169,970 B |
| Wokwi Basic | 64,124 B | 1,170,126 B |
| Wokwi Extended | 52,128 B | 813,694 B |

## Step 26.3 validation

Production and Wokwi Basic passed for `esp32dev` and `esp32dev_wokwi` using
`pio run -e esp32dev -e esp32dev_wokwi`. Wokwi Extended compiled with `pio run -e esp32dev_wokwi`
using `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and an isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. Extended and Full diagnostics were
not executed. Basic remains in the normal build directory and overrides are unset.

| Firmware | Static RAM used and change from Step 26.2 | App Flash used and change from Step 26.2 |
| --- | ---: | ---: |
| Production Basic | 63,692 B (19.4%, +552 B) | 1,165,462 B (59.3%, +5,120 B) |
| Wokwi Basic | 63,692 B (19.4%, +552 B) | 1,165,626 B (59.3%, +5,124 B) |
| Wokwi Extended | 51,696 B (15.8%, +536 B) | 807,194 B (41.1%, +12,852 B) |

Host checks passed for deterministic alignment and scrolling, one-pixel overflow,
delays, speed, loop gap, timer rollover, content and configuration resets, viewport
clipping and composite glyph measurement. Following manual feedback, the scrolling view
now uses the common presentation path, and legacy speed is handled during schema migration.
The view regression covers oversized right-aligned clip with bounce selected, generic
bounce and reactivation, and static text that fits. The host verified that schema 5
honors explicit scrolling presentation, rejects the obsolete speed property, and
migrates scrolling configurations from schemas 1 through 4. The user confirmed
successful manual Wokwi validation, including the ScrollingTextView correction.

### Manual Basic Wokwi checks

Use a temporary copy of the Wokwi configuration. Enable the scrolling sequence entry
and give it at least 10000 ms. In `display.views.scrolling`, set `text` to `1234.,`
and `scrollMode` to `bounce`. This text is 28 pixels wide on the 27-pixel matrix.
With `overflow: "clip"` it should stay static at the configured alignment. Change
overflow to `scroll` and rebuild. With the default speed and delays it should hold
the left edge for one second, move one pixel, hold for one second, then return.
Use a longer string for easier observation of the moving phases.

Use a short string to check that left, center and right alignments stay still even with
scroll overflow. Use a longer string to check clipping and the once and loop modes.
Leave and return to the view to confirm the start delay resets. Restore the deployable
configuration and rebuild Basic after testing. Close and reopen the simulator tab after
each rebuild.

## Step 26.2 validation

Production and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended passed compile-only with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and the isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. The normal firmware artifacts are Basic
and the temporary overrides were cleared.

| Firmware | Static RAM used (327,680 bytes) | App Flash used (1,966,080 bytes) |
| --- | ---: | ---: |
| Production Basic | 63,140 bytes (19.3%) | 1,160,342 bytes (59.0%) |
| Wokwi Basic | 63,140 bytes (19.3%) | 1,160,502 bytes (59.0%) |
| Wokwi Extended | 51,160 bytes (15.6%) | 794,342 bytes (40.4%) |

Host checks passed for both deployable files, migrations from versions 1 through 3,
appearance round-tripping, brightness bounds, and framebuffer rendering. The rendering
check covered a blinking colon, scrolling text, unavailable outdoor temperature, the
settings background and the power pipeline's zero-brightness result.

The user confirmed successful manual Wokwi validation of Step 26.2.

## Deferred stability investigation

During a Wokwi run of approximately eight real-world hours, simulator elapsed time reached
379 minutes and 46.511 seconds. The displayed time lagged actual time by approximately
94 minutes. The last visible NTP synchronization was at 02:51. Outdoor temperature showed
unavailable data (`--°`), and all serial traces stopped appearing. Clock advancement,
automatic cycling and manual navigation continued to work.

Simulator timing is a plausible explanation for the clock discrepancy. Network recovery
and missing serial output remain unexplained. Revisit during long-running physical ESP32
validation.

## Step 26.1 validation

Production and Wokwi Basic passed with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended passed compile-only with `pio run -e esp32dev_wokwi` using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and the isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. The normal build directory contains Basic
artifacts. Temporary diagnostic overrides were cleared.

| Firmware | Static RAM used (327,680 bytes) | App Flash used (1,966,080 bytes) |
| --- | ---: | ---: |
| Production Basic | 63,084 bytes (19.3%) | 1,158,550 bytes (58.9%) |
| Wokwi Basic | 63,084 bytes (19.3%) | 1,158,698 bytes (58.9%) |
| Wokwi Extended | 51,104 bytes (15.6%) | 786,266 bytes (40.0%) |

Host checks passed for the two deployable profiles, v1 and v2 migration, manual timeout
validation, and automatic versus manual sequence selection. Extended regression tests
were compiled without execution.

Historical schema 3 manual procedure. In a test copy of that configuration, set one
enabled entry's duration to zero, leave one entry disabled and retain an enabled entry
with a positive duration. Verify automatic skip, SELECT access, wraparound and timeout
restart after repeated taps. Check that expiry returns to the first automatic entry,
that a sole automatic entry stays active, and that opening and closing settings restarts
automatic cycling. Restore the normal configuration after the check.

## Step 26 validation

Wokwi Extended compiled with `pio run -e esp32dev_wokwi`, using
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and the isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. Both overrides were cleared before restoring
Basic with `pio run -e esp32dev -e esp32dev_wokwi`. Extended was compiled only.

| Firmware | Static RAM used (327,680 bytes) | App Flash used (1,966,080 bytes) |
| --- | ---: | ---: |
| Production Basic | 63,076 bytes (19.2%) | 1,157,962 bytes (58.9%) |
| Wokwi Basic | 63,076 bytes (19.2%) | 1,158,070 bytes (58.9%) |
| Wokwi Extended | 51,096 bytes (15.6%) | 783,846 bytes (39.9%) |

Host checks passed for disabled-entry skipping, sequence wraparound, entry duration selection
and centered `SET` rendering with the 5 x 7 font. The focused sequence regression is included
in Extended for manual execution. Simulator and hardware interaction checks remain open.

### Historical Step 26 manual checks

Use a Wokwi configuration with at least two enabled views and one disabled entry. In a
fresh Basic session, tap SELECT to advance immediately. Check that disabled entries are
skipped, the sequence wraps, and the next automatic transition waits for the
new entry's configured duration. Hold SELECT for at least three seconds to open centered
`SET`. Wait longer than a normal view duration and tap SELECT to check that the modal
stays active. Release and long-press again to return to the first enabled entry. PLUS,
MINUS, SET and AUX have no assigned action.

## Step 25 validation

Production and Wokwi Basic compiled with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi`, with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and an isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. The final build used the normal Basic settings.

| Firmware | Static RAM used (327,680 bytes) | App Flash used (1,966,080 bytes) |
| --- | ---: | ---: |
| Production Basic | 63,068 bytes (19.2%) | 1,157,310 bytes (58.9%) |
| Wokwi Basic | 63,068 bytes (19.2%) | 1,157,494 bytes (58.9%) |
| Wokwi Extended | 51,088 bytes (15.6%) | 782,798 bytes (39.8%) |

The Basic button task allocates its 4,096-byte stack at startup.

The standalone host timing regression passed for startup-held input, independent debouncing,
short press, one-shot long press and auto-repeat. A source check matched all five Wokwi
pushbuttons and their ground connections to BoardConfig. The full Extended suite was compiled
only. [Basic Wokwi button checks](HARDWARE.md#manual-button-validation) and physical input
validation remain open.

## Step 24.1 build evidence

Step 24.1 increases each app slot from 1,280 to 1,920 KiB and reduces LittleFS to
128 KiB. NVS, OTA data and the core dump partition retain their addresses and sizes.
The host LittleFS packer confirmed that three 16 KiB configuration files fit in the
new image. A host check also exercised automatic rebuild of a stale-size image,
reuse of a matching image and rejection of an incorrectly sized regenerated image.

Built each profile with `pio run -e <environment> -t buildfs` followed by
`pio run -e <environment>`. Extended used `DIAGNOSTICS_LEVEL=1` in an isolated build directory.
The compiled partition tables match, and each LittleFS image is 131,072 bytes.

| Step 24.1 build | Flash used | App slot used | Flash remaining |
| --- | ---: | ---: | ---: |
| Production Basic | 1,156,302 bytes | 58.8% | 809,778 bytes |
| Wokwi Basic | 1,156,462 bytes | 58.8% | 809,618 bytes |
| Wokwi Extended | 781,810 bytes | 39.8% | 1,184,270 bytes |

Extended compiled without execution. The default build directories contain Basic firmware
with the new layout. Wokwi runtime and physical migration validation remain manual.

The temperature view separation on `main` at `914a379` keeps the renderer shared. Outdoor
listens for `WeatherChanged`. Indoor initially used a simulated reading and now consumes
acquisition events as of Step 31.1.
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

## Step 33.2 configuration ownership

Step 33.2 is complete. Final review used `main` at baseline `8d8cb65` with
the Step 33.2 changes applied. The Arduino loop owns snapshots,
boot-scoped revision checks, atomic acceptance and the existing five-second
deferred save. A bounded mailbox holds one request or result through claim,
completion or cancellation. A claimed timeout has an unknown outcome.
The display task receives live settings through the existing FIFO event.
Startup service changes report restart required. Schema 16 and both profiles
are unchanged. No HTTP server or authentication was added.
Focused host checks passed for mailbox contention and timeout states, owner
snapshots and scoped revision conflicts, atomic validation, no-op edits, runtime
handoff status, background and brightness conflicts, and deferred persistence
with failure, retry and a newer edit. The host storage double also verified
that factory reset rejects a pre-reset revision.

ESP32 debug type sizes are 32 B for the mailbox, 3,160 B for the single
caller-allocated exchange and 3,104 B for the existing configuration type.
An edit also uses one bounded candidate and validation buffer on the owner.
Two 964 B service configuration copies preserve startup and saved state.
These sizes are allocation budgets. Runtime heap and stack headroom still
require measurement.

Both Basic targets passed `pio run -e esp32dev -e esp32dev_wokwi`.
Production Basic was restored with `pio run -e esp32dev` after filesystem
preparation. Wokwi Extended compiled in the isolated build directory with
`pio run -e esp32dev_wokwi` and `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`.
Basic overrides are clear.

| Firmware | Static RAM | App Flash | Change from tagged Step 31 (RAM / Flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 69,636 B (21.3%) | 1,249,010 B (63.5%) | +1,976 B / +3,488 B |
| Wokwi Basic | 68,332 B (20.9%) | 1,230,638 B (62.6%) | +1,976 B / +3,352 B |
| Wokwi Extended, compile only | 55,840 B (17.0%) | 929,478 B (47.3%) | +1,976 B / +3,616 B |

All 15 manual Wokwi acceptance tests passed. Finalisation
used the recorded builds and host results. Wokwi retains the 4,000 ms manual
view timeout in both the JSON profile and LittleFS image.

[Manual regression checklist](DEVELOPMENT.md#configuration-owner-manual-regression-checks)

## Step 33.3 native HTTP and read-only REST

Implementation uses `main` baseline `161185a`. The five GET routes are available
only in an opted-in Wokwi Basic build. Production access stays disabled. The
Wi-Fi task manages the listener and the display task publishes coherent
runtime and sensor snapshots. Configuration still uses the Arduino owner
mailbox. Schema 16, hardware profiles and the Step 31 tag are unchanged.
Focused host checks passed for system, display, sensor and diagnostics JSON,
stale and zero readings, route lookup, ETag formatting, owner mailbox contention
and timeout lifetime, coherent configuration JSON and credential exclusion.
The opted-in listener uses a 6,144 B task stack, two client sessions and
bounded I/O and owner waits. Manual results and headroom measurements follow.

Build validation used `pio run -e esp32dev -e esp32dev_wokwi` for Basic.
The Extended compile used `pio run -e esp32dev_wokwi` in an isolated build
directory with `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`.
The opt-in build used the same Wokwi target with
`PLATFORMIO_BUILD_SRC_FLAGS=-D MATRIX_CLOCK_WOKWI_HTTP_DEV=1`.

| Firmware | Static RAM | App Flash | Change from Step 33.2 (RAM / Flash) | Change from tagged Step 31 (RAM / Flash) |
| --- | ---: | ---: | ---: | ---: |
| Production Basic | 69,636 B (21.3%) | 1,249,006 B (63.5%) | 0 B / −4 B | +1,976 B / +3,484 B |
| Wokwi Basic | 68,332 B (20.9%) | 1,230,634 B (62.6%) | 0 B / −4 B | +1,976 B / +3,348 B |
| Wokwi Extended, compile only | 55,840 B (17.0%) | 938,350 B (47.7%) | 0 B / +8,872 B | +1,976 B / +12,488 B |
| Wokwi Basic, HTTP opt-in | 68,788 B (21.0%) | 1,273,810 B (64.8%) | +456 B / +43,172 B | +2,432 B / +46,524 B |

The opt-in row compares against Wokwi Basic from each baseline and predates
the persistence memory correction.
[Manual checklist](DEVELOPMENT.md#wokwi-read-only-http-manual-checks)

### Step 33.3 persistence memory correction

Verified on `main` at `161185a6dbf065da3456606a4de4455d721a2061` with the
existing uncommitted HTTP implementation. The reported Wokwi observation was
153,080 B free before listener activation and repeated storage result 11
with the listener running and forwarding disabled. The Basic observation
was 153,960 B free after initialization and successful location persistence.
The samples were taken at different points. The original failed allocation remains unconfirmed. Manual acceptance
confirmed persistence works in the tested scenarios.

Saving previously reserved 16,384 B for serialized bytes. Verification
reserved two 16,384 B buffers at once, plus one JSON document. The new
save allocates the exact pretty output. Verification keeps one exact-size
compact buffer and compares the actual output byte for byte as it is emitted.
For the shipped configurations, the production codec measured 7,513 B pretty
and 4,541 B compact for Production, and 7,524 B pretty and 4,552 B compact
for Wokwi. Wokwi serialization byte storage drops by 8,860 B during save and
28,216 B during verification. A single JSON document can still overlap each
output buffer. Allocator overhead, the typed configuration and load buffers,
and concurrent task allocations are additional.

Storage result 11 can arise from the committed-file inspection object,
staged or reset read-back object, file input buffer, load candidate, parser
JSON allocation, parser candidate, or serialization byte buffer. The old
comparison introduced a second serialization-buffer allocation as well.
Save-side JSON construction failure continues to surface as serialization
failure. Failure diagnostics now report the allocation context, requested
bytes, free internal heap, minimum free internal heap and largest free block.

The opted-in listener retains a 6,144 B stack, two session slots, native
server bookkeeping and the fixed runtime snapshot. Configuration exchanges,
route JSON and response bodies are allocated in handlers on demand. An idle
listener creates none of those request allocations. The geocoding response
and its TLS objects go out of scope before the resolution is sent to the
configuration owner. The following weather fetch can overlap persistence on
the separate weather task and can hold TLS buffers and a response body of up
to 16,385 B. No change to task ordering or listener allocation budgets was
needed to remove the storage buffers.

Focused Windows host checks used the production codec and storage code with
an in-memory filesystem double. They passed staging and reload, equal and
unequal canonical bytes, 16,384 B input and 16,385 B rejection, serialization
bounds failure, injected pretty and compact output allocation failures,
promotion failure and recovery, and factory-reset read-back. Separate host
checks covered the configuration mailbox and coherent snapshots. These checks
do not measure ESP32 heap fragmentation or physical LittleFS behavior.

The normal Basic builds used `pio run -e esp32dev -e esp32dev_wokwi -j 8`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi -j 8`, an isolated
`PLATFORMIO_BUILD_DIR=.pio/step333-extended`, and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`. The HTTP build uses
`.pio/step333-http` and `-D MATRIX_CLOCK_WOKWI_HTTP_DEV=1` with the same target.
No Extended or Full suite or automated Wokwi session ran.

| Firmware | Static RAM before and after | App flash before | App flash after | Change |
| --- | ---: | ---: | ---: | ---: |
| Production Basic | 69,636 B | 1,249,006 B | 1,251,210 B | +2,204 B |
| Wokwi Basic | 68,332 B | 1,230,634 B | 1,232,778 B | +2,144 B |
| Wokwi Extended, compile only | 55,840 B | 938,350 B | 943,506 B | +5,156 B |
| Wokwi HTTP development | 68,788 B | 1,273,810 B | 1,278,254 B | +4,444 B |

All four builds passed. The Wokwi manifest points to the normal Basic
artifacts and the build overrides are clear. Host owner regressions also
passed revision conflicts, deferred-save retry and stale pre-reset revision
rejection. The ESP32 compiler measured `ApplicationConfig` at 3,104 B and
`ValidationResult` at 3,608 B. The load and decode lifetime is unchanged.

[Manual persistence and heap checks](DEVELOPMENT.md#wokwi-http-persistence-and-heap-checks)

### Step 33.3 manual acceptance and runtime measurements

The reported manual Wokwi acceptance was **10 groups passed, zero failed, one
deferred**. Tests covered listener startup with forwarding disabled, weather
location persistence, weather retrieval, and menu changes persisted across
restart. Forwarding enabled all five GET routes (system, config, display,
sensors and diagnostics). An unknown endpoint returned 404 with structured
JSON. Unsupported PATCH returned 405 with `Allow: GET`.

Confirmed menu changes advanced the ETag. The persistence header moved from
pending to saved with the same ETag. Fourteen consecutive configuration reads
succeeded, including during a configuration change and deferred persistence.
Dynamic indoor temperature and illumination, valid zero readings, presence
absence and recovery, simultaneous local faults with unavailable status and
null values, and recovery of all three local sensors without disrupting
weather passed. All seven display snapshots passed: manual navigation,
brightness overlay activation and dismissal, settings entry and exit, and
presence dimming and restoration.

| Capture | Free heap (B) | Reported minimum (B) | Largest free block (B) |
| --- | ---: | ---: | ---: |
| Before HTTP listener start | 117,792 | | |
| After HTTP listener start | 107,544 | | 106,484 |
| After location persistence | 49,848 | 17,132 | 32,756 |
| First weather observation | 139,880 | 50,364 | |
| REST diagnostics before repeated requests | 106,180 | 17,212 | 94,196 |
| REST diagnostics after repeated requests | 106,204 | 17,212 | 94,196 |

The listener startup samples show a net reduction of 10,248 B. Display and
weather stack headroom were 1,400 B and 2,844 B. HTTP stack headroom was
1,148 B before and 1,144 B after the requests. LittleFS used 24,576 of
131,072 B. The short request run showed no sustained heap loss or increased
fragmentation. The roughly 17 KiB low-water-mark sum warrants monitoring in
later steps. The [heap sampling notes](DEVELOPMENT.md#heap-diagnostic-semantics)
explain the capability masks and the limits on comparing the captures.

Wi-Fi disconnect and reconnect moved to Step 32 because the current simulator
setup offered no suitable test mechanism. Concurrent HTTP clients, peak overlap
with weather HTTPS and persistence, long-duration stability, physical LittleFS
and NVS, and headroom with authentication and mutations remain open.
[Physical acceptance checklist](HARDWARE.md#step-32-network-storage-and-memory-acceptance)


## Step 33.4.1 HTTP Basic authentication

Verification baseline is `main` at `1bc25c899f320c77c5bf88248da492c258200a42`
with Step 33.4.1 applied in the working tree. The five existing GET routes
and route errors share the same authentication gate. Both profiles use
`admin:admin` when no custom password is selected. The listener remains
an explicit Wokwi opt-in during this increment. Production HTTP remains
disabled and configuration retains schema 16.

The reported stall followed the display brightness initialization messages.
The previous SET+AUX branch ran immediately after that point and before
Wi-Fi and the later service starts. When both inputs were low it performed
NVS work and up to two synchronous PBKDF2 derivations before emitting a
result. The independent AUX long-press restart handler can explain the
preceding reboot. The log does not identify the exact blocking operation.
Ordinary startup now only binds the listener's references and does no
administrator credential I/O or password derivation. Existing button
gestures are unchanged. Ordinary Wokwi startup passed manual acceptance.

The Step 33.4.1 prototype used fresh salt, a versioned verifier and 100,000
PBKDF2-HMAC-SHA256 iterations. The configuration owner writes the inactive
NVS slot and checks its contents before switching the active selector.
Factory reset and its recovery verify removal of credentials and selector.
A failed selector update attempts to restore the previous selection.
Physical flash faults that also prevent rollback remain hardware validation.

Focused Windows host checks used a synchronized application path with
an in-memory NVS double and Windows Base64/BCrypt adapters. They covered
default and custom authentication, custom record reopen, rotation,
failed staging and selector updates, malformed and unreadable records,
idempotent reset, and preservation of unrelated records. On the Windows host, default verification averaged 5.3 ?s with the NVS
double. BCrypt custom derivations took approximately 94?592 ms under
build load. These timings are not target benchmarks. The HTTP
development diagnostics record per-request verification time, handler
time, heap and stack headroom. Wokwi and physical latency, heap,
largest block, and watchdog margin for custom verification remain pending.
Default-credential Wokwi results follow below.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 69,652 B | 1,256,066 B |
| Wokwi Basic | 68,348 B | 1,237,594 B |
| Wokwi Extended, compile only | 55,840 B | 953,006 B |
| Wokwi HTTP development | 68,828 B | 1,285,170 B |

Basic targets used `pio run -e esp32dev -e esp32dev_wokwi -j 10` and
single-target builds for restoration. Extended and HTTP used
`pio run -e esp32dev_wokwi -j 10` in isolated directories with
`PLATFORMIO_BUILD_SRC_FLAGS` set to `-D DIAGNOSTICS_LEVEL=1` and
`-D MATRIX_CLOCK_WOKWI_HTTP_DEV=1`, respectively. Extended compiled the
native fixture without executing it. Full was neither built nor executed.
The host parser and interrupted factory-reset fixtures passed.
Source review and `git diff --check` passed.

[Authentication contract](REST_API.md#step-3341-authentication)
[Manual acceptance](DEVELOPMENT.md#manual-wokwi-authentication-checks)


### Step 33.4.1 manual acceptance and diagnostics

All 12 Wokwi functional test groups passed.

- Normal startup, default `admin:admin` authentication, rejection of requests
  without credentials, authenticated configuration retrieval, and ten consecutive
  successful authenticated configuration requests.
- Incorrect usernames and passwords, authenticated 404 and 405 responses, all five
  authenticated GET endpoints, and malformed credentials and unauthenticated route errors.
- Cooldown after three 401 responses, subsequent 429 responses, and successful
  authentication after cooldown.
- Menu change, revision increment, saved status and persistence across Restart.
- Factory Reset restored default configuration, accepted `admin:admin`, and
  still rejected unauthenticated requests.

The user observed the full POST sequence after both Restart and Factory Reset.
Saved status and stable revision were confirmed. The pending state was not
captured in this run. Step 33.3 validated the pending-to-saved transition.

Ten consecutive configuration requests succeeded (100%). End-to-end latency
averaged about 1.159 s, with a 1.062 s minimum and a 1.436 s maximum. Individual
requests measured 105 ms for system, 1,258 ms for configuration, 127 ms for
display, 136 ms for sensors, and 140 ms for diagnostics. These are Wokwi
end-to-end measurements with the default password, which bypasses PBKDF2.

| Measurement | After ten configuration requests | After factory reset |
| --- | ---: | ---: |
| Free heap | 105,928 B | 47,328 B |
| Minimum free heap | 16,788 B | 16,216 B |
| Largest free block | 94,196 B | 18,420 B |
| Display stack headroom | 1,224 B | 1,220 B |
| Weather stack headroom | 2,856 B | 3,460 B |
| HTTP stack headroom | 760 B | 988 B |
| LittleFS used | 24,576 B | Unrecorded |

The samples represent different runtime phases and cannot establish sustained
heap loss. Reassess the 760 B HTTP stack headroom during custom verification
and mutation operations. Stack allocations were left unchanged.

The system response reported 769,155 ms after Restart and 934,614 ms after
Factory Reset. The firmware forwards `esp_timer_get_time() / 1000` directly.
ESP-IDF initializes that timer before `app_main`. The firmware does not use
a simulator clock directly. The captures do not establish the timer origin
across Wokwi software resets or the timing of each sample relative to POST.
No firmware defect was identified. Compare serial health uptime and REST
uptime immediately after the same restart in a follow-up.
[ESP-IDF timer semantics](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/system/esp_timer.html#obtaining-current-time)

Two initial authenticated configuration requests and one cooldown probe
experienced TCP resets. Ten subsequent configuration reads succeeded.
Similar failures predate authentication. Cause remains unconfirmed.
Carry this into Step 33.5 and physical validation.

Step 33.4.2 carries custom-password update and reopen, default rejection
after a custom password is set, reset back to default, PBKDF2 calibration and
HTTP headroom with cryptography and mutations. Subsequent integration and
physical checks also retain peak overlapping memory, concurrent clients,
Wi-Fi reconnection and listener lifecycle, long-running stability, and
native LittleFS and NVS validation.

Finalisation rebuilt only the isolated HTTP opt-in after correcting its
build identifier to `step-33.4.1`; the static RAM and flash totals above
still apply. The ordinary Wokwi Basic firmware and LittleFS image were
restored and temporary forwarding and build overrides were removed.
Completed regression tests were not repeated.

## Step 33.4.2 configuration mutations and administrator password change

Verified on `main` at `d07f12a9c9e6e9fc022b28b27c2b21095eaf0620` with
this increment applied in the working tree. Authenticated configuration
PATCH and password POST are available in opt-in Wokwi. Production access
remains disabled. Configuration stays on schema 16.

Focused Windows host checks passed for owner merge and typed validation,
atomic rejection, array replacement, old boot and stale revisions,
no-op timing, restart-required flags, menu conflicts, mailbox lifetime
and deferred save/retry. Wire-level host doubles exercised missing and
malformed If-Match, media type, oversized and incomplete bodies, strict
JSON tokens, cross-origin rejection, and password envelopes. The credential
fixture passed rotation, rejection of former credentials, persistence
across reopen, staged write failure and reset removal. The owner fixture
covered interrupted reset recovery. These ran with Windows transport or
storage doubles where applicable, not native ESP32 sockets or NVS.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 69,652 B | 1,256,270 B |
| Wokwi Basic | 68,348 B | 1,237,810 B |
| Wokwi Extended, compile only | 55,840 B | 958,022 B |
| Wokwi HTTP development | 68,828 B | 1,296,218 B |

Both Basic profiles passed `pio run -e esp32dev -e esp32dev_wokwi -j 10`.
The Wokwi Extended and HTTP builds used `pio run -e esp32dev_wokwi -j 10`
with isolated build directories and `PLATFORMIO_BUILD_SRC_FLAGS` of
`-D DIAGNOSTICS_LEVEL=1` and `-D MATRIX_CLOCK_WOKWI_HTTP_DEV=1`, respectively.
Extended was not executed. Full was not built or executed. No Wokwi session
ran during implementation. The normal Basic manifest and filesystem image
are restored. Source review and `git diff --check` passed.

HTTP task stack allocation is 8,192 B (+2,048 B heap at listener start).
The initial password operation used the existing 100,000-iteration work factor.
Default and custom authentication, PATCH and password operation duration,
overall handler time, heap and both task-stack minima can be sampled
during manual acceptance. Target timings, native request behavior, resource
headroom during overlap, watchdog margin and physical flash validation
remain open.
[Manual mutation checks](DEVELOPMENT.md#manual-wokwi-mutation-checks)


### Step 33.4.2 manual findings and focused correction

Group A passed effective PATCH, revision 2 ? 3, pending ? saved with
stable ETag, and an identical no-op. Group B confirmed 412, 428, 400,
422, 415, 413 and 401 in the reported negative cases. Rejected requests
left the full configuration and ETag unchanged. Two early error classes
also produced truncated responses and curl 56 with nonempty uploads.

The production merge and validator reproduced all five reported 422
responses against the checked-in Wokwi JSON. The writable-path check
blocked manual percentage, scrolling text and scrolling foreground color.
The two-server array reached the schema decoder, which requires three
canonical slots. The correction supports the three leaves, keeps manual
brightness live, and marks scrolling changes restart-required. NTP PATCH
replaces all slots and pads omitted optional entries with empty strings.
The earlier focused tests exercised approved paths and a full three-server
array, so they bypassed these two gates. The complete schema and validator
still check the resulting candidate. Owner diagnostics identify merge,
decode and validation failures, without logging patch values.

ESP-IDF session processing skips the normal purge on handler failure and
closes the socket. lwIP can reset a connection when closing with unread
receive data. This path fits the reported difference between empty and
nonempty uploads, but the simulator's TCP sequence was not captured.
Authenticated header rejections now consume at most 6,144 declared bytes
using 128 bytes of scratch space and a 500 ms deadline. Larger or incomplete
uploads can still truncate a response. Accepted-body limits are unchanged.
[ESP-IDF session processing](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_http_server/src/httpd_sess.c#L391-L410)
[lwIP close behavior](https://github.com/lwip-tcpip/lwip/blob/STABLE-2_2_0_RELEASE/src/core/tcp.c#L333-L338)

| Same-session Wokwi capture | Free heap | Minimum free heap | Largest block | HTTP stack headroom |
| --- | ---: | ---: | ---: | ---: |
| After Group A | 103,212 B | 14,632 B | 94,196 B | 2,776 B |
| After Group B | 103,204 B | 14,632 B | 94,196 B | 2,696 B |

The samples show no significant sustained loss. The HTTP stack remains
8,192 bytes. These captures predate this correction. Manual nested
acceptance and transport retest remain open.

The focused Windows host regression used the actual Wokwi JSON, owner merge
and normal codec and validator. All five patches now succeed, including the
original multi-branch no-op. Follow-up checks covered deferred flash
isolation during a location save, stable revision on persistence, invalid
nested input, and a forced candidate allocation failure that returned
resource unavailable without mutating the configuration. Transport
doubles covered bounded reads for 415 and 413, the discard cap, Expect
handling, and a slow body above the discard deadline.

| Corrected firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 70,180 B | 1,258,326 B |
| Wokwi Basic | 68,876 B | 1,239,926 B |
| Wokwi Extended, compile only | 56,368 B | 961,654 B |
| Wokwi HTTP development | 69,356 B | 1,298,586 B |

The added 528 B of static RAM retains saved and startup scrolling content,
the saved manual percentage and alignment padding. Build commands are the
same as for Step 33.4.2 above. No diagnostic suite or automated Wokwi
session ran. [Focused manual retest](DEVELOPMENT.md#focused-nested-patch-and-rejection-retest)

### Step 33.4.2 peak heap and persistence correction

Verified on `main` at `d07f12a9c9e6e9fc022b28b27c2b21095eaf0620` with
the uncommitted increment applied. In the supplied Wokwi run a PATCH was
accepted at revision 3. During configuration GET polling, persistence
failed with 5,732 B free, a 1,164 B minimum and a largest block of 2,932 B.
The decoder needed one contiguous 3,104 B block. The automatic save retry
succeeded at the same revision. The later weather failure recovered and
its cause remains unconfirmed.

The save caller holds a 3,104 B configuration candidate and 3,608 B
validation result. During committed-file inspection or staged read-back
there is also one inspected or restored configuration, the load scratch,
and the parsed JSON document. Previously the load additionally kept the
entire file on heap and the serializer allocated its own 3,104 B candidate
to preserve its public failure-atomic API. Storage already validates its
private scratch before publication. It now decodes directly into that scratch
and reads via a 256 B stack buffer, requesting a matching 256 B VFS buffer.
The ESP32 VFS default is 4,096 B if resizing fails. The public decoder still
allocates its own scratch and publishes only after a successful decode.
Exact staged verification, recovery, and the 16 KiB file bound remain.

| Allocation budget | Before | After |
| --- | ---: | ---: |
| Storage decode phase, excluding JSON and filesystem bookkeeping | 23,548 B heap | 13,176 B heap with resized VFS buffer, or about 17,016 B if resizing fails, plus 256 B stack scratch |
| HTTP configuration response, shipped Wokwi profile | 8,192 B final buffer capacity | 4,552 B exact allocation |

The storage estimate uses the host-measured 7,524 B canonical pretty JSON
size for the shipped Wokwi profile. It excludes allocator metadata and does
not represent a device-wide peak. Previously HTTP response growth could
transiently hold an old and new buffer if reallocation moved it. The
configured-size JSON document and typed REST snapshot still overlap
encoding, then are released before sending the complete body. PATCH releases
its receive buffer before mailbox submission, its patch document after the
merge, and its canonical document before final owner validation.

Once the owner returns a snapshot, synchronous HTTP encoding and sending
can overlap a deferred save on the owner. The weather task can hold TLS
state and a response buffer of up to 16,385 B while reading. The successful
HTTPS path calls `http.end()` before parsing weather JSON, with HTTP reuse
disabled, and the body is released when fetching returns. The reported
run does not identify which HTTP/TLS allocations were live at the failed
allocation. REST and storage sample internal byte-addressable heap. The
legacy weather sample uses Arduino's broader internal heap mask.

Focused Windows tests passed short reads and unchanged output on failure,
public decoder allocation failure, a storage load with only one typed
scratch allocation permitted, exact staged comparison, size limits,
backup recovery, transactional failures, and factory reset verification.
The response fixture used one 4,552 B allocation, checked complete output
and injected allocation failure. The existing owner host fixture passed
the nested PATCHes, no-op, persistence isolation, retry and revision checks.
These tests use filesystem or transport doubles and do not establish
native timing or heap behavior. The HTTP opt-in logs the parsed-storage
and encoded-response phases with heap, requested bytes and stack headroom.
The HTTP startup message now identifies the authenticated REST listener.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 70,180 B | 1,258,598 B |
| Wokwi Basic | 68,876 B | 1,240,162 B |
| Wokwi Extended, compile only | 56,368 B | 962,510 B |
| Wokwi HTTP development | 69,356 B | 1,297,518 B |

All four profiles built. Basic validation used
`pio run -e esp32dev -e esp32dev_wokwi -j 10`, followed by
`pio run -e esp32dev -j 10` for the last short-read fix. Isolated HTTP and
Extended used the existing Wokwi build with their respective overrides.
The restored Wokwi Basic image corresponds to the final fix. Extended and
Full were not executed. Full was not built. Source review and
`git diff --check` passed. Native effectiveness remains pending acceptance
using the existing PowerShell suite.


### Step 33.4.2 GET snapshots during deferred persistence

After the heap changes, manual Wokwi Group A passed including deferred
persistence and visual Fahrenheit. Group B passed all 16 reported assertions,
including full 413 and 415 responses with curl exit code 0. Group C passed
the nested no-op but twice received a 79-byte HTTP 503 while polling GET
during persistence. The first run later confirmed revision 5 saved with
its complete data. The first failure's resource sample showed 100,612 B
free, a 6,180 B minimum and a 94,196 B largest free block. There was no
reported allocation failure.

The old GET used the mutation mailbox and its 2,000 ms deadline. A
synchronous LittleFS save occupied the Arduino owner, so an overlapping
GET could remain pending and reach the pre-claim cancellation path. Its
compact `request_canceled` response is exactly 79 bytes, matching the
capture. Neither mailbox spinlock nor an NVS mutex is held across the save.
A near-deadline successful poll is possible because a ready result is
collected before the pending-timeout branch.

GET now copies accepted configuration and metadata under a short FreeRTOS
critical section. Owner publication protects the configuration, revision,
persistence, restart and handoff state together. Serialization, writes,
verification and credential operations remain outside the lock. The
request-local snapshot and exact-sized HTTP response are still released
at their previous boundaries. There is no permanent second configuration
copy and no change to the mutation deadlines. Group C now labels its
baseline and Fahrenheit PATCH and save stages separately. The suite's
poll timing and acceptance criteria are unchanged.

A focused Windows host fixture used the actual configuration manager,
a mutex-backed FreeRTOS double and a storage double blocked during the
owner save. Concurrent snapshot reads completed before the save was
released and returned a coherent accepted revision and pending status.
Success and failure published saved and failed at that revision, and the
retry moved failed to saved. Stale and invalid patches were rejected.
This verifies the synchronization in the host fixture. Native Wokwi
Group C remains pending. Concurrent reads across PATCH publication also returned
matching values and metadata for the revision they observed.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 70,188 B | 1,258,870 B |
| Wokwi Basic | 68,884 B | 1,240,406 B |
| Wokwi Extended, compile only | 56,376 B | 962,786 B |
| Wokwi HTTP development | 69,364 B | 1,299,014 B |

Static RAM is 8 B higher in each profile than the preceding heap correction.
The HTTP stack remains 8,192 B and the request-local allocation is unchanged.
Basic builds ran with `pio run -e esp32dev -e esp32dev_wokwi -j 10`.
The isolated Extended and HTTP builds used `pio run -e esp32dev_wokwi -j 10`
with the existing Extended and HTTP flags. No diagnostic suite or Wokwi
session ran. The Group C script parsed successfully and `git diff --check`
passed. Ordinary Basic and its matching Wokwi LittleFS image were restored.

### Step 33.4.2 password rotation timing

Group C passed manual Wokwi acceptance. D1 rejected an empty password.
D2 reached the 5,000 ms owner exchange deadline after claim. The
`outcome_unknown` JSON is 112 bytes with a single-digit operation ID,
matching the capture. The HTTP task abandoned its reply while the owner
retained the request. The owner can still activate the credential by
completing the NVS write and selector update. The subsequent credential
checks confirmed the old password at the time they ran. Configuration
ETag and configuration persistence cannot confirm the credential outcome.

The opt-in HTTP build now reports password mailbox wait, owner execution,
PBKDF2 derivation, and NVS write timing. Its existing HTTP log reports
credential verification and total request time, and the owner log reports
internal heap and stack headroom. Collect the serial lines through owner
completion even if HTTP returns 503. Then check which credential is active.
After a successful rotation, time one ordinary authenticated GET using the
custom credential to measure the per-request cost. No credential material
is logged. The work factor, deadline, and mailbox semantics are unchanged.
Target timing and D2 acceptance remain pending.

Focused Windows host checks passed for mailbox cancellation and abandonment,
credential rotation and reopen, NVS failures, malformed selection, and reset.
The host uses BCrypt and a storage double. Its roughly 77–104 ms per
derivation is a host reference only. All four PlatformIO profiles compiled.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 70,188 B | 1,258,870 B |
| Wokwi Basic | 68,884 B | 1,240,406 B |
| Wokwi Extended, compile only | 56,376 B | 962,786 B |
| Wokwi HTTP development | 69,364 B | 1,299,430 B |

Builds used `pio run -e esp32dev` and `pio run -e esp32dev_wokwi`
with the documented Extended and HTTP flags for those two profiles.
Ordinary Wokwi Basic was restored with the override clear. Its 131,072 B
LittleFS image contains the current Wokwi configuration byte for byte.
No firmware diagnostic suite or simulator session ran. `git diff --check`
passed.

### Step 33.4.2 administrator verifier replacement

Manual Wokwi reported 71.246 seconds for the previous password derivation,
a password-change timeout, and a CPU 0 task watchdog reboot on subsequent
authentication. Version 2 uses mbed TLS SHA-256 over a fresh 16-byte random
salt followed by the password bytes. The 32-byte digest is compared in
constant time. Version 1 and other unsupported records fail closed. The
existing NVS selector, rotation mailbox, throttling, request limits, and
schema 16 configuration remain unchanged.

Salting prevents reuse of precomputed hashes across records, but the fast
digest makes offline guessing inexpensive if NVS is copied. The HTTP
listener is restricted to trusted local-network use and must never be
exposed directly to the internet. Plain HTTP Basic can expose credentials
to interception and replay. Use a strong, unique administrator password.

Focused host checks against the actual credential storage code passed with
a BCrypt SHA-256 adapter and an NVS double. They covered a known answer,
fresh salts, rotation, wrong passwords, NVS failures, reopen, unsupported
versions and reset. The existing Group D script parsed and passed mocked
REST contract checks without edits. Native Wokwi and physical ESP32
authentication timing remain unverified. Recover obsolete Wokwi state
through the clock's physical Factory Reset menu before repeating Group D.

| Firmware | Static RAM | App flash |
| --- | ---: | ---: |
| Production Basic | 70,188 B | 1,258,870 B |
| Wokwi Basic | 68,884 B | 1,240,406 B |
| Wokwi Extended, compile only | 56,376 B | 963,018 B |
| Wokwi HTTP development | 69,364 B | 1,299,550 B |

Verification used `main` at `d07f12a9`. Builds used
`pio run -e esp32dev -j 10` and `pio run -e esp32dev_wokwi -j 10`
with the documented Extended and HTTP flags for those profiles. Ordinary
Wokwi Basic was rebuilt with the override clear. The restored 131,072 B
LittleFS image contains the current Wokwi configuration byte for byte.
No firmware diagnostic suite or simulator session ran. `git diff --check`
passed.

### Step 33.4.2 final acceptance

Step 33.4.2 is functionally complete for opt-in Wokwi. The final salted
SHA-256 implementation recorded 38 manual acceptance passes, zero failures
and one measurement deferred. Groups A–C were repeated on the final firmware.

| Group | Result | Coverage |
| --- | --- | --- |
| A | 4/4 passed | Configuration mutations, deferred persistence, no-ops and live display integration |
| B | 16/16 passed | Validation, atomic rejection, revision preconditions, complete error responses and configuration integrity |
| C | 9/9 passed | Multi-branch updates, brightness, physical menu changes, restart requirements, NTP replacement and configuration restoration |
| D | 4/4 passed | Password validation and rotation, old and new credentials, credential isolation |
| E1 | Passed | Repeated custom-authenticated GETs and resource stability |
| E2 | Not measured, deferred to Step 32 | Detailed internal custom verification and password derivation timings were unavailable in the retained serial log |
| F | 4/4 passed | Configuration and credential persistence across restart, previous-boot ETag rejection and factory reset |

Password rotation returned HTTP 204 in 240 ms. The old password returned
401 in 147 ms and the new password returned 200 in 173 ms. Five timed
custom-authenticated configuration GETs measured 347/1,019/2,077 ms
minimum/mean/maximum. Successful configuration-owner operations took
approximately 93–110 ms. Display rendering maintained approximately 30 FPS,
and LittleFS used 24,576 of 131,072 bytes.

Group E free heap moved from 102,072 to 102,064 bytes, with minimum heap
unchanged at 22,348 bytes and the largest block unchanged at 94,196 bytes.
Final A–B regression minimum heap was 22,328 bytes. The lowest observed
HTTP stack headroom in the final regression log was 2,760 bytes.
Final Group C diagnostics were captured during weather retrieval after
restart, and a later serial message confirmed that retrieval succeeded.
The heap observations span different boots and background service phases
and cannot be used as controlled memory benchmarks.

Final acceptance reported no unexpected HTTP failures, configuration save
failures, allocation failures or watchdog crashes. Step 32 retains detailed
authentication timing, physical ESP32 performance, peak concurrent resource
consumption and long-term stability. The
[salted SHA-256 trade-off and trusted-local-network restriction](DECISIONS.md#step-3341-administrator-verifier)
still apply to unencrypted HTTP Basic.

Closure on `main` at `d07f12a9` included a focused diff review and
`git diff --check`. The previous four builds and focused host checks remain
the validation baseline. Only ordinary Wokwi Basic was rebuilt for closure
with `pio run -e esp32dev_wokwi -j 10`. It used 68,884 B static RAM and
1,240,406 B application flash. The restored 131,072 B LittleFS image contains
the repository's schema 16 Wokwi defaults byte for byte. The temporary port
forward and build override were cleared. A compile-gate check confirmed that
production excludes the REST listener even with the opt-in flag defined.

## Step 33.4.3 REST runtime commands

Implementation is based on `main` at `ab7497fa632004352eec4ffe2d10dc5ae33bbb25`.
The opt-in Wokwi HTTP image adds authenticated navigation, restart and
factory-reset POSTs. Navigation uses the display task's existing manual
selection and returns its resulting snapshot, with no new configuration
revision. An active modal, brightness overlay, presence blanking or absence
of a different eligible view returns 409.

System requests reserve the existing physical settings operation gate and
reuse the single REST mailbox. The Arduino owner flushes pending changes
for restart or persists existing journal intent for reset. HTTP then
sends 202. Only a successful send result authorizes the running owner
to reboot or erase settings and credentials. Pending reset intent remains
recoverable on a later boot if the send failed. The existing restart and
reset work stays on the Arduino owner. No new task, queue or lock was added.

Focused host tests exercised the runtime JSON parser and token validation,
display sequence selection, mailbox and settings-gate conflicts, send
acknowledgement and abandonment, and the configuration manager's restart
flush and reset preparation and completion. They used NVS, LittleFS,
FreeRTOS and transport substitutes where applicable. Existing Basic
authentication parser checks passed with a Windows Base64 substitute.
PowerShell syntax and mocked G–I request flow passed. These checks do
not execute the native HTTP task, reset the simulator or prove client
receipt of 202. See the [manual acceptance procedure](DEVELOPMENT.md#manual-wokwi-runtime-command-checks).

| Build | Static RAM | Application flash | Flash change from Step 33.4.2 |
| --- | ---: | ---: | ---: |
| Production Basic | 70,188 B | 1,258,982 B | +112 B |
| Wokwi Basic | 68,884 B | 1,240,514 B | +108 B |
| Wokwi Extended, compile only | 56,376 B | 965,298 B | +2,280 B |
| Opt-in Wokwi HTTP | 69,364 B | 1,302,302 B | +2,752 B |

All four builds passed with `pio run -e esp32dev -j 10` or
`pio run -e esp32dev_wokwi -j 10` and the documented profile flags.
Static RAM is unchanged. Runtime commands use the existing request
allocation, three additional native route registrations, and a
256-byte request body cap. The system response uses an 80-byte stack
buffer. Navigation uses the existing display JSON encoder and caps its
encoded response buffer at 512 bytes. Runtime stack headroom and peak
heap remain unmeasured.

The final ordinary Wokwi Basic build excludes the REST listener. Its
131,072-byte LittleFS image contains the unchanged schema 16 defaults
byte for byte. A compile-gate check confirmed production excludes REST
even with the HTTP opt-in flag defined. `git diff --check` passed.
No diagnostic suite or simulator session ran during build validation.

### Step 33.4.3 final acceptance

Step 33.4.3 is complete for Wokwi REST development. All seven
planned groups passed with no unresolved functional failures.

| Group | Result |
| --- | --- |
| A | Passed configuration and persistence |
| B | Passed request validation and rejection |
| C | Passed configuration mutations and concurrency |
| D | Passed authentication and password management |
| G | 3/3 passed display navigation |
| H | 2/2 passed remote restart |
| I | 2/2 passed remote factory reset |

Navigation returned HTTP 200 in 209 ms, selected the correct next view
and preserved configuration and ETag. The settings modal blocked
navigation with HTTP 409 in 207 ms. Restart returned a complete 37-byte
HTTP 202 in 3,401 ms with curl exit 0. Pending configuration and custom
credentials survived restart. Factory reset returned a complete 37-byte
HTTP 202 in 402 ms with curl exit 0 and restored configuration and
authentication defaults. Invalid and unauthenticated requests were
rejected without configuration changes.

The PowerShell results support D and G–I acceptance. The supplied serial
log covers the final A–C regression only and records these observations.

| Measure | Observed |
| --- | ---: |
| Lowest REST/application heap watermark | 8,652 B |
| Normal owner PATCH free heap | 95,372–99,428 B |
| Largest free block during later mutations | 90,100–94,196 B |
| Minimum HTTP task stack headroom | 2,712 B |
| Minimum owner stack headroom during PATCH | 2,956 B |
| Minimum display task stack headroom | 1,244 B |
| Weather task stack headroom after retrieval | 2,844 B |
| REST listener net heap consumption across three boots | 12,960 B, 12,972 B, 12,964 B |
| LittleFS usage after configuration changes | 24,576 of 131,072 B |
| Display frame rate | 29.6–30.0 FPS |
| POST duration in the A–C log | 3,489–3,490 ms |

The A–C log showed no allocation failures, save failures, watchdog
events or unexpected restarts. Its 8,652 B watermark is lower than the
22,328 B observed during Step 33.4.2 acceptance. Location resolution,
persistence, weather retrieval and REST requests overlapped in the
current log, so the two readings do not provide a controlled comparison
or establish a memory leak. Measure peak concurrent memory use during
Step 33.5 before adding the embedded web interface. Physical ESP32
resources, timing, interrupted-operation recovery and long-term stability
remain deferred to Step 32.

Closure on `main` at `ab7497f` included a focused diff review. The prior
four builds and automated validation results remain evidence for the
accepted implementation.

#### Permanent Wokwi development settings

Wokwi now defines the REST development flag in `platformio.ini` for all
diagnostic levels and retains the localhost forward from port 8180 to
port 80 in `wokwi.toml`. The flag no longer depends on a temporary build
override. The compile-time gate enables Wokwi REST independently of the
diagnostic level. The Wokwi linker retains the listener in all profiles.
Extended and Full still skip application and Wi-Fi startup while running
diagnostics. Production excludes REST.

The standard development matrix is Production Basic, Wokwi Basic with
REST enabled, and Wokwi Extended compiled without execution. Restore Wokwi
Basic by clearing only the temporary diagnostic override.

| Final build | Static RAM | Application flash | REST listener linked |
| --- | ---: | ---: | --- |
| Production Basic | 70,188 B | 1,258,982 B | No |
| Wokwi Extended, compile only | 56,848 B | 1,015,982 B | Yes |
| Wokwi Basic | 69,364 B | 1,302,302 B | Yes |

Final verification used `main` at `ab7497f` with the Step 33.4.3 changes.
Production Basic used `pio run -e esp32dev -j 10`. Wokwi Extended and
Basic used `pio run -e esp32dev_wokwi -j 10`, with the diagnostic
override cleared for the final Basic build. Verified listener symbols
and route strings in both Wokwi images and their absence in Production.
Checked the effective Full flags and compile-time gate without building
or running Full. Extended was not executed.

The restored Wokwi Basic image has the matching 131,072 B LittleFS image
with unchanged schema 16 defaults. The localhost forward remains
checked in and temporary build overrides are clear. Manual acceptance
was not repeated. `git diff --check` passed.

## Step 33.5 integration review

Review baseline was clean `main` at `050aa9b5bbb2f6d9186eb15e7fe466cd3f4799da`,
verified against GitHub `main`. Step 33.5 and the Step 33 REST phase
are complete. Step 34 is ready to begin and has not started.

| Classification | Finding and disposition |
| --- | --- |
| Defect, corrected | GET already ignored query strings in its application-level route matching, while password and runtime POST classification compared the entire URI. All routes now share exact path matching up to the query delimiter. |
| Defect, corrected | Password rotation checked the parsed object size, which can collapse duplicate names. It now also checks the existing raw member count and rejects ambiguous requests before submission. |
| Defect, corrected | The REST guide advertised field-level errors that the implementation does not emit and omitted the runtime-command timeout budget. OpenAPI advertised an Origin rejection for GET and omitted the suspended-write conflict for password POST. Both documents now describe the implemented behavior. |
| Non-blocking concern | The 8,652 B reported application/REST heap watermark is low enough to require a measured overlap check before setting the web asset-serving memory budget. It does not establish a leak or prove that a specific allocation failed. |
| Non-blocking concern | Connection errors, listener restart after Wi-Fi loss, and missing system-command responses still require targeted observation. The mailbox and reset journal define recovery, but successful transport send does not prove browser receipt. |
| Informational | No API contract blocker was found for developing the same-origin Wokwi UI. Static asset delivery is Step 34 work. Production REST is still disabled. |

### Contract and ownership

Reviewed the five authenticated GET representations against their field
schemas and the five write operations against their request media types,
confirmation requirements, status codes and response schemas.
[REST API and error contract](REST_API.md) · [OpenAPI](openapi.yaml)

- Configuration GET copies the accepted configuration, boot ID, revision,
  persistence status and restart metadata under the publication lock.
  HTTP JSON serialization runs after the lock is released. LittleFS work
  stays on the owner and does not hold the snapshot lock.
- PATCH checks the boot-scoped If-Match on the Arduino owner, merges only
  writable fields, replaces writable arrays, and validates a full candidate
  before publication. No-ops and rejected updates preserve revision and
  accepted values. Pending or failed persistence describes durability at
  the accepted revision. Restart metadata compares configured values with
  startup-active values. [Configuration manager](../src/config/ConfigurationManager.cpp)
- The single mailbox assigns navigation to the display task and other
  mutations to the Arduino owner. Timeouts cancel unclaimed work. Claimed
  work remains owner-owned until completion. System operations reserve the
  physical settings gate and suspend write admission. Restart flushes
  confirmed settings and brightness. Factory reset records its recovery
  marker before 202. The owner waits for the HTTP send result without
  holding a mailbox lock and starts the destructive phase or reboot only
  after send success. An already durable reset marker can be recovered on
  a later boot even if the response was lost. [Mailbox](../src/config/ConfigurationMailbox.h)
  · [Application owner](../src/main.cpp) · [Response handling](../src/services/RestDevelopmentServer.cpp)
- Runtime snapshots are copied on the display task. Navigation shares
  physical view selection without generating button activity or altering
  configuration. Wi-Fi service serializes listener start and stop around
  one handle. It marks the listener as stopping before the SDK stop waits
  for handlers, so mailbox polling can terminate. Registration and stop
  failures retain a bounded retry path. No duplicate listener or leak
  was established by source review. [Display task](../src/display/DisplayEngine.cpp)
  · [Wi-Fi task](../src/services/WiFiService.cpp)

### Security and browser integration

The dispatch gate checks Basic credentials before route processing and
limits repeated failures using a shared one-second cooldown. NVS stores a
versioned salted SHA-256 verifier and selector, separate from schema 16.
Verification copies the selected record under the credential mutex and
hashes outside it. Rotation stages, commits and reads back the inactive
slot before selecting it. Unreadable or obsolete records fail closed and
the reset journal clears credentials along with configuration. Requests
and responses keep raw administrator passwords out of persistent storage
and diagnostics. The separate, existing Wi-Fi NVS record stores a recoverable
passphrase for reconnection. Neither credential is exposed by schema 16 or
REST diagnostics. Under the trusted-LAN model, HTTP permits credential
replay, copied administrator verifiers permit fast offline guessing, and a shared
cooldown can temporarily affect legitimate LAN clients.
[Credential storage](../src/config/CredentialStorage.cpp) · [Browser policy](REST_API.md#error-and-authentication-policy)

### Resource overlap and Step 34 readiness

PATCH parsing is bounded to 4,096 bytes and other mutations to 256 bytes.
The listener has two socket slots and one HTTP task. The mailbox holds one
outstanding owner request.
Parsing releases the raw body before owner wait. PATCH retains its parsed
document until merge, then releases it before candidate validation. The
candidate and LittleFS verification allocations still overlap during
persistence. GET can run concurrently with that owner work. GET copies a
configuration snapshot, builds its JSON document and allocates its exact
encoded buffer, then releases the document and exchange before socket
send. Location writes share the same owner and cannot run simultaneously
with PATCH or a settings save on that owner, but they can overlap the
HTTP task and weather TLS allocations. Password and command writes share
the owner slot and do not traverse configuration JSON for their replies.
[HTTP lifetimes](../src/services/RestDevelopmentServer.cpp)
· [LittleFS staging and verification](../src/config/ConfigurationStorage.cpp)

The final Step 33.4.3 A–C log reported free heap of roughly 95–99 KB in
normal mutations, largest free block of 90–94 KB later, an 8,652 B low
watermark and roughly 12,965 B listener cost. Stack headroom was at least
2,712 B for HTTP, 2,956 B for the PATCH owner and 1,244 B for display,
with 2,844 B reported for weather after retrieval. These are sampled task
and heap observations under different loads, not a simultaneous peak or
controlled comparison. No stack increase or speculative allocation change
was made. LittleFS had 24,576 B used of 131,072 B, leaving 106,496 B nominally
unused in that run. The asset budget must also allow for filesystem overhead,
temporary and backup configuration files, and reset staging.

The UI can read current state, submit allowlisted edits, retain a draft
across a 412 conflict, and observe save and restart status without an
additional endpoint. Use the returned ETag after success. After a failed
save, poll GET for the durability transition. After 202 or
`outcome_unknown`, reconnect and reconcile using boot-scoped ETag and
authentication before retrying any system action. Reset can also clear
Wi-Fi credentials, so reconnectability is not guaranteed. Use display,
sensor and diagnostics GETs for status, and keep config polling and
future asset transfers modest while measuring headroom.

Before setting the Step 34 asset and polling budget, run one focused
Wokwi overlap check with existing diagnostics. During location persistence
and weather HTTPS, interleave configuration GETs with a valid PATCH and
poll through the deferred save. Capture both free heap and largest block,
per-task headroom, HTTP completion and persistence status from the same
run. Standalone Group J supplied the manual evidence recorded below.
The current Wokwi-GUEST setup has no documented operator control for
same-boot Wi-Fi loss and recovery, so Group K remains deferred to Step 32.
Full acceptance need not be repeated. Physical ESP32 peak overlap, timing, Wi-Fi reconnect, interrupted
persistence and reset recovery, and long-term stability and fragmentation
remain deferred to Step 32.

### Step 33.5 validation record

Focused Windows host checks passed the shared route matcher, runtime
request validation and mailbox cases, and the production password
member-count logic on duplicate and escaped duplicate names. A separate
host check ran the existing GET read model and ETag assertions with host
platform substitutes. A structural check compared all ten OpenAPI
operations with the reviewed contract. These checks did not exercise
native socket delivery.

| Profile | Static RAM | Application flash | REST listener linked |
| --- | ---: | ---: | --- |
| Production Basic | 70,188 B | 1,258,982 B | No |
| Wokwi Extended, compile only | 56,848 B | 1,016,326 B | Yes |
| Wokwi Basic | 69,364 B | 1,302,366 B | Yes |

Production Basic was built with `pio run -e esp32dev -j 10`. Both Wokwi
builds used `pio run -e esp32dev_wokwi -j 10` with the diagnostic override
cleared for Basic, built last. The restored 131,072 B LittleFS image matches
the schema 16 Wokwi defaults byte for byte. The permanent flag and localhost
forward remain, and temporary overrides are clear. Full's gate was checked
without building it. No firmware diagnostic suite, simulator session or
manual acceptance was repeated. `git diff --check` passed.

#### Focused manual follow-up

Group J requires explicit reset
confirmation, samples the new boot without waiting for weather, verifies a
deferred save and restoration, then samples settled resources. The script
records UTC request times for comparison with serial activity and leaves
overlap unmeasured until the operator correlates evidence. Group K was
not added. No documented runtime AP toggle was found for the checked-in
Wokwi-GUEST setup. A host gateway interruption cannot verify Wi-Fi
reassociation. The physical reconnect check remains in Step 32.
[Execution instructions](DEVELOPMENT.md#step-335-focused-integration-checks)

PowerShell syntax and focused Group J mocks passed for confirmation,
reboot polling, location-only revisions, deferred save and restoration,
zero-valued diagnostic samples and fail-fast save errors. A local curl
fixture verified that the reboot probe tolerates an empty connection and
the explicit stopping response, while failing on unrelated HTTP 503,
authentication failure and incomplete HTTP. No simulator session or
firmware build ran for this follow-up.

### Step 33.5 final acceptance

Manual Group J demonstrated overlap between REST requests, location
resolution, configuration persistence and weather retrieval in the
post-factory-reset boot. J-startup, J-save and J-restore passed.
**J-stable timed out in the automated run.** The first weather request
reported result 1 and HTTP status -1. Its cause was not established.
The existing weather retry recovered, and manual verification confirmed
the settled state. The automated timeout remains in the validation record.
No REST or firmware defect was confirmed from that weather failure.

| Metric | Startup | Settled |
| --- | ---: | ---: |
| Free heap | 103,380 B | 102,624 B |
| Minimum free heap | 87,208 B | 6,684 B |
| Largest free block | 98,292 B | 47,092 B |
| HTTP stack headroom | 3,020 B | 2,732 B |
| Display stack headroom | 1,324 B | 1,324 B |
| Weather stack headroom | 7,180 B | 2,844 B |
| LittleFS used | 16,384 B | 24,576 B |

The same boot reported a 12,972 B net listener cost. During the restoration
PATCH the owner reported 43,312 B free heap, a 10,484 B minimum, a 32,756 B
largest block and 3,132 B of stack headroom. Location persistence reported
42,696 B free heap, a 6,684 B minimum and a 21,492 B largest block. Both
configuration mutations and subsequent location persistence succeeded.
Display rendering remained at 29.6–30.0 FPS, with no reported allocation
or persistence failures, watchdog events or unexpected restarts.

Settled free heap recovered to within 756 B of startup. The smaller
settled largest block indicates a changed allocation layout and possible
fragmentation. The samples do not establish a leak or progressive
fragmentation. The exact simultaneous allocation peak was not isolated.

Manual diagnostics confirmed the settled figures in the table and a
131,072 B LittleFS total. All sensor statuses were valid. Indoor temperature
was 25 °C, ambient light was 500.6105 lux, presence was stationary and
weather was −0.8 °C. Configuration GET returned HTTP 200 with a 4,561-byte
body, ETag `"e77e328d90b1311f5aa3c7588b8cad84-4"`, persistence `saved` and
restart required `false`. The boot ID and revision matched the final
Group J configuration sample.

Step 34 can proceed with the [asset and polling constraints](DECISIONS.md#step-34-web-interface-resource-constraints).
Group K remains deferred to Step 32. Physical ESP32 validation still
covers peak concurrent resource consumption, timing, fragmentation, Wi-Fi
recovery, interrupted persistence, factory reset recovery and long-term
stability.

Closure verified the existing REST-enabled Wokwi Basic firmware and its
matching schema 16 LittleFS image byte for byte against repository defaults.
The permanent localhost forwarding and Wokwi REST build flags were
unchanged, temporary overrides were clear, and the production REST gate
remained excluded. The focused final diff review and `git diff --check`
passed. No firmware was rebuilt and no completed tests were repeated.

## Step 34.1 embedded web interface design

Step 34.1 is complete and the [design](WEB_INTERFACE.md) is approved. The baseline was clean
`main` at `552703a33997113ab63e5ca2bb2b274794ef3a07`, synchronized with
GitHub `main`. The existing REST contract supports the shell, dashboard,
supported settings and system operations. The approved explicit PATCH
extension is an implementation prerequisite for full Display and location
editing. Step 34.4.1 will implement and validate that coverage before the
browser editor in Step 34.4.2. Network settings stay read-only during Step
34. The existing schema, owner, revision and persistence model remain
the basis for the approved extension.

Only documentation changed. No firmware, assets or schema changes were
made, and no build or Wokwi session ran. The documentation diff review
and `git diff --check` passed.

## Step 34.2 authenticated static assets and application shell

Implementation baseline was clean `main` at
`3412a2acc61442ee021172d87cefed939cef6d6c`, synchronized with GitHub.
Wokwi serves only `/`, `/web/styles.css` and `/web/app.js` from
`data_wokwi/web` using the existing listener and Basic authentication.
The fixed route table excludes configuration and other internal paths.
Unknown routes and absent mapped assets return 404 after authentication.
Unreadable or empty opened assets return 500. A short read or failed
chunk send aborts the connection. The file and heap buffer are released
on all exits. No additional task, socket allowance, timeout or stack
reservation was introduced.

The responsive dark shell has six hash navigation pages, keyboard focus,
a skip link and connection-status placeholders. It issues no application
REST requests in this step. The native HTTP task serializes asset
handlers even when browser requests arrive together. Successful asset
requests clear the existing authentication failure counter.

Configuration and web assets coexist unchanged in the same LittleFS
partition. The packing target reads the existing Wokwi data directory.
The reset and recovery code replaces only configuration and staging
paths. A broken asset is isolated from normal startup and REST.
The configured payload is 13,901 B including assets and `config.json`.
The fresh 131,072 B image contains eight non-erased 4 KiB blocks
(32,768 B), leaving 98,304 B erased. This is an image-level observation,
with expected room for configuration staging. Runtime LittleFS usage
and recovery headroom still need measurement. Keep the 6,684 B
historical heap minimum in view.

Focused host checks passed fixed routing, media types, protected paths,
1,024 B chunks and short-read/transport failure. The handler was also
exercised with a filesystem and transport double for absent, unreadable
or empty files and scope cleanup. The native shared authentication gate
and unchanged REST path were checked in source. A JavaScript DOM
substitute verified six pages, fallback, focus target and hash refresh.
The existing reset host fixture passed with unrelated storage preserved
in its storage double. No real browser, ESP32 or simulator was exercised.

See the [manual Wokwi procedure](DEVELOPMENT.md#step-342-manual-web-shell-acceptance)
for auth, responsive layout, resource and reset checks.

| Build | Static RAM | Application flash | Flash change from Step 33.5 |
| --- | ---: | ---: | ---: |
| Production Basic | 70,188 B | 1,258,982 B | 0 B |
| Wokwi Extended, compile only | 56,848 B | 1,018,390 B | +2,064 B |
| Wokwi Basic | 69,364 B | 1,303,902 B | +1,536 B |

Builds used `pio run -e esp32dev -j 10` and
`pio run -e esp32dev_wokwi -j 10`. Extended used an isolated build
directory and the documented level 1 override. It was not executed.
Production compiled with the unchanged listener gate, verified separately.
The nested production filesystem build cleared the binary before direct
inspection. Both Wokwi binaries contain the web and REST routes. Default
Wokwi Basic was built last with both overrides clear. Explicit
`pio run -e esp32dev_wokwi -t buildfs` packaged the assets. The extracted
schema 16 configuration and all three assets match their source bytes.

Asset payload is 6,683 B uncompressed: HTML 3,120 B, CSS 2,552 B and JS
1,011 B. Static RAM is unchanged. The handler table grows from 10 to 13
entries with the corresponding SDK route records. The streaming buffer
adds 1,024 B transient heap per active asset handler. The SDK and filesystem
also allocate bookkeeping and I/O buffers. No application buffer remains
between requests. Incremental runtime heap and stack use are unmeasured.
No Full build, diagnostic execution or simulator run was performed.
Source review and `git diff --check` passed. Step 34.3 has not started.

### Step 34.2 final acceptance

Step 34.2 is complete and Step 34.3 is ready. Groups A and B passed:
native Basic authentication, application and asset loading, all six pages,
refresh, desktop and mobile layouts, keyboard navigation and focus, and
browser console and external request checks. The visual review approved
the shell without changes.

Group C passed. Authenticated GET returned 200 for HTML (3,120 B),
CSS (2,552 B) and JavaScript (1,011 B), totaling 6,683 B with the expected
media types. Each unauthenticated route returned 401. The next three
protected-path probes returned 429 during cooldown and 404 on retest.
Missing, internal, traversal, encoded traversal and backup paths were
rejected. All 15 repeated authenticated asset reads returned unchanged
sizes in approximately 356–831 ms. The configuration ETag was unchanged,
with persistence saved and restart-required false.

Group D passed. Free heap and largest free block briefly dropped to
42,892 B and 38,900 B after repeated requests. Three later samples 15
seconds apart were identical. All sensor readings were valid. The cause
of the temporary drop was not established, and no progressive resource
loss was observed.

| Metric | Group D initial | Group D repeated settled samples | Final settled after reset |
| --- | ---: | ---: | ---: |
| Free heap | 102,180 B | 100,880 B | 102,424 B |
| Minimum free heap | 17,076 B | 17,076 B | 22,704 B |
| Largest free block | 94,196 B | 94,196 B | 94,196 B |
| LittleFS used, of 131,072 B | 45,056 B | 45,056 B | 45,056 B |
| Display stack headroom | 1,392 B | 1,392 B | 1,292 B |
| Weather stack headroom | 2,848 B | 2,848 B | 2,844 B |
| HTTP stack headroom | 5,160 B | 2,988 B | 2,680 B |

**E1 was accepted on retest with an unresolved intermittent failure.**
The first physical-menu software restart reached the application after
`SW_CPU_RESET` but stopped after the Matrix Clock banner and before the
first POST diagnostic. No watchdog recovery occurred. Restarting the
simulation restored operation. Later software restarts both without and
with renewed browser activity succeeded. The failure was not reproduced
and its cause is unknown. It cannot be assigned to Wokwi, LittleFS or the
web implementation from this evidence. Step 32 includes targeted physical
software-restart and early-startup checks. Reopen sooner if it recurs.

E2 passed. Serial showed listener stop, factory defaults restoration,
planned restart, successful POST and LittleFS/NVS startup, and schema 16
load. The default sequence returned from 22,000 to 29,000 ms and restored
scrolling text. Wi-Fi, NTP and weather recovered, and resolved location
persisted. All three assets still returned 200 with unchanged sizes and
default authentication worked. Config GET returned 200 with a new boot
ID, revision 2, saved persistence and restart-required false. Its body
was consistent with restored defaults and subsequent location resolution.
No byte-for-byte runtime config comparison or custom-password reset test
was performed.

During post-reset weather retrieval, free heap was 43,288 B with a
17,396 B largest block. Final settled free heap was 200 B below the
Step 33.5 settled reference. Four successful listener starts used
13,168–13,208 B of heap. Successful POST durations were 3,489–3,491 ms
and rendering stayed at approximately 29.6–30 FPS. The supplied log
showed no allocation or filesystem errors or additional unexpected
resets. Samples span different workloads and boots and do not provide
a controlled comparison.

### Step 34.3 — Dashboard and live status polling

The read-only dashboard and shared polling passed manual Wokwi Basic acceptance.
System provides the device name and Wi-Fi state and
IPv4. Display provides the active view, operating mode and effective brightness
as a percentage of its 0–255 output range. Sensors provides indoor temperature,
ambient light, presence and outdoor temperature. Configuration provides the
brightness mode, temperature units, configured SSID, persistence and
restart-required state. The API does not expose the next view, connected SSID or
signal strength. Configuration freshness is shown as the time of the last
successful check. Saved and failed snapshots can lag external changes until a
refresh or recovery.

The browser serializes and coalesces GETs, polls only visible page data, and
suspends scheduling in hidden tabs. Pending configuration is rechecked on the
Dashboard. Recovery honors authentication and throttle responses, backs off
transient failures and checks the configuration ETag for a new boot. Focused
host checks with simulated DOM, fetch and clocks passed for value mapping,
serialization, visibility, navigation, pending persistence, error handling and
boot changes. The [manual checklist](DEVELOPMENT.md#step-343-manual-dashboard-acceptance)
covers live timing, recovery and resource use. The intermittent Step 34.2
pre-POST restart stall recurred in Group D and remains unresolved.

Build verification used `main` at `e0feb31c97b673b25c744b073cc520944f5235f8`.
Production Basic (70,188 B static RAM, 1,258,982 B application flash), Wokwi
Extended compile-only (56,848 B, 1,018,390 B), and Wokwi Basic (69,364 B,
1,303,902 B) passed. The binary checks found the web and REST routes in both
Wokwi profiles and confirmed their exclusion from Production. Wokwi Basic
was built last. Its 131,072 B LittleFS image was extracted and verified against
the unchanged schema 16 defaults and all three web assets. The assets total
23,744 B before the footer correction, up 17,061 B from Step 34.2. Build sizes do not measure runtime heap
or stack usage. Final runtime samples are recorded below.

#### Step 34.3 initial manual acceptance and restart investigation

Groups A, B and C passed 11/11, 15/15 and 10/10, respectively. Group D
initially recorded six passes, one failure and three skips. Group E was
suspended at that point.
The Step 34.2 pre-POST stall recurred after a physical-menu software restart
with the Dashboard polling. Serial reached the startup banner after
`SW_CPU_RESET`. The matrix appeared frozen or partially updated, simulated
time advanced unusually slowly, and no watchdog message appeared. The
Dashboard reported unavailability. Closing it did not recover the device.
A simulation stop/start booted successfully. Three subsequent physical-menu
restarts with the browser closed passed. Both known stalls followed software
restart. No cold-start failure has been observed. The cause remains open.

The startup and restart paths were compared with Step 34.2
(`e0feb31c97b673b25c744b073cc520944f5235f8`). The only changes in those paths
are temporary Wokwi Basic serial checkpoints. The separate menu fix makes
either direction button toggle the shared Restart and Factory Reset binary
selection. Previously each direction assigned a fixed value. Repeat events
remain ignored during selection, NO remains the default, and the existing
cancel and short/long SET rules still control submission.

A focused host fixture evaluated the confirmation branches with simulated
input, scroller and mailbox. Both bindings passed default selection, both
toggle directions, ignored repeats, cancellation and SET duration checks.
The final Basic manual retest confirmed the same behavior on both screens.

All three builds passed using `pio run -e esp32dev -j 10`, then
`pio run -e esp32dev_wokwi -j 10` with `DIAGNOSTICS_LEVEL=1`, then
`pio run -e esp32dev_wokwi -t buildfs` and
`pio run -e esp32dev_wokwi -j 10` with the normal Basic environment.
Extended was compile-only and Full was outside validation. Static RAM was
unchanged in all builds. Production used 70,188 B RAM and 1,258,974 B flash
(−8 B). Wokwi Extended used 56,848 B RAM and 1,018,382 B flash (−8 B).
Wokwi Basic used 69,364 B RAM and 1,304,274 B flash (+372 B). Production
REST/web compiled out and both Wokwi binaries retained those routes. The
original Wokwi build settings and forwarding are unchanged. The restored
Basic LittleFS image matched the three web assets and schema 16 defaults
byte for byte. No build overrides remained. Source review and
`git diff --check` passed.

See the [startup trace and manual follow-up](DEVELOPMENT.md#step-343-restart-investigation-and-confirmation-regression).

#### Step 34.3 final acceptance

Step 34.3 is complete on the reviewed `main` baseline
`e0feb31c97b673b25c744b073cc520944f5235f8`. The original Group D record
above is preserved. Group D was accepted after targeted restart and recovery
retesting. The targeted regression passed 16/16 checks. Restart and Factory
Reset both defaulted to NO and toggled in both directions with either button.
Cancellation and execution safeguards passed without performing a factory
reset. Restarts succeeded with the browser closed and with active Dashboard
polling. The Dashboard detected unavailability, automatically reconnected,
detected the new boot, refreshed snapshots and resumed polling.

Group E passed 9/9 checks as reported by the operator, including five minutes
of active polling and the requested diagnostic captures. The two supplied
diagnostics responses cannot be independently assigned to the active-polling
and settled phases. The serial log does not establish uninterrupted polling
throughout that interval. These samples support incremental acceptance.
Controlled benchmarking and long-duration stability remain outside this run.

| Metric | Step 34.2 final | Step 34.3 resource acceptance run |
| --- | ---: | ---: |
| Free heap | 102,424 B | 102,428 B |
| Minimum free heap | 22,704 B | 33,284 B |
| Largest free block | 94,196 B | 94,196 B |
| Display stack headroom | 1,292 B | 1,356 B |
| Weather stack headroom | 2,844 B | 2,844 B |
| HTTP stack headroom | 2,680 B | 4,952 B |
| LittleFS total | 131,072 B | 131,072 B |
| LittleFS used | 45,056 B | 61,440 B |
| Web assets | 6,683 B | 23,744 B |
| Display FPS | 29.6–30.0 | 29.6–30.0 |

| Same-boot metric | First sample | Final sample |
| --- | ---: | ---: |
| Free heap | 102,392 B | 102,428 B |
| Minimum free heap | 33,284 B | 33,284 B |
| Largest free block | 94,196 B | 94,196 B |
| Display stack headroom | 1,356 B | 1,356 B |
| Weather stack headroom | 2,844 B | 2,844 B |
| HTTP stack headroom | 5,096 B | 4,952 B |
| LittleFS used | 61,440 B | 61,440 B |

The supplied same-boot samples show no progressive heap loss or increased
fragmentation. Final free heap and largest free block were essentially
unchanged from Step 34.2, and HTTP stack headroom was adequate. Minimum
heap and stack watermarks across different boots and workloads are
observations only. LittleFS use increased by 16,384 B, leaving 69,632 B
(68 KiB) in the runtime sample. No resource optimization is required.

Serial covered about 9 min 35 s after final application initialization.
Rendering settled at 30.0 FPS. Final display, weather and HTTP stack headroom
was 1,356 B, 2,844 B and 4,952 B. Ambient light was 500.61 lux with 1,150
successful samples and zero failures or retries on the final boot. Indoor
temperature was 25.00 °C, outdoor weather was valid at −0.3 °C, and presence
was valid, available and stationary. Automatic brightness held at 179/255
with no observed power limiting. Wi-Fi connected, NTP synchronized, and
LittleFS and credential storage initialized successfully. Ordinary REST
processing was typically about 12–17 ms. Listener startup used 13,168 B
and 13,184 B of heap across the two boots. No unexpected resets, watchdog
messages, allocation failures or filesystem errors appeared. Weather-service
heap readings were not combined with the REST diagnostics.

The Step 34.2 and initial Step 34.3 pre-POST failures remain open. Both
followed software restart, with no observed cold-start failure. Closing
the browser during the Step 34.3 stall did not restore operation. The
successful instrumented reference printed the full sequence below and
reported POST at 3,491 ms.

```text
[STARTUP] Radar GPIO setup begin
[STARTUP] Radar GPIO setup complete; LED initialization begin
[STARTUP] LED initialization complete; initial LED transmission begin
[STARTUP] Initial LED transmission returned
[STARTUP] POST begin
[STARTUP] POST complete
```

The temporary Wokwi Basic checkpoints remain in place. Carry the finding
into Step 32 physical validation and reopen immediately if it recurs in
Wokwi. The successful retest leaves the cause undetermined.

#### Dashboard footer correction

User visual acceptance passed. Timestamp footers align bottom-left across
Dashboard cards, with consistent spacing and bottom padding between cards in
the same row. Other status cards use the same footer layout.

Final assets are 6,555 B HTML, 3,538 B CSS and 13,778 B JavaScript, totaling
23,871 B (23.31 KiB). The remaining 40 KiB asset budget is 17,089 B
(16.69 KiB). The final Wokwi Basic LittleFS image was extracted and verified
byte for byte against all three corrected assets and the unchanged schema 16
defaults. Prior functional and resource acceptance remains valid. Firmware
and acceptance tests were not rerun for closure.

### Step 32 open software restart finding

**Status** Not recently reproducible — pending physical hardware verification

No restart hangs were observed in recent testing, including the complete
Step 34.4.3.1 manual acceptance session on 10 December 2026. All software
restarts performed during that day's testing completed successfully.
The root cause remains unconfirmed. Retain the existing startup diagnostic
checkpoints and targeted cold-start and software restart checks in Step 32.

A further intermittent software restart stalled before POST after Step 34.3
closure. The device had been running at 30 FPS with 1,312 B of display stack
headroom and valid sensor readings. The last startup lines were:

```text
Matrix Clock starting...
[STARTUP] Radar GPIO setup begin
[STARTUP] Radar GPIO setup complete; LED initialization begin
```

The LED initialization completion checkpoint and POST were absent. This
localizes the failure to the LED initialization interval. The exact blocking
operation and root cause remain unknown. Retain the existing checkpoints and
prioritize LED initialization and repeated software restarts in Step 32
physical hardware acceptance. The controlled REST restart during Step 34.4.1
passed all checkpoints.

### Step 34.4.1 — REST PATCH coverage extension

Implementation is on the clean `main` baseline
`ac476ccc905129f36a288539465eb1f52bb0f0a7`, with all five manual Wokwi Basic acceptance stages passed.
The [writable-property mapping](REST_API.md#configuration-patch-properties)
covers whole sequence and curve replacement, view and overlay settings,
existing clock and weather settings, and country/postal inputs. Network
configuration and derived location fields are protected. Schema 16 and the
4,096-byte PATCH limit are unchanged.

The active sequence keeps running until restart, with existing live AUTO
append behavior subject to eligibility and capacity. Curve and location
changes use the existing display and weather handoffs. Location input changes
invalidate resolution results, and the owner rejects stale generations.
Appearance, view duration policy, overlay settings and date/time and weather
service configuration apply at restart.

The focused Windows host fixture used the actual owner, codec and validator
with isolated storage. It passed atomic rejections, stale revision and no-op
checks, snapshot coherence, deferred-save isolation and failure/retry checks.
The [manual Wokwi procedure](DEVELOPMENT.md#step-3441-manual-patch-acceptance)
was completed on Wokwi Basic.

Final verification used `pio run -e esp32dev`, `pio run -e esp32dev_wokwi`
with `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` for Extended,
then `pio run -e esp32dev_wokwi -t buildfs` and
`pio run -e esp32dev_wokwi` with the override cleared for Basic.
The final Production and Extended firmware were retained in separate build
directories for linked-profile verification.

| Build | Static RAM | Application flash | Delta from Step 34.3 (RAM / flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 73,404 B | 1,265,082 B | +3,216 B / +6,108 B |
| Wokwi Extended | 60,064 B | 1,028,834 B | +3,216 B / +10,452 B |
| Wokwi Basic | 72,580 B | 1,311,114 B | +3,216 B / +6,840 B |

ELF checks confirmed REST/web exclusion in Production and inclusion in
both Wokwi profiles. The Extended editor diagnostics compiled and were
not executed on firmware. The focused host tests exercised both the
existing immediate sequence replacement and live AUTO append while a
separate REST replacement was staged. A 2,164-byte PATCH filled both
arrays to their schema limits. `git diff --check` passed.

The final Wokwi Basic manifest has all required images. The extracted
131,072-byte LittleFS image matched the unchanged schema 16 configuration
and all three Wokwi web assets byte for byte. The assets total 23,871 B.
The checked-in REST flag and localhost forwarding are unchanged.

#### Manual Wokwi Basic acceptance

| Stage | Result and evidence |
| --- | --- |
| 0. Baseline | PASS. Free heap recovered from 40,228 B during startup/service activity to 99,232 B. All sensors were valid and automatic brightness was 179/255. |
| 1. Live curve | PASS. PATCH returned 200, advanced revision 2 to 3, and went from pending to saved with restart-required false. GET returned exactly the two points, 0 lux at 2% and 500 lux at 40%. At about 500.61 lux, output changed from 179 to 102 without restarting. |
| 2. Combined PATCH | PASS. HTTP 200 advanced revision 3 to 4 with persistence pending and restart-required true. The replacement specified Date 3,000 ms, Time 3,000 ms, Indoor 3,000 ms, Time 2,000 ms and Outdoor 3,000 ms, totaling 14,000 ms configured. GET confirmed RGBW `#12345678`, overlay scroll end delay 200 ms, postal code 8001 to 8134 with derived values cleared, timezone `UTC0` and weather request timeout 12,000 ms. The curve and unrelated properties were preserved. |
| 3. Integrity | PASS. Asynchronous resolution advanced revision 4 to 5 and returned Adliswil (47.30997, 8.52462). The identical PATCH returned 200 at revision 5 and stale ETag returned 412. The mixed valid and protected Wi-Fi edit, invalid sequence and duplicate-lux curve each returned 422. Revision 5, Celsius, enabled Wi-Fi, the sequence and the curve were preserved. Persistence was saved and restart-required remained true. |
| 4. Restart and application | PASS. The first verification GET still had the original boot identifier. The subsequent controlled REST restart returned HTTP 202, operation ID 8, status accepted. The software CPU reset passed all startup checkpoints and POST in 3,490 ms. LittleFS mounted and loaded persisted schema 16 data. The ETag changed from `"e0d453c0b26c522beb51ac86f9c2bc6c-5"` to `"c54033c325e6a7903579b32237138ee0-1"`. GET confirmed revision 1, saved persistence, restart-required false, and all modified values retained. |

The invalid manual sequence also violated a cross-property constraint.
Focused host sequence coverage remains recorded above. After restart, logs
showed five enabled entries, both Time durations, and several complete
cycles in the requested order. Automatic brightness stayed at 102/255,
`UTC0` applied, NTP synchronized, and weather retrieval succeeded. The
display ran at about 30 FPS without unexpected watchdog, allocation or
sensor errors. Acceptance covered persisted appearance and timeout values
and logged sequence behaviour. Full visual inspection, exact wall-clock
sequence timing and weather timeout enforcement were outside the manual checks.

#### Resource acceptance

| Metric | Step 34.3 final | Step 34.4.1 baseline | Step 34.4.1 after restart |
| --- | ---: | ---: | ---: |
| Free heap | 102,428 B | 99,232 B | 99,296 B |
| Minimum free heap | 33,284 B | 19,452 B | 24,884 B |
| Largest free block | 94,196 B | 90,100 B | 90,100 B |
| Display stack headroom | 1,356 B | 1,344 B | 1,356 B |
| Weather stack headroom | 2,844 B | 2,848 B | 2,844 B |
| HTTP stack headroom | 4,952 B | 2,676 B | 2,756 B |
| LittleFS used | 61,440 B | 61,440 B | 61,440 B |

Final LittleFS capacity was 131,072 B with 69,632 B free. The lowest
observed minimum free heap was 18,124 B, HTTP stack headroom 2,616 B,
and largest free block 23,540 B during initial service activity. Before
restart, free heap settled at 97,960 B and the largest block at 47,092 B.
The largest block returned to 90,100 B after restart.

The settled free-heap decrease from Step 34.3 is consistent with the
3,216 B increase in static RAM. These samples came from different boots
and workloads, and high-water statistics reset on reboot. The session
showed no progressive memory loss. It leaves fragmentation and leak
behaviour over longer workloads uncharacterized. No further memory
optimization is required for closure.

Finalization reused the accepted firmware and build results. The Basic
ELF profile and manifest were verified again and the extracted filesystem
matched the repository defaults and web assets byte for byte.

### Step 34.4.2 - Web configuration editor

Implemented on clean `main` baseline
`e98b384f97e08ca4f10a3f6fc736a64b0675c0f3`. Manual Wokwi Basic
acceptance is complete. Display, Sensors, and Clock & Weather use a shared
configuration form with page-scoped drafts, If-Match, complete array
replacement and explicit reload after a conflict or ambiguous mutation.
The scheduler serializes PATCH with existing reads and recovery. Dashboard,
Network and System retain their existing scope. See the
[field mapping and editor behavior](WEB_INTERFACE.md#step-3442-field-mapping-and-editing-behavior).

The existing schema 16 REST mapping is authoritative. Global automatic
brightness correction stays read-only. Firmware, the configuration
defaults, REST forwards and partition layout are unchanged. The intermittent
pre-POST restart finding remains open for Step 32 physical hardware
validation.

Focused host verification used `node --test test/web-configuration.test.cjs`.
All four tests passed for patch computation and array replacement,
RGBW and numeric values, conflict/unknown outcomes, and serialized request
handling. Headless Edge with mocked REST verified form mapping, retention
across navigation, Discard, minimal and array PATCHes, sequence movement,
RGBW picker preservation, persistence, validation failures and recovery.
The pages fit without horizontal overflow at 360, 768 and 1,280 px.
These host checks used mocked device responses.

`pio run -e esp32dev`, `pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`, then
`pio run -e esp32dev_wokwi -t buildfs` and
`pio run -e esp32dev_wokwi` with the override cleared all succeeded.
Production and Extended used their retained separate build directories.
ELF verification confirmed REST/web exclusion in Production and
inclusion in both Wokwi builds. Extended was compile-only.

| Profile | Static RAM | Application flash | Change from Step 34.4.1 |
| --- | ---: | ---: | --- |
| Production Basic | 73,404 B | 1,265,082 B | 0 B RAM, 0 B flash |
| Wokwi Extended | 60,064 B | 1,028,834 B | 0 B RAM, 0 B flash |
| Wokwi Basic | 72,580 B | 1,311,114 B | 0 B RAM, 0 B flash |

| Web asset | Actual | Revised approved budget | Headroom |
| --- | ---: | ---: | ---: |
| HTML | 6,868 B | 8,192 B | 1,324 B |
| CSS | 5,677 B | 10,240 B | 4,563 B |
| JavaScript | 37,724 B | 47,104 B | 9,380 B |
| Total | 50,269 B | 65,536 B | 15,267 B |

The offline LittleFS image contains 57,487 B of file payload, including
the unchanged schema 16 defaults, and 19 programmed 4 KiB blocks.
Closure verified the existing Basic ELF and manifest and matched the
extracted assets and defaults byte for byte. No builds or accepted tests
were repeated. `git diff --check` passed.

#### Manual acceptance and restart evidence

The user reported all nine [manual Wokwi Basic acceptance groups A-I](DEVELOPMENT.md#step-3442-manual-wokwi-basic-acceptance)
passed (193/193 checks). The checks accepted configuration editing, page
drafts, minimal PATCH generation, validation, ETag conflicts, persistence,
restart requirements and recovery. The user deliberately restored preferred
settings during testing. The procedure's suggested values were examples.

The separately recorded REST evidence showed HTTP 200 before and after
restart. The boot identifier changed from `d14cd626...` to `40a5da20...`
and the revision changed from 32 to 1. Persistence was saved on both boots,
and restart-required cleared from true to false. The 4,355-byte
configuration payload was identical and remained schema 16.

The serial evidence recorded successful physical settings changes and
deferred persistence, REST PATCH and persistence, and a physical menu
restart. All startup checkpoints completed and POST took 3,491 ms.
LittleFS mounted and loaded the persistent configuration from primary
storage. The seven-entry sequence returned with a configured duration
of 26,000 ms. Wi-Fi, the REST listener and NTP worked. Manual navigation
and automatic sequence progression worked, and the display settled at
30 FPS. The final saved configuration intentionally disabled weather.

#### Runtime resources

| Metric | 34.4.1 final | 34.4.2 pre-restart | 34.4.2 post-restart |
| --- | ---: | ---: | ---: |
| Free heap | 99,296 B | 99,264 B | 109,092 B |
| Minimum free heap | 24,884 B | 5,816 B | 88,248 B |
| Largest free block | 90,100 B | 90,100 B | 102,388 B |
| Display stack headroom | 1,356 B | 1,392 B | 1,404 B |
| Weather stack headroom | 2,844 B | 2,832 B | null |
| HTTP stack headroom | 2,756 B | 2,564 B | 2,764 B |
| LittleFS used | 61,440 B | 90,112 B | 90,112 B |
| LittleFS capacity | 131,072 B | 131,072 B | 131,072 B |

LittleFS utilization was 68.75%, leaving 40,960 B. Settled pre-restart free
heap and largest free block were essentially unchanged from Step 34.4.1.
The historical 5,816 B minimum warrants investigation under RES-01 in Step
34.6 and during Step 32 physical validation. Weather was disabled in the
post-restart sample, the workload differed, and the reboot reset historical
low-water marks. A controlled memory benchmark and comprehensive leak
assessment remain outstanding.

The successful restart passed the LED initialization checkpoints. The
intermittent [pre-POST stall](#step-32-open-software-restart-finding) remains
open for Step 32. The [roadmap](ROADMAP.md#step-34-delivery-order) records the
agreed UX, live application, and location and regional configuration work.

### Step 34.4.2.1 - Web interface UX refinements

Implemented on clean `main` baseline
`8ea0064f7bab194d46813c0f075482b7b2895c7c`, with manual Wokwi Basic
acceptance complete. UX-01 through UX-08 cover the five Display sections, individual
view and overlay selectors, a fixed action/status bar, editing during
deferred persistence, seconds and input ranges, inline validation, POSIX
timezone presets and regional presentation preferences. Display retains
one draft across its sections. The existing PATCH, ownership, deferred
persistence and restart behavior remain in place. RES-01 and the Step 32
pre-POST LED initialization finding remain open.

Eight focused host checks passed with
`node --test test/web-configuration.test.cjs`. The timezone checks cover
standard offsets, fractional offsets and the exact 2026 DST transitions
for the represented DST regions against host IANA data. Mocked REST
checks in headless Edge covered Display navigation and draft retention,
one combined PATCH, consecutive ETags during pending persistence, failed
persistence, validation, RGBW, timezone, conflict and recovery. The fixed
bar and final controls were checked at 360, 768 and 1,280 px without
horizontal overflow in the checked layouts. Live firmware runtime
acceptance remains manual.

Production Basic, Wokwi Extended compile-only and Wokwi Basic built
successfully. Commands were `pio run -e esp32dev`,
`pio run -e esp32dev_wokwi` with
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`, then
`pio run -e esp32dev_wokwi -t buildfs` and
`pio run -e esp32dev_wokwi` with the override cleared. Production and
Extended used their retained separate build directories. ELF verification
confirmed REST/web exclusion in Production and inclusion in both Wokwi
profiles. Firmware size changes versus Step 34.4.2 were 0 B.

| Profile | Static RAM | Application flash |
| --- | ---: | ---: |
| Production Basic | 73,404 B | 1,265,082 B |
| Wokwi Extended | 60,064 B | 1,028,834 B |
| Wokwi Basic | 72,580 B | 1,311,114 B |

| Asset | Actual | Approved budget | Headroom |
| --- | ---: | ---: | ---: |
| HTML | 7,035 B | 8,192 B | 1,157 B |
| CSS | 6,418 B | 10,240 B | 3,822 B |
| JavaScript | 45,704 B | 47,104 B | 1,400 B |
| Total | 59,157 B | 65,536 B | 6,379 B |

The active Wokwi Basic manifest and LittleFS image were verified.
The 131,072 B image contains 66,375 B of file payload with assets and
schema 16 defaults matched byte for byte. Booted filesystem usage
remains part of manual acceptance. `git diff --check` passed.

See the [editor behavior](WEB_INTERFACE.md#step-34421-ux-refinements),
[focused manual acceptance](DEVELOPMENT.md#step-34421-focused-manual-wokwi-basic-acceptance)
and [Wokwi runtime checks](DEVELOPMENT.md#wokwi-runtime-checks).

#### UI quality corrections

Manual Groups A-C passed functionally as reported by the user. Group D
identified the missing Custom POSIX editor in manual use, and visual
review identified alignment and spacing issues. The correction was
accepted in the targeted retest and final visual review.

Display uses wrapping section buttons with a visible selected state.
Regional preferences use consistent human-readable selects. Sensor enable
toggles sit alongside their headings. Shared form sizing keeps field
heights consistent beside validation and RGBW controls. The Custom POSIX
choice is explicit and visible, initializes from the current draft preset,
and preserves unmatched expressions on reload. The acceptance fixture
verified applying and retaining `TST-3:30`. Validation messages distinguish
format, minimum and maximum failures. See the unchanged firmware limits and
[proposed product ranges](WEB_INTERFACE.md#ui-layout-and-range-guidance).

Ten focused Node checks passed. Headless Edge with mocked REST exercised
regional field mappings, Display navigation and draft retention, consecutive
PATCHes, RGBW and custom timezone behavior. Screenshots at 360, 768 and
1,280 px cover General, advanced view appearance, Presence with an invalid
timeout, and Custom POSIX timezone. The final Basic LittleFS image was
rebuilt and compared byte for byte with the web assets and unchanged
schema 16 defaults. The firmware binary and ELF were unchanged and no
firmware builds were repeated.

| Asset | Final | Approved budget | Headroom |
| --- | ---: | ---: | ---: |
| HTML | 7,035 B | 8,192 B | 1,157 B |
| CSS | 7,918 B | 10,240 B | 2,322 B |
| JavaScript | 47,052 B | 47,104 B | 52 B |
| Total | 62,005 B | 65,536 B | 3,531 B |

See the [targeted manual retest](DEVELOPMENT.md#ui-quality-retest).

#### Final horizontal layout refinement

Group R passed all 24 checks as reported by the user, including Custom
POSIX editing and responsive regression. The user accepted the final
horizontal layout and Group F.

Shared form rows now fill equal columns. Presence and NTP align in
three columns, timezone and synchronization interval share a row,
and the custom expression spans the following row. Weather uses a heading
toggle, a full-width provider and paired timing rows. Display and sequence
rows use the same spacing and responsive stacking where applicable.
Checkboxes and color pickers retain compact dimensions.

The ten existing host checks passed. Browser regression with mocked REST
covered configuration behavior and confirmed equal column widths and
control heights at 360, 768 and 1,280 px. Updated screenshots cover
Presence validation, Date and Time, Weather, Display General, Brightness
and view appearance. The Basic LittleFS image was rebuilt with
`pio run -e esp32dev_wokwi -t buildfs` and verified against final
assets and unchanged schema 16 defaults. Firmware binary and ELF hashes
matched before and after packaging. No firmware builds were repeated.

| Asset | Final | Approved budget | Headroom |
| --- | ---: | ---: | ---: |
| HTML | 7,035 B | 8,192 B | 1,157 B |
| CSS | 8,215 B | 10,240 B | 2,025 B |
| JavaScript | 47,102 B | 47,104 B | 2 B |
| Total | 62,352 B | 65,536 B | 3,184 B |

#### Final manual acceptance and runtime diagnostics

The user reported Group A 20/20, Group B 21/21, Group C 28/28,
Group R 24/24 and Group F 21/21. Group D's original Custom POSIX
defect was corrected, and the affected behavior passed retest in
Group R. The final horizontal layout was accepted.

Persistence and controlled restart passed. The boot identifier changed,
the revision reset to 1, persistence reported saved, and restart-required
was false. The supplied pre-restart JSON transcript was corrupted.
Independent byte-for-byte configuration equality across restart remains
unverified from that transcript.

| Final runtime metric | Value |
| --- | ---: |
| Free heap | 99,196 B |
| Minimum free heap | 26,660 B |
| Largest free block | 90,100 B |
| LittleFS used / capacity | 102,400 / 131,072 B |
| Display stack headroom | 1,356 B |
| Weather stack headroom | 3,292 B |
| HTTP stack headroom | 2,844 B |

LittleFS used 78.125% of the partition, leaving 28,672 B. The earlier
3,052 B minimum free heap remains part of RES-01 for Step 34.6
integration and Step 32 physical hardware validation. Final JavaScript
headroom is 2 B under RES-02. Review this budget before substantial
web interface expansion.

RT-01 and RT-02 remain open for immediate display and service
configuration application in Step 34.4.3. RT-03 records recurring
Wokwi clock drift, approximately 1-3 minutes slow before restart
and several seconds slow after restart. Initial synchronization appears
functional. Periodic synchronization and drift correction remain
unverified. The in-depth investigation is deferred to Step 32 physical
hardware testing. Step 34.4.3.2 retains NTP diagnostics improvements. The intermittent pre-POST LED initialization stall
and previously recorded findings remain open.

### Step 34.4.3.1 - Live Display and Overlay configuration

Implemented on clean `main` baseline
`d1b82b5b13ba3f32dda2568c8ae4552c1ce99d87`. Wokwi Basic manual
acceptance is complete. Display General, brightness, sequence, all five
views and both overlays apply during runtime. SettingsUpdated wakes the
display owner, which reads the latest accepted configuration under the
existing snapshot lock. The copy is 1,892 B of static scratch space.
There is no new per-application allocation, task or queue. Existing
brightness mode, manual brightness and automatic curve handoffs are
retained. The curve can be submitted in the same owner turn as acceptance.
Display-only edits leave restart-required false unless an earlier service
edit still requires restart. Schema 16 and deferred persistence are unchanged.

Host checks passed for configuration acceptance and handoff while saves
are deferred, consecutive revisions, restart classification, sequence
replacement and manual fallback, view rendering, active brightness overlay
updates, settings overlay timeout and appearance, and presence/power
presentation regressions. The Node editor checks also passed, including UX-21. Manual Basic
acceptance confirmed runtime stability and the 30 FPS target.

Production Basic and Wokwi Extended were built using their separate build
directories. Commands were `pio run -e esp32dev`,
`pio run -e esp32dev_wokwi` with `PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1`,
then `pio run -e esp32dev_wokwi -t buildfs` and
`pio run -e esp32dev_wokwi` with the override cleared for Basic.
Extended compiled without execution. ELF checks confirmed REST/web
exclusion in Production and inclusion in both Wokwi profiles.

| Profile | Static RAM | Flash | Delta from Step 34.4.2.1 (RAM / flash) |
| --- | ---: | ---: | ---: |
| Production Basic | 73,596 B | 1,266,534 B | +192 B / +1,452 B |
| Wokwi Extended | 60,264 B | 1,033,486 B | +200 B / +4,652 B |
| Wokwi Basic | 72,780 B | 1,312,562 B | +200 B / +1,448 B |

Final web assets after UX-21 are 7,035 B HTML, 8,215 B CSS and 47,099 B
JavaScript, totaling 62,349 B against the 65,536 B budget. JavaScript has
5 B headroom under RES-02.
The active Basic LittleFS image matched the final assets and unchanged
schema 16 defaults byte for byte. `git diff --check` passed.
RES-01, RES-02 and the intermittent pre-POST finding remain open. RT-03
drift investigation stays with Step 32 physical hardware testing.
NTP diagnostics remain planned for Step 34.4.3.2.

See the [focused manual acceptance](DEVELOPMENT.md#step-34431-focused-wokwi-basic-acceptance)
and [Wokwi runtime checks](DEVELOPMENT.md#wokwi-runtime-checks).

#### Group A acceptance and UX-21

The user reported 30/30 functional checks passed in Group A. The View
Appearance card collapsed on Apply because adopting the authoritative
response rebuilt the editor fields and created fresh, closed disclosure
elements. Discard uses the same rebuild path. The editor now restores the
existing View and Overlay disclosure states and scroll position after
rebuilding, while using the accepted response as the draft baseline.
Persistence-only updates retain the form. The focused host and mocked
browser checks cover Apply, Discard, persistence and explicit disclosure
state. The targeted manual retest passed 10/10. UX-21 is closed.

The browser-only correction was packaged into Wokwi Basic LittleFS.
Extracted assets and unchanged schema 16 defaults matched byte for byte.
The Wokwi Basic firmware binary and ELF hashes were unchanged. Final assets
are 7,035 B HTML, 8,215 B CSS and 47,099 B JavaScript, totaling 62,349 B.
JavaScript has 5 B headroom and the combined budget has 3,187 B headroom.

#### Final manual acceptance

| Group | User-reported result |
| --- | ---: |
| A | 30/30 |
| UX-21 targeted retest | 10/10 |
| B | 33/33 |
| C | 30/30 |
| D | 27/27 |
| Total | 130/130 |

D13 initially used a timezone edit. Timezone remains startup-applied.
The corrected retest confirmed that a foreground color edit applies
immediately while a service change keeps restart-required true. RT-01
is closed. The user accepted runtime stability and 30 FPS.

| Persistence evidence | Before restart | After restart |
| --- | --- | --- |
| HTTP | 200 | 200 |
| Configuration length | 4,576 B | 4,576 B |
| ETag | `"71e1b1aa824d8b8968171b4475f64476-38"` | `"1902d551eee07cbcf24079e775b547cb-1"` |
| Persistence | Saved | Saved |
| Restart-required | True | False |

Schema 16 was retained. The visible JSON configurations appeared identical.
Independent byte-for-byte equality was not established. The user accepted
restoration of the original NTP interval.

| Runtime metric | Before restart | After restart |
| --- | ---: | ---: |
| Free heap | 98,988 B | 99,264 B |
| Minimum free heap | 3,444 B | 35,436 B |
| Largest free block | 61,428 B | 51,188 B |
| Display stack headroom | 1,352 B | 1,408 B |
| Weather stack headroom | 3,256 B | 3,460 B |
| HTTP stack headroom | 2,556 B | 2,840 B |
| LittleFS used / capacity | 102,400 / 131,072 B | 102,400 / 131,072 B |

RES-01 retains both the previous 3,052 B and current 3,444 B minimum
heap readings. The largest free block fell by 10,240 B across these
samples while free heap increased by 276 B. The samples came from
different boots, with low-water marks reset by restart. They do not
establish a memory leak.

The existing Wokwi Basic ELF symbol records 1,892 B for the display
scratch configuration, plus a 4 B revision and an 8 B initialization
guard. The source diff removes `_startupViews`, `_startupOverlays` and
`_activeSequence` from the manager. ELF DWARF gives their types as
496 B, 76 B and 1,156 B respectively, totaling 1,728 B removed.
These objects and the scratch bookkeeping account for a 176 B subtotal.
The build-wide static RAM increase was 192 B for Production and 200 B
for both Wokwi builds, leaving 16-24 B of other net build-wide changes.
The scratch configuration explains the replacement of static storage,
while the build sizes measure the net effect.

RT-02 remains open for live DateTime and Weather/Sensor configuration.
RT-03 retains NTP diagnostics in Step 34.4.3.2 and in-depth drift study
in Step 32. UX-22 tracks web status timestamps that appear in 12-hour
format despite local regional preferences. Step 34.4.3.2 should use
consistent browser-local timestamp formatting across pages independently
of matrix time format. Existing Step 32 findings remain open.

Closure retained the host, browser, build, ELF, filesystem and
firmware hash evidence without repeating tests or builds.

### Step 34.4.3.2 implementation and automated verification

Verified on main based on cfd021f44c3a11445159686edb781a87014726e9.
DateTime consumes the latest accepted owner snapshot on its existing task.
Timezone edits update the next local publication. An effective NTP server
or interval change reinitializes native SNTP once while connected, replacing
the pending polling schedule and preserving UTC and synchronization history.
Unchanged reconnections use existing native polling and retry behavior.
See the [REST contract](REST_API.md#ntp-diagnostics) and
[manual acceptance groups](DEVELOPMENT.md#step-34432-manual-acceptance).

| Profile | Static RAM | Flash |
| --- | ---: | ---: |
| Production Basic | 73,964 B (+368 B) | 1,253,878 B (-12,656 B) |
| Wokwi Basic with REST | 73,148 B (+368 B) | 1,300,590 B (-11,972 B) |
| Wokwi Extended, compile-only | 61,064 B (+800 B) | 1,036,610 B (+3,124 B) |

Deltas compare PlatformIO totals against the recorded Step 34.4.3.1 builds.
The three builds and REST/web and Extended-only marker ELF gates passed.
The focused host DateTime and configuration-owner checks passed. The web
host suite passed 11/11, and headless Edge verified diagnostics polling and
browser-local timestamps in en-US and en-GB.

| Web asset | Packaged bytes |
| --- | ---: |
| HTML | 7,543 B |
| CSS | 8,215 B |
| JavaScript | 47,487 B |
| Combined | 63,245 B |
| Combined budget | 73,728 B |
| Combined headroom | 10,483 B |

RES-02 is addressed for the current implementation, subject to manual
filesystem capacity verification. The Wokwi pre-build check enforces the
combined 72 KiB budget and reports individual sizes. The former per-file
limits created artificial constraints for incremental development. The
combined guardrail leaves filesystem capacity and configuration storage
safety as independent constraints. The two budget boundary tests passed.

Wokwi Basic LittleFS packaging passed with the original 131,072 B partition.
All unpacked files matched the source bytes, including schema 16 defaults.
The firmware binary, ELF, map, bootloader, boot app and partition table had
identical SHA-256 hashes before and after packaging. The existing build logs
establish net flash reductions for both Basic profiles. The current maps put
the DateTimeService object at 1,744 B in both Wokwi profiles and show that
the profiles retain different startup and diagnostic sections. The retained
maps provide no Step 34.4.3.1 symbol-level comparison to attribute either
the Basic flash reductions or the 432 B difference between the RAM deltas.

The pristine image had 22 of 32 non-erased blocks (90,112 B). An offline
packing check with all assets and three default-sized configuration copies
(7,218 B each) fit in 26 of 32 non-erased blocks. With three 16 KiB copies,
the packer ran out of space. These are image observations. The last accepted
runtime use was 102,400 B for Step 34.4.3.1. Confirm mounted use and
save/recovery headroom with the new image during manual acceptance.

RES-01 remains open. RT-03 retains periodic synchronization confirmation and
Step 32 physical drift investigation. The intermittent software restart hang
remains not recently reproducible, pending physical hardware verification.
Startup checkpoints, cold-start and software restart checks remain in Step 32.

#### UX-23, DIAG-01 and UX-22 acceptance follow-up

Group A passed 28/28. Group B confirmed the 15-second periodic sync,
live NTP reconfiguration, overdue status and continued clock operation
with invalid servers, retained history and recovery without restarting.
The recorded normal, failure and recovery samples were respectively
34 callbacks at 12,358 ms, 48 at 219,272 ms and 51 at about 390 ms.
B8 and B26-B31 remain pending.

UX-23 places operational NTP and weather on Dashboard and technical NTP
counters on System. Clock & Weather retains resolved coordinates.
DIAG-01 logs initial status and each change once on the DateTime task.
The host test asserts the exact trace sequence. Browser tests passed
desktop and mobile layout, information placement, SVG accessibility,
automatic refresh, unavailable states and en-US, en-GB and de-CH formatting.
The 11 web host regressions, Apply/Discard and persistence browser regression,
budget tests, three builds and ELF gates passed. Extended was compile-only.

For UX-22, the effective Edge hour cycles in the locale tests were h12
(en-US), h23 (en-GB) and h23 (de-CH), while the test host used HH:mm.
This reproduces the formatting difference through browser preferences.
The affected user's browser profile was not inspected.

| Profile | Static RAM | Flash | Flash change from pre-follow-up |
| --- | ---: | ---: | ---: |
| Production Basic | 73,964 B | 1,253,982 B | +104 B |
| Wokwi Basic with REST | 73,148 B | 1,300,714 B | +124 B |
| Wokwi Extended | 61,064 B | 1,036,610 B | 0 B |

Static RAM deltas for the follow-up are 0 B in all three profiles.
Final HTML is 10,535 B (+2,992 B), CSS 8,734 B (+519 B) and JavaScript
48,202 B (+715 B). Combined size is 67,471 B (+4,226 B), with 6,257 B
headroom under the 73,728 B cap. Final LittleFS packaging and byte
comparisons passed for all assets and schema 16 defaults. Firmware and
flash artifact hashes were unchanged by packaging. The pristine image
has 23 non-erased blocks and the offline three-default-copy fixture
has 27 of 32. Group E retains mounted capacity and recovery verification.

RES-01 remains open. RES-02 remains addressed subject to Group E.
Physical RT-03 verification and Step 32 restart checks remain open.
Step 34.4.3.3 retains Weather and Sensor runtime changes.

#### Final web refinements and acceptance through Group C

Group A passed 28/28, Group B 31/31, targeted DIAG-01 and UX-23 regression
10/10, and Group C 33/33. Subtotal 102/102 at that checkpoint.

Services replaces Clock & Weather and the old #clock-weather fragment still
opens it. Services retains DateTime, location and weather controls. Dashboard
retains resolved location and operational synchronization. System displays
technical device diagnostics. All existing REST NTP fields remain available.

UX-22 is closed as expected browser behaviour. The user's console showed
navigator.language and effective locale en-US, Europe/Berlin, h12, preferred
languages en-US, en, pl, de, es, and native output 12/11/2026, 6:36:19 AM.
Browser locale preferences may differ from operating system regional settings.

| Runtime metric | Latest observation |
| --- | ---: |
| Free heap | 97,900 B |
| Minimum free heap | 6,068 B |
| Largest free block | 90,100 B |
| LittleFS | 106,496 / 131,072 B |
| HTTP stack headroom | 2,528 B |
| Display stack headroom | 1,240 B |
| Weather stack headroom | 3,352 B |

Final web assets are 10,162 B HTML, 8,734 B CSS and 47,640 B JavaScript.
The 66,536 B total leaves 7,192 B under the 73,728 B combined budget.
Focused host and browser checks passed. The Basic LittleFS image was rebuilt
and the assets and schema 16 defaults matched their source bytes. Firmware
and flash artifact hashes matched before and after packaging. Prior build and
ELF evidence remains applicable. RES-01 and Group E mounted capacity and
configuration recovery checks remain open.

#### CFG-02 cross-page Apply correction

The browser reproduced the Group D failure on main at baseline cfd021f.
Services Apply sent UTC0 while omitting the edited Display sequence. The
sequence input handler had updated the array draft, including when the
duration field was focused immediately before navigation. Apply serialized
only the active editor. The response refreshed only that editor and any
clean editors. The unsent Display draft retained its older ETag and was
then labelled as an external conflict when compared with the revision from
the browser's own PATCH. These are two effects of the same page-scoped
transaction. Automatic location resolution was not needed to reproduce it.

The web editor now validates all pending page drafts and sends their
changed fields in one merge PATCH with the accepted ETag. The authoritative
response updates every editor's baseline. The serialized poller and If-Match
conflict protection still apply. Discard and Reload configuration remain
scoped to the selected editor. The new headless browser regression exercises
cross-page Apply, a focused numeric edit, multiple Display sections, mixed
Weather changes, ETags, persistence polling, and external conflict recovery.
The existing web host tests and browser regressions cover editor appearance,
Dashboard and Services behaviour.

Final assets are 10,162 B HTML, 8,734 B CSS and 48,378 B JavaScript.
The 67,274 B total leaves 6,454 B under the 73,728 B combined guardrail.
Packaging uses the existing 131,072 B LittleFS partition and schema 16
defaults. Firmware and flash artifact hashes are preserved.

Group A-C, DIAG-01 and UX-23 acceptance remain recorded. Group D24 passed in
isolation and D27-D38 restart tests were reported passed. Combined Apply was subsequently verified in final acceptance below.
RES-01 records a minimum free heap of 1,620 B and
a largest free block decrease from 47,092 B to 40,948 B while current free
heap stayed at approximately 98,444 B.

### Step 34.4.3.2 final acceptance

Completed on 11 December 2026 on main, based on cfd021f.

| Manual group | Passed |
| --- | ---: |
| A | 28/28 |
| B | 31/31 |
| DIAG-01 and UX-23 targeted regression | 10/10 |
| C | 33/33 |
| Final UX-23 retest | 7/7 |
| D | 38/38 |
| CFG-02 targeted regression | 28/28 |
| E | 33/33 |
| **Total** | **208/208** |

Live DateTime configuration is accepted. UX-22, UX-23, DIAG-01 and CFG-02
are closed. Against the running Wokwi REST implementation, cross-page
Apply sent one combined merge PATCH with all pending changes and refreshed
every editor from the accepted result. The user's own revision no longer
triggered a false conflict. Genuine external revisions still blocked stale
Apply. The REST contract and legacy #clock-weather bookmark are preserved.

| Group E measurement (B) | Initial | Six saves | Restored before restart | After restart |
| --- | ---: | ---: | ---: | ---: |
| Free heap | 98,348 | 97,048 | 98,344 | 98,664 |
| Minimum free heap | 1,808 | 1,808 | 1,808 | 25,396 |
| Largest free block | 86,004 | 86,004 | 86,004 | 90,100 |
| LittleFS used | 106,496 | 106,496 | 106,496 | 106,496 |
| LittleFS capacity | 131,072 | 131,072 | 131,072 | 131,072 |
| Display stack headroom | 1,352 | 1,352 | 1,352 | 1,364 |
| Weather stack headroom | 3,352 | 3,352 | 3,352 | 3,348 |
| HTTP stack headroom | 2,612 | 2,612 | 2,612 | 2,916 |

| Checkpoint | ETag | Persistence | Restart required | Active NTP interval (ms) | Successful syncs |
| --- | --- | --- | --- | ---: | ---: |
| Initial | `"840dc8eab99fc64cd872edeab92e4448-5"` | Saved | true | 15,000 | 7 |
| Six saves | `"840dc8eab99fc64cd872edeab92e4448-11"` | Saved | true | 60,000 | 15 |
| Restored before restart | `"840dc8eab99fc64cd872edeab92e4448-12"` | Saved | false | 3,600,000 | 17 |
| After restart | `"51e9921962da1facf5a1fba3b2dbe62f-1"` | Saved | false | 3,600,000 | 1 |

NTP was synchronized at all checkpoints. Restoring the original Weather
interval cleared restart-required. The boot identifier changed and the
revision reset to 1. Both the pre- and post-restart configuration responses
were 4,562 B, and the user confirmed all restored values were retained.

| Web asset | Final size |
| --- | ---: |
| HTML | 10,162 B |
| CSS | 8,734 B |
| JavaScript | 48,378 B |
| Combined | 67,274 B |
| Combined budget | 73,728 B |
| Budget headroom | 6,454 B |
| Mounted LittleFS remaining | 24,576 B |

RES-02 is addressed for this implementation. Continue monitoring asset and
filesystem capacity. Group E observed no progressive heap loss, persistent
LittleFS growth, allocation failures or watchdog resets. Its recovery
evidence covers the restored configuration and successful restart.
Maximum-sized configuration recovery and interrupted-write recovery were
outside that manual run. Existing isolated storage evidence and outstanding
checks are retained.

RES-01 remains open, including the earlier 1,620 B minimum and largest
block decrease from 47,092 B to 40,948 B. Physical RT-03 verification and
Step 32 cold-start and software restart validation remain open. Existing
automated test, build, ELF, browser and LittleFS packaging evidence is
retained. Step 34.4.3.3 live Weather and Sensor configuration is next.

### Step 34.4.3.3 implementation and automated verification

Implemented on main from clean baseline 38b6e52. Manual acceptance remains
pending. Weather and Location consume the latest accepted owner snapshot
without waiting for persistence. The Weather task rechecks the configuration
epoch after blocking work, and display freshness rejects observations from
obsolete epochs. Geocoding continues to use the location generation and
existing persistence path. Disabling defers further retrieval and lookup
until reenablement. Update and retry intervals are measured from request
completion, with Retry-After as a floor. Request timeout affects subsequent
requests and stale timeout reevaluates the current observation.

Ambient light, indoor temperature and presence use the existing live
sensor and display policy paths. Presence reevaluates inactivity with its
existing activity history and fail-open rules. Weather, Location and the
supported sensor settings apply without requiring restart. Startup Wi-Fi
comparison remains in place. Schema 16 and the REST write surface are
unchanged.

| Profile | Static RAM | Flash |
| --- | ---: | ---: |
| Production Basic | 72,860 B (-1,104 B) | 1,253,826 B (-156 B) |
| Wokwi Basic with REST | 72,036 B (-1,112 B) | 1,300,222 B (-492 B) |
| Wokwi Extended, compile-only | 59,968 B (-1,096 B) | 1,038,642 B (+2,032 B) |

Deltas are against the accepted Step 34.4.3.2 builds. The three builds,
ELF REST/web and Extended profile gates, deterministic service checks,
configuration-owner host checks, 11 web host tests and focused browser
regressions passed. Wokwi Basic LittleFS packaging passed an exact byte
comparison with current web assets and schema 16 defaults.

Final assets are 10,162 B HTML, 8,734 B CSS and 48,359 B JavaScript.
The 67,255 B total leaves 6,473 B under the combined budget.
LittleFS remains 131,072 B. The previous mounted measurement was
106,496 B. The new mounted measurement is pending Group F.

The [manual acceptance groups](DEVELOPMENT.md#step-34433-manual-acceptance)
distinguish Wokwi checks, controlled network cases and physical work.
RES-01, continued RES-02 monitoring, physical RT-03 and Step 32 physical
restart validation remain open.

#### UX-24 Dashboard location refresh

On main based on 38b6e52, Group A passed 36/36 and Group B was
reported 34/34, with UX-24 requiring a targeted retest. Runtime location
resolution, weather retrieval, persistence and restart classification
passed manual testing.

Dashboard rendered resolved location from the accepted configuration
snapshot. Once persistence was Saved, Dashboard stopped polling that
snapshot even though asynchronous resolution could still change it.
Entering a configuration editor triggered a read. The browser regression
reproduced the stale Zurich label while Dashboard stayed visible.

Dashboard now participates in the existing serialized configuration poll
every two seconds. The existing renderer clears the label for unresolved
snapshots and shows the latest accepted resolved location. Configuration
observation continues to protect unsaved drafts and detect genuine ETag
changes. The regression covers invalid location, Disabled weather, recovery
and successive accepted locations while Dashboard remains visible.

| Resource (B) | Final Group A | Final Group B |
| --- | ---: | ---: |
| Free heap | 99,080 | 99,596 |
| Minimum free heap | 2,428 | 2,428 |
| Largest free block | 90,100 | 90,100 |
| LittleFS used | 106,496 | 106,496 |
| Display stack headroom | 1,328 | 1,328 |
| Weather stack headroom | 3,456 | 3,456 |
| HTTP stack headroom | 2,640 | 2,608 |

Final Group B returned ETag `"369594f3f03cdc33902908bcaa539cab-20"`
and configuration length 4,562 B at schema 16. CH 8001 resolved to
Zurich. Weather was enabled at 900,000 ms. Persistence was Saved and
Restart Required was false. All four readings were valid. NTP was
synchronized with an active interval of 3,600,000 ms.

Final assets are 10,162 B HTML, 8,734 B CSS and 48,385 B JavaScript.
The 67,281 B total leaves 6,447 B under the 73,728 B guardrail.
RES-01, continued RES-02 monitoring, controlled interruption and physical
verification remain open. Include the Dashboard configuration polling
overlap in the resource checks.

All 11 web host tests and the focused Dashboard and cross-page Apply
browser regressions passed. The rebuilt Wokwi Basic LittleFS image matched
the source assets and schema 16 defaults byte-for-byte. The firmware,
ELF, map, bootloader, boot app and partition table SHA-256 hashes matched
before and after packaging. The applicable build and ELF evidence was
retained and git diff --check passed.

### Step 34.4.3.3 final acceptance

Wokwi Basic acceptance complete on main from baseline 38b6e52.

| Group | Passed | Excluded or deferred |
| --- | ---: | ---: |
| A. Live Weather | 36/36 | 0 |
| B. Live location, manually reported | 34/34 | 0 |
| UX-24 targeted | 12/13 | 1 |
| C. Ambient light and indoor temperature | 36/36 | 0 |
| D. Presence and inactivity | 39/39 | 0 |
| E. Combined configuration | 35/35 applicable | 7 |
| F. Persistence, restart and resources | 36/36 | 0 |
| **Total** | **228/236** | **8** |

UX-24 is closed. Continuous Dashboard configuration polling showed
asynchronous location invalidation, resolution and recovery after Saved.
The provider did not resolve the Berlin postcode in U2. That
provider-dependent check remains under LOC-01 for Step 34.4.4.

The Group E merge PATCH and restoration responses directly confirmed all
eight requested Display, DateTime, Weather and Sensor changes. CFG-02
remains closed. The no-op returned HTTP 200 and the invalid combined PATCH
returned HTTP 422 with `validation_failed`. E31-E37 were excluded because
`services.wifi.connectionTimeoutMs` is outside the writable REST surface.
The combined candidate was rejected atomically. Existing automated
startup-only restart classification evidence is retained. Revision 31 to
33 directly supports two effective changes. E16-E20 and E27-E30 remain
manually reported, including the consecutive Apply and physical menu checks.

| Group F checkpoint | Boot identifier | Revision | JSON length | Persistence | Restart required |
| --- | --- | ---: | ---: | --- | --- |
| Before restart | `59778b4d15ce2938b58d4adf3c252aba` | 34 | 4,565 B | Saved | false |
| After restart | `df2a155065f30191eb820e443c527b66` | 1 | 4,565 B | Saved | false |

PowerShell exact case-sensitive JSON string comparison returned True for
`$beforeRestart.Content -ceq $afterRestart.Content`. All nine modified
Weather and Sensor fields survived restart. The user verified persisted
disabled sensors, automatic brightness fallback and presence OFF.

Normal operation was restored and saved at revision 2 of the new boot,
with 4,567 B of configuration JSON. CH 8134 resolved to Adliswil.
Weather was enabled with update 900,000 ms, retry 60,000 ms, request
timeout 10,000 ms and stale timeout 3,600,000 ms. Ambient light, indoor
temperature and presence were enabled. Presence used 30,000 ms, dimmed
mode and 10% dim brightness. Automatic brightness was active, all sensors
were valid, the display was ACTIVE, persistence was Saved, restart required
was false, and NTP was synchronized at 3,600,000 ms.

| Resource (B) | Pre-restart | Post-restart observation start | Final |
| --- | ---: | ---: | ---: |
| Free heap | 99,460 | 99,508 | 99,780 |
| Minimum free heap | 4,384 | 21,544 | 21,544 |
| Largest free block | 38,900 | 49,140 | 49,140 |
| LittleFS used | 106,496 | 106,496 | 106,496 |
| LittleFS total | 131,072 | 131,072 | 131,072 |
| Display stack headroom | 1,328 | 1,228 | 1,228 |
| Weather stack headroom | 3,360 | 3,372 | 3,372 |
| HTTP stack headroom | 2,616 | 2,612 | 2,612 |

Approximately five minutes of continuous Dashboard operation showed no
progressive heap deterioration, filesystem growth, allocation failures,
watchdogs or unexpected resets. Minimum free heap is a boot-session
low-water mark. The post-restart low-water mark belongs to the new boot.
RES-01 remains open, including the earlier 2,428 B minimum and largest
contiguous block observations. Long-duration stability remains unverified.

The final ELF DWARF sizes attribute the bulk of the static RAM reduction to
replacing the 964 B startup ServicesConfig with a 48 B WiFiConfig, and
removing the Weather request queue control block (92 B), payload buffer
(128 B) and pointer (4 B). These removals explain 1,140 B before offsets
from new fields, padding and other build-wide changes. Recorded net
reductions were 1,104 B, 1,112 B and 1,096 B across the three profiles.

Final assets are 10,162 B HTML, 8,734 B CSS and 48,385 B JavaScript.
The 67,281 B total leaves 6,447 B under the 73,728 B budget. Mounted
LittleFS had 24,576 B available. Existing automated service and owner,
web host, browser, standard build and ELF checks are retained. The Wokwi
Basic image matched the assets and schema 16 default configuration
byte-for-byte, and packaging preserved the firmware artifact hashes.

At Step 34.4.3.3 closure, LOC-01, CFG-01, RES-01, ongoing RES-02 monitoring,
controlled Weather and network interruption, maximum-sized configuration
persistence, interrupted-write recovery, RT-03 and Step 32 physical
cold-start and software restart verification remain open, along with
long-duration resource and stability verification.

### Step 34.4.3.4 integrated live configuration acceptance

Completed as a documentation-only checkpoint on main from baseline
92a2e39ec20e573c1f0db66ca18fc5cb721da72b. The existing records cover the
integration criteria for the supported live configuration scope. The
checkpoint and parent Step 34.4.3 are complete. RT-02 is resolved for
the accepted Wokwi Basic scope.

| Step | Passed manual checks | Evidence record |
| --- | ---: | --- |
| 34.4.3.1 | 130 | [Display and Overlay acceptance](#final-manual-acceptance) |
| 34.4.3.2 | 208 | [DateTime and web acceptance](#step-34432-final-acceptance) |
| 34.4.3.3 | 228 | [Weather and Sensor acceptance](#step-34433-final-acceptance), eight excluded or deferred |
| **Total** | **566** | Existing automated verification is separate |

| Integration criterion | Reconciled evidence |
| --- | --- |
| Configuration ownership and validation | Architecture and owner regressions establish a single accepted configuration and task-owned runtime handoffs. Step 34.4.3.3 Group E REST responses corroborate atomic validation, HTTP 200 for a no-op and HTTP 422 for an invalid combined candidate. |
| Combined cross-domain changes | Group E PATCH and restoration responses corroborate all eight requested Display, DateTime, Weather and Sensor changes. Revision 31 to 33 corroborates two effective changes. E16?E20 and E27?E30 remain manually reported for the consecutive Apply and physical menu scenarios. |
| Runtime application and service interactions | Display and Overlay changes were accepted while restart-required remained true for a startup-only service change at the time. DateTime/NTP changes, Weather and location updates, sensor fallback/recovery and presence behaviour were accepted in the later steps. UX-24 verifies Dashboard convergence after asynchronous location resolution. Deterministic host coverage supplements the manual evidence for obsolete results and policy changes. |
| Persistence and restart | All three steps recorded accepted saves and restart. Steps 34.4.3.1 and 34.4.3.2 did not establish byte-for-byte equality from their restart records. Step 34.4.3.3 Group F recorded exact case-sensitive equality of pre- and post-restart JSON response strings and verified the nine modified Weather and Sensor settings. |
| ETag and restart classification | The running REST CFG-02 retest verified global Apply, accepted revision adoption and stale Apply protection. Group E31?E37 were excluded because Wi-Fi writes fall outside REST permissions. Retained automated owner verification covers startup-only Wi-Fi classification and clearing when restored to the boot value. |

The eight exclusions and deferrals are the seven Group E REST-restricted
checks and UX-24 U2. U2 remains under LOC-01 because the provider did not
resolve the Berlin postcode. Existing host, browser, build, ELF and
LittleFS evidence was reused. No tests or builds were repeated at closure.

| Outstanding verification or work | Roadmap assignment |
| --- | --- |
| LOC-01 location search, including U2, and CFG-01 regional schema restructuring | Step 34.4.4, next |
| RES-01 transient heap pressure and continued RES-02 capacity monitoring | Step 34.6, with physical resource checks in Step 32 as appropriate |
| Controlled in-flight Weather requests and network interruption | Step 34.6, with corresponding physical checks in Step 32 where applicable |
| Maximum-sized configuration persistence and interrupted-write recovery | Step 34.6 |
| Long-duration stability and resource measurements | Steps 34.6 and 32 |
| Physical RT-03, sensor verification, cold start and software restart | Step 32 |

These checks remain open. No material integration gap requires an additional
checkpoint before Step 34.4.4.

### Step 34.4.4 implementation and verification

Implemented from clean main at 0c974f86d350635ce201f6f5fe12822ae13ae976.
Schema 17 stores city or postal code in `device.location.searchTerm`
and regional formats in `display.use24HourFormat` and `display.dateFormat`.
The legacy decoder copies the postal string exactly and retains accepted
coordinates while migrating the view fields. Normal validated storage
persists the migrated document. Both shipped defaults retain their prior
setting values. REST accepts the schema 17 paths and rejects obsolete paths
and writes to derived location data.

Search terms are limited to 63 UTF-8 bytes. Open-Meteo receives percent-encoded
search input and the configured country. Selection uses the first valid
country-matching result in provider order. Existing Weather and configuration
handoffs handle invalidation, stale results and persistence. Physical Time
Format still uses the existing settings binding. The browser's timestamp
formatting remains independent.

The focused host checks passed exact canonical schema 16 migration with
non-default settings and leading zeroes, configuration owner and atomic
PATCH checks, geocoding fixtures, DateTime and Weather regressions. All 11
web host tests and the focused browser tests passed. Older migration and
storage diagnostics compiled in Extended and were not executed there.
The REST/web and Extended profile ELF gates passed. The final Wokwi Basic
LittleFS image was unpacked and all files matched the source schema 17
defaults and web assets byte-for-byte.

| Profile | Static RAM | Flash |
| --- | ---: | ---: |
| Production Basic | 73,108 B (+248 B) | 1,256,186 B (+2,360 B) |
| Wokwi Basic with REST | 72,284 B (+248 B) | 1,302,686 B (+2,464 B) |
| Wokwi Extended, compile-only | 60,168 B (+200 B) | 1,044,850 B (+6,208 B) |

Deltas are relative to the accepted Step 34.4.3.3 builds. Final assets are
10,162 B HTML, 8,734 B CSS and 48,660 B JavaScript, totaling 67,556 B.
The 73,728 B combined budget leaves 6,172 B. LittleFS remains 131,072 B.
Mounted use and real provider coverage await targeted manual acceptance.

LOC-01 and CFG-01 remain open until the [targeted manual acceptance](DEVELOPMENT.md#step-3444-targeted-manual-acceptance)
passes. Step 32 physical and Step 34.6 integration and resource checks
remain open.

### Step 34.4.4 final acceptance

Final review on main from baseline 0c974f86d350635ce201f6f5fe12822ae13ae976.
All Wokwi Basic manual acceptance groups were reported passed.

| Group | Passed |
| --- | ---: |
| A. Schema migration | 18/18 |
| B. Location search | 20/20 |
| C. Regional preferences | 22/22 |
| D. Persistence and final integration | 27/27 |
| **Total** | **87/87** |

Group A used a prepared, strictly validated schema 16 fixture derived from
the baseline commit. It was not an export written by running schema 16
firmware. The isolated LittleFS matched staging byte-for-byte and booted
the existing schema 17 Basic firmware. Compare-Migration.ps1 reported
HTTP 200 and exact structural equality with expected schema 17 JSON.
The three mappings and legacy key removal were verified, with unrelated
settings and resolved Adliswil coordinates retained. No geocoding caused
solely by migration was reported.

Group B resolved CH/8134, CH/Adliswil, DE/Berlin, PL/Gdynia and GB/London.
DE/10115 remained unresolved, an accepted provider limitation. Invalid
input handling, invalidation, recovery, fresh Weather, asynchronous
Dashboard refresh and live persistence passed. UX-24 regression was
accepted. The final location was CH/Adliswil, resolved Adliswil at
47.30997, 8.52462.

Group C accepted the regional preferences group, removal of view-specific
format controls, live matrix formatting, physical Settings menu consistency,
browser-local timestamp independence and combined Display/Services Apply.
Revision 10 to 14 is consistent with four effective changes. The final
settings were 12-hour time, dayMonth, Fahrenheit and a 600,000 ms Weather
update interval.

| Captured state | ETag | Length | Persistence | Restart required |
| --- | --- | ---: | --- | --- |
| Group A migrated | `e3bf215a9d84462dd6de2abe045f67cf-1` | 4,572 B | Saved | false |
| Group B final | `525572239eeadeeaabf5af053f94a055-10` | 4,575 B | Saved | false |
| Group C final and Group D pre-restart | `525572239eeadeeaabf5af053f94a055-14` | 4,579 B | Saved | false |
| Group D post-restart, before restoration | `0be56ed2377760c166b5f638f18c275b-1` | 4,579 B | Saved | false |

Group D software restart through the physical Settings menu succeeded.
PowerShell exact case-sensitive JSON comparison returned True. Sensors were
valid, NTP synchronized and Weather operational after restart. The user
reported restoration and final operational checks passed. Supplied REST
evidence ends at the post-restart state before restoration.

| Resource (B) | A | B | C | D post-restart |
| --- | ---: | ---: | ---: | ---: |
| Free heap | 99,596 | 99,192 | 99,184 | 99,560 |
| Minimum free heap | 32,404 | 1,280 | 1,280 | 32,404 |
| Largest free block | 90,100 | 57,332 | 57,332 | 90,100 |
| LittleFS used | 106,496 | 106,496 | 106,496 | 106,496 |
| Display stack headroom | 1,336 | 1,396 | 1,396 | 1,220 |
| Weather stack headroom | 3,416 | 3,288 | 3,288 | 3,412 |
| HTTP stack headroom | 2,628 | 2,556 | 2,556 | 2,936 |

Groups B and C share a boot. Groups A and D are separate boot sessions,
so their low-water marks measure different sessions. The 1,280 B minimum
and largest-block observations remain under RES-01 for Step 34.6.
RES-02 capacity monitoring also remains open. Mounted LittleFS had
24,576 B available of 131,072 B. Final web assets total 67,556 B, leaving
6,172 B under the 73,728 B budget.

LOC-01 and CFG-01 are closed within the verified Wokwi Basic scope. Existing
automated, build, ELF, browser and packaging evidence was retained. The
normal schema 17 Basic artifacts match their preserved copies, and the
normal image differs from the isolated migration image. The retained
normal unpacking matches current assets and schema 17 defaults. No builds,
tests or packaging were repeated for closure. Physical runtime verification
including RT-03 and Step 32 restart checks remains open. Step 34.5 is next.

### Step 34.5 implementation and automated verification

Verified on `main` from Step 34.4.4 commit
`ca167a011d7c2ab4da2d99a8e1c28db65cf834b3`. The System page adds
Administration cards and dialogs for password change, restart and factory
reset. The existing browser scheduler serializes administration with
polling and configuration Apply. Restart recovery checks the ETag boot ID.
Factory reset recovery checks for a new boot and explains how to reconnect
and authenticate. Firmware, configuration schema and flash layout retain
the Step 34.4.4 implementation.

| Build | Command | Static RAM | Application flash |
| --- | --- | ---: | ---: |
| Production Basic | `pio run -e esp32dev` | 73,108 B | 1,256,186 B |
| Wokwi Basic with REST | `pio run -e esp32dev_wokwi` | 72,284 B | 1,302,686 B |
| Wokwi Extended, compile-only | `pio run -e esp32dev_wokwi` with `PLATFORMIO_BUILD_SRC_FLAGS='-D DIAGNOSTICS_LEVEL=1'` | 60,168 B | 1,044,850 B |

All firmware size deltas versus Step 34.4.4 are 0 B. Production and Extended
used isolated build directories. ELF inspection confirmed Xtensa binaries,
REST/web routes and symbols in both Wokwi profiles, and their absence from
Production. The credential and configuration-storage diagnostic run symbols
were present only in Extended. Extended diagnostics compiled only.

Passed `node --test test/web-configuration.test.cjs` (11 checks),
`python test/web-asset-budget.test.py` (2 checks), and
`python test/run-date-time-host.py` (DateTime, Weather and geocoding, using the
Visual Studio x64 developer environment). The Administration, shared draft
and DateTime browser scripts passed with headless Edge. Administration
verified mocked reauthentication, rejection, uncertainty, request
serialization, and boot recovery and timeout. Native HTTP Basic prompts
and real device operations remain part of manual acceptance.

Final assets are 11,571 B HTML, 8,907 B CSS and 52,951 B JavaScript, totaling
73,429 B (+5,873 B). The 73,728 B budget leaves 299 B. Git uses LF for the
web assets so checkout line endings preserve the packaged byte count.
With the diagnostics override cleared, `pio run -e esp32dev_wokwi -t buildfs`
built the 131,072 B image. Unpacking with `mklittlefs` confirmed schema 17
and exact SHA-256 matches for the four input files. The six Wokwi Basic
firmware artifacts retained their hashes across filesystem packaging.

The [four manual acceptance groups](DEVELOPMENT.md#step-345-web-administration-manual-acceptance)
and provisional System layout review are pending. RES-01 (including the
1,280 B prior heap low-water mark) and RES-02 remain in Step 34.6. Mounted
filesystem usage after this change and physical network recovery await
manual validation.

### Step 34.5.1 Administration refinement and UX-25

D1 is finalized. Administration stays on the System page. The two-column
cards now use heading icons and align row actions. The three native dialogs
share a neutral card surface, dimmed backdrop, close control, input styles and
separated actions. Cancel receives initial focus. The factory-reset
confirmation retains its destructive styling.

UX-25 was observed in the initial Wokwi Basic review. The System page
periodically requested `/api/v1/diagnostics`, which updates the resource
readings and Last checked timestamp. Uptime is sourced from
`/api/v1/system`, which the prior scheduler only loaded on startup, manual
refresh or recovery. The scheduler now polls that existing endpoint on the
System page on the same 10-second cadence as diagnostics. Manual refresh and
the boot-change path still read uptime from the device.

The following observations are from the initial Step 34.5 Wokwi Basic review.

| Metric | Initial | Stabilized |
| --- | ---: | ---: |
| Free heap | 42,192 B | 99,076 B |
| Minimum free heap | 9,680 B | 9,664 B |
| Largest free block | 9,716 B | 90,100 B |
| LittleFS used | 110,592 B | 110,592 B |
| HTTP stack headroom | 2,796 B | 2,796 B |
| Display stack headroom | 1,396 B | 1,396 B |
| Weather stack headroom | 3,336 B | 3,320 B |

Free heap and the largest free block recovered. The cause of the transient
consumption remains unknown. RES-01 and RES-02 remain open under Step 34.6.

Verified from `main` at `ca167a011d7c2ab4da2d99a8e1c28db65cf834b3`.
The web configuration host checks, asset-budget tests and headless Edge
Administration, shared-draft and DateTime suites passed. The Administration
suite verifies keyboard cancellation and focus, desktop card alignment,
320 px dialog layout, aligned password fields, shared visibility, neutral
container and destructive confirmation styling, and mocked uptime across
successive polls, manual refresh and restart.

The LF web assets are 12,406 B HTML, 9,845 B CSS and 53,191 B JavaScript
(75,442 B total). The standard Wokwi Basic `pio run -e esp32dev_wokwi -t buildfs`
stopped at the existing 73,728 B asset check. The refined assets need at least
1,714 B of additional budget at their current sizes. The guard stays in place.
An isolated 131,072 B image at `.pio/step3451-verification/littlefs.bin`
was built and unpacked with `mklittlefs` using 4,096 B blocks and 256 B pages.
The schema 17 configuration and all three web assets matched by SHA-256.
The existing normal image and six firmware artifacts retained their hashes.
No firmware rebuild or repeat ELF checks were necessary.

#### Step 34.5.1 normal Wokwi image restored

The temporary 80 KiB (81,920 B) combined limit applies to both normal
Wokwi builds and filesystem packaging pending the Step 34.6 storage
evaluation. The earlier asset-budget tests verified the old exact limit
and overflow using generated fixtures. They passed independently of the
75,442 B checkout assets that exceeded the old limit. The suite now also
runs the actual pre-build check against the checkout.

System uptime now uses days, hours, minutes and whole seconds. Its
10-second polling cadence and manual refresh path are unchanged. The
three asset-budget tests, 12 web host checks and the Administration,
shared-draft and DateTime headless Edge suites passed.

On main at ca167a011d7c2ab4da2d99a8e1c28db65cf834b3, after confirming
Wokwi was stopped, both `pio run -e esp32dev_wokwi` and
`pio run -e esp32dev_wokwi -t buildfs` exited 0. Static RAM was 72,284 B
and application flash was 1,302,686 B. All six firmware artifact hashes
matched their pre-build values. The manifest points to the normal
131,072 B image at `.pio/build/esp32dev_wokwi/littlefs.bin` with SHA-256
`5F58E0796C33336A80AC08C450B10A702CAD4CC3B0435A944C1DF4F6FB08463B`.
Unpacking verified all four files against the source by SHA-256. The
configuration remains schema 17, and the image contains 12,406 B HTML,
9,845 B CSS and 53,741 B JavaScript, totaling 75,992 B with 5,928 B of
budget headroom. Manual acceptance remains pending.

### Step 34.5.2 acceptance corrections

User-reported Wokwi Basic acceptance was A 41/41, B 15/15, C 28/29 and
D provisionally 42/43, pending confirmation of the outstanding manual
checks. C12 and D15 concern UX-27. UX-25 was manually verified and closed.
For AUTH-01, the user supplied these targeted REST statuses.

| Credential | Before factory reset | After factory reset |
| --- | ---: | ---: |
| Custom administrator password | 200 | 401 |
| Default administrator password | 401 | 200 |

AUTH-01 is closed as incorrect test preparation. Authentication and
credential storage were unchanged. The REST captures and manual counts
above are user-supplied evidence.

- UX-26 now focuses New password for empty or invalid input, then Confirm
  password for missing or mismatched confirmation. Cancel retains initial focus.
- UX-28 came from literal ASCII question marks in the JavaScript source.
  Rephrased the reset text and corrected the affected range and progress
  strings in the same Administration code.
- UX-29 reduces password field-group spacing and checkbox row height.
  The targeted retests are in
  [DEVELOPMENT.md](DEVELOPMENT.md#step-3452-targeted-manual-regression).

#### UX-27 investigation

User-supplied REST evidence shows a new boot ID after both operations.
After restart the revision returned from 2 to 1, configuration bytes and
custom credentials were preserved, and uptime was 1,084,997 ms. The
preceding diagnostics sample showed NTP sync age near 146 s. After factory
reset, uptime went from 1,196,202 ms before reset to 1,378,294 ms in the
final sample, NTP sync age was 146,389 ms, and the factory configuration
and default credentials were restored. The NTP age is a different metric
and does not independently establish timer continuity.

[RestDevelopmentServer.cpp](../src/services/RestDevelopmentServer.cpp#L40)
reads `esp_timer_get_time()`, converts microseconds to milliseconds using
64-bit arithmetic, and samples it on each System request
([lines 780–782](../src/services/RestDevelopmentServer.cpp#L780)).
[RestReadModel.cpp](../src/services/RestReadModel.cpp#L34) writes the
64-bit value as `uptimeMs`, then the server serializes the document and
sends it ([lines 831–834](../src/services/RestDevelopmentServer.cpp#L831)).
There is no retained application uptime counter, boot offset or wall-clock
input along this path. A 32-bit microsecond rollover at about 72 minutes
and a 32-bit millisecond rollover at about 49.7 days do not apply.
The linked ESP32 LACT timebase uses a 64-bit counter at two ticks per
microsecond, giving a range on the order of 292,000 years. Exact browser
integer representation of milliseconds reaches about 285,000 years.

Both completed operations reach the same
[`ESP.restart()` path](../src/main.cpp#L676), which calls `esp_restart()`
in Arduino-ESP32. Startup generates the configuration boot ID separately
([main.cpp](../src/main.cpp#L562)). ESP-IDF documents that restart runs the
application from startup again. The Wokwi firmware map links the
ESP32 LACT implementation, and the installed headers identify ESP-IDF
5.5.5. Its timer startup explicitly loads zero into both halves of the
counter. See the [software-reset contract](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/api-reference/system/misc_system_api.html#software-reset)
and [ESP-IDF 5.5.5 timer initialization](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_timer/src/esp_timer_impl_lac.c#L207-L225).

The Wokwi observations are consistent with a simulator timebase or reset
limitation. The exact mechanism was not independently reproduced or
established. The source investigation found no application defect in the
uptime path. Keep the existing implementation and verify on physical
hardware during Step 32.

User-reported mounted LittleFS use was 118,784 B of 131,072 B (90.63%),
leaving 12,288 B. Storage evaluation, RES-01 and RES-02 remain in Step 34.6.

Verified on main at ca167a011d7c2ab4da2d99a8e1c28db65cf834b3. The
12 web host checks, three asset-budget tests (including the actual
checkout through the pre-build guard), and three headless Edge suites
passed. The Administration suite used mocked requests and verified the
validation focus order and reset notification.

Both `pio run -e esp32dev_wokwi` and `pio run -e esp32dev_wokwi -t buildfs`
exited 0 with Wokwi stopped. Basic reported 72,284 B static RAM and
1,302,686 B application flash. All six firmware hashes matched before
and after. The manifest-selected normal 131,072 B LittleFS image has
SHA-256 `0529EE310FE294F326B28B7147F7021DA57B2889CA30667850593A6001684474`.
Unpacking verified all four packaged files against their sources and
confirmed schema 17. Packaged assets total 76,162 B (HTML 12,406 B, CSS
9,951 B, JavaScript 53,805 B), leaving 5,758 B under the 80 KiB cap.

#### UX-29 measured spacing correction

The user manually passed UX-26 and rejected the previous UX-29 spacing
adjustment. Headless Edge at 100% zoom compared the previously packaged
stylesheet with the revised stylesheet using the current application markup.
The shared editor rule placed 10.4 px of margin on each side of each of the
three labels, in addition to the 4.8 px grid row gaps. The fieldset added
4.8 px block margins, the dialog had 20 px internal padding, and the footer
used a 16 px top margin and 12 px top padding. The browser validation
message is transient and reserves no space in the normal dialog.

| Rendered gap or dimension | Before | After |
| --- | ---: | ---: |
| Each password label text to input | 5.19 px | 5.19 px |
| New password input to Confirm password label text | 26.58 px | 13.00 px |
| Confirm password input to checkbox | 29.17 px | 15.59 px |
| Checkbox to footer separator | 30.00 px | 19.61 px |
| Dialog height at 1,280 px viewport width | 408.56 px | 346.63 px |
| Dialog height at 320 px viewport width | 433.36 px | 371.42 px |

The password dialog removes inherited label margins, sets the fieldset row
gap to 12 px and uses 13 px block padding. Dialog width, the 40 px input
height and footer dimensions are unchanged. Restart and Factory reset
dimensional measurements matched at both widths. The Administration browser
regression now asserts the rendered gaps at the narrow viewport.

### Step 34.5.3 final acceptance

Step 34.5 and its Administration refinements and acceptance corrections are
complete within the accepted Wokwi Basic scope. The user reported these final
manual results, including visual acceptance of the measured UX-29 correction.

| Group | Total | Passed | Deferred |
| --- | ---: | ---: | ---: |
| A — UI and safeguards | 41 | 41 | 0 |
| B — Password change | 15 | 15 | 0 |
| C — Restart and credential persistence | 29 | 28 | 1 |
| D — Factory reset and integration | 43 | 42 | 1 |
| E — Acceptance corrections | 17 | 17 | 0 |
| **Total** | **145** | **143** | **2** |

| Finding | Final disposition |
| --- | --- |
| UX-25 | Closed. Automatic uptime refresh manually verified. |
| UX-26 | Closed. Password validation focus manually verified. |
| UX-27 | Open. C12 and D15 are deferred to [Step 32 physical hardware verification](ROADMAP.md#step-32-physical-hardware-validation-milestone). Source review found no application defect. The observations are consistent with a simulator limitation, and the cause is unconfirmed. |
| UX-28 | Closed. Administration notification text corrected and automated regression passed. |
| UX-29 | Closed. Final password dialog spacing visually accepted and manual regression passed. |
| AUTH-01 | Closed. The initial observation resulted from incorrect test preparation. Targeted credential reset verification passed. |
| RES-01 | Open. Runtime memory and resource verification remains in Step 34.6. |
| RES-02 | Open. Storage and persistence robustness remains in Step 34.6. |

The user-supplied credential check returned HTTP 200 for the custom password
and 401 for the default before reset, then 401 for the custom password and
200 for the default after reset. Physical hardware checks remain pending.

Final review on main at `ca167a011d7c2ab4da2d99a8e1c28db65cf834b3`
confirmed that Administration uses the existing authenticated REST routes and
owner-mediated persistence. The browser scheduler serializes administration
with configuration Apply and polling, blocks operations when an editor has
unsaved drafts, and opens explicit confirmation dialogs for restart and
factory reset. The password handler writes credentials without mutating
configuration content or incrementing the configuration revision. Restart
and reset retain their accepted ownership and recovery paths. The review found
no firmware, schema, partition, task or queue changes and no reason to rerun
previously completed verification. `git diff --check` passed.

Retained automated evidence includes 12 web host checks, 3 asset-budget
checks with the checkout assets, and the Administration, shared-draft and
DateTime headless Edge suites. The final UX-29 change passed the updated
Administration suite with rendered spacing assertions and all three
asset-budget checks. Browser authentication and recovery scenarios used mock
responses. Production Basic and Wokwi Basic build and ELF evidence and Wokwi
Extended compile-only evidence remain applicable. The final Wokwi Basic
filesystem packaging exited 0. The manifest-selected normal image below
retains the verified final package hash, and the four source files still
match the extracted files. All six firmware artifact hashes still match
the recorded baseline.

| Final packaged asset | Bytes |
| --- | ---: |
| HTML | 12,406 |
| CSS | 10,088 |
| JavaScript | 53,805 |
| **Total** | **76,299** |
| **Temporary cap** | **81,920** |
| **Headroom** | **5,621** |

Normal image: `.pio/build/esp32dev_wokwi/littlefs.bin` (131,072 B),
SHA-256 `CC2B75F74F97ED1220FE2684581FAFB0FCA3F8631DF60509B7611600A318834B`.
The packaged configuration is schema 17. The latest available mounted sample
from user-reported Wokwi acceptance was 118,784 B used of 131,072 B (90.63%),
leaving 12,288 B. That sample predates final UX-29 packaging. The
131,072 B image length describes partition capacity.

Step 34.6.1 is next, starting with evaluation of web asset compression and
flash partition layout. The 80 KiB combined cap remains temporary pending
that evaluation.

### Step 34.6.2 implementation and verification

Verified on `main` at `50c4f7a9a2d555afaa78bba69057d0115e06d318`.
The accepted Step 34.6.1 evaluation measured 25,636 B, 21,731 B and
21,671 B at gzip levels 1, 6 and 9 respectively. Levels 6 and 9 occupied
the same programmed LittleFS block count. Wokwi now packages only the three
level-6 gzip representations and the uncompressed schema 17 configuration.
The 1,024 B streamer, authenticated routes, flash layout and Production
packaging are retained.

| Asset | Source | Gzip level 6 |
| --- | ---: | ---: |
| HTML | 12,406 B | 2,813 B |
| CSS | 10,088 B | 2,671 B |
| JavaScript | 53,805 B | 16,247 B |
| Total | 76,299 B | 21,731 B |

The compressed bundle is 28.48% of the source size and leaves 11,037 B
under the 32,768 B cap. The verified build action stages the files,
checks the packer output and exit status, verifies the image size, unpacks
and checks the exact file set and bytes, and confirms the gzip round trips
before replacing the normal image. Automatic reuse requires matching
source and recipe fingerprints and the image SHA-256.

| Build | Static RAM | Application flash | Delta RAM / flash vs Step 34.5 |
| --- | ---: | ---: | ---: |
| Production Basic | 73,108 B | 1,256,186 B | 0 B / 0 B |
| Wokwi Basic | 72,284 B | 1,303,878 B | 0 B / +1,192 B |
| Wokwi Extended, compile-only | 60,168 B | 1,046,390 B | 0 B / +1,540 B |

All builds and ELF gates passed. Wokwi contains the gzip route and REST
symbols and assets, while Production retains no inbound REST/web server.
Extended diagnostics compiled only. All three compiled partition tables
retained SHA-256
`0A8B5720E7B77FF11F1462458C3A509DEE79224E5279898F26D6A2E3AE0517B7`.
Both normal commands, `pio run -e esp32dev_wokwi` and
`pio run -e esp32dev_wokwi -t buildfs`, exited 0. The normal manifest
selects `.pio/build/esp32dev_wokwi/littlefs.bin`, capacity 131,072 B,
SHA-256 `7e7db373b90855ef28a93672d0666a5f214f9c3476a876382372a2a099fac1ad`.
The extracted four files matched the staged bytes and all three decoded
assets matched the readable sources.

| Fresh image | Programmed 4 KiB blocks | Erased-block equivalent |
| --- | ---: | ---: |
| Previous plain Wokwi package | 26 | 24,576 B |
| Normal gzip Wokwi package | 11 | 86,016 B |
| Isolated gzip package with three 16 KiB configuration files | 24 | 32,768 B |

These are programmed-block counts on fresh images. They do not measure
mounted free space, repeat-write costs or recovery under interruption.

Six packaging tests, 12 web configuration host checks, the C++ asset
routing, negotiation and interrupted-stream fixture, and the three mocked
browser suites passed. In a disposable PlatformIO project, both normal
build paths rejected a 45,517 B gzip bundle against the 32 KiB cap. A real
nested-file packer failure returned zero, was rejected by verified packaging
and preserved the prior image bytes. The host fixture also covered missing,
zero-byte, corrupt and unexpected package files.

The live normal Wokwi Basic HTTP run reached the explicit empty
Accept-Encoding test after passing the unauthenticated 401, three exact
decoded asset comparisons and response headers, and positive requests for
absent, mixed-case and wildcard encodings. The empty-header request timed
out and the listener was unavailable on retry. The cause was not established.
The parser host fixture passed the empty and exclusion cases. The remainder
of the live HTTP checks and the isolated missing/empty asset fixture were
pending at this checkpoint. See [final acceptance](#step-3462-final-acceptance).
UX-27 remains deferred to Step 32. Runtime heap and stack and persistence
robustness remain in Steps 34.6.3 and 34.6.4.

#### Normal Wokwi Basic manual acceptance

Group A passed **21/21**, as reported by the user. This includes five
initial controlled HTTP checks, all 13 Accept-Encoding matrix entries,
a bodyless 406 with zero response bytes, and post-test System and
Diagnostics requests. HTTP-01 is a non-reproduced observation with an
unknown original cause. Two subsequent explicitly empty Accept-Encoding
requests returned 406 and the listener remained operational. The evidence
does not establish an implementation defect.

Group B passed **21/21**, as reported by the user. The user verified hard
refresh, all six pages, Administration dialogs, live configuration
changes and persistence, Dashboard polling, and the browser console.

| Metric | Initial | After HTTP tests | After browser tests |
| --- | ---: | ---: | ---: |
| Free heap | 99,512 B | 99,536 B | 99,284 B |
| Minimum free heap | 9,976 B | 9,976 B | 9,976 B |
| Largest free block | 69,620 B | 69,620 B | 69,620 B |
| LittleFS total | 131,072 B | 131,072 B | 131,072 B |
| LittleFS used | 57,344 B | 57,344 B | 57,344 B |
| Display stack headroom | 1,336 B | 1,336 B | 1,336 B |
| Weather stack headroom | 3,320 B | 3,320 B | 3,320 B |
| HTTP stack headroom | 2,760 B | 2,760 B | 2,676 B |

Final NTP diagnostics showed synchronized, with one successful
synchronization, sync age 2,714,887 ms and active interval 3,600,000 ms.
Mounted LittleFS utilization was 43.75%, leaving 73,728 B available.
These samples cover the two acceptance groups. Long-duration stability
and fragmentation remain for later verification.

#### Group C isolated negative-path readiness

Expected responses were derived from the shared authentication gate and
`sendAsset` in [RestDevelopmentServer.cpp](../src/services/RestDevelopmentServer.cpp).
Unauthenticated GETs should return 401. With valid credentials and gzip
negotiated, a missing stylesheet should return 404 (`not_found`) and
zero-byte JavaScript should return 500 (`unavailable`). Neither error
should carry `Content-Encoding: gzip`.

Two disposable projects were prepared in
`%TEMP%\matrix-clock-step3462-group-c-qsi76lgt`. Their firmware
artifacts are byte-for-byte copies of the normal accepted artifacts. Raw
packer use was confined to the test images. Unpacking proved Variant A
omitted only the 2,671 B stylesheet and Variant B changed only the
16,247 B JavaScript gzip file to zero bytes. The other compressed
assets and schema 17 configuration matched the accepted image exactly.

| Fixture | Isolated LittleFS SHA-256 |
| --- | --- |
| A, missing CSS | `66194a5e3d15e163f5871fe655045d85a4b070d212ab33afd166c38708fd0540` |
| B, zero-byte JavaScript | `7c100330009e48fc4d04096a13f4b20e65813a6dcefc1ba10ffeba564e7d83ea` |

The normal listener was stopped. VS Code opened the disposable Variant
A workspace in Restricted Mode, where the Wokwi simulator was unavailable.
The live Group C requests and runtime observation were pending at this checkpoint. The
[fixture launch commands and probe](DEVELOPMENT.md#step-3462-group-c-isolated-negative-asset-acceptance)
cover the fault, authentication, unaffected gzip response, continued REST
availability and serial checks. The normal Wokwi manifest, six firmware
artifacts and LittleFS image retained their recorded hashes. The normal
LittleFS SHA-256 is
`7e7db373b90855ef28a93672d0666a5f214f9c3476a876382372a2a099fac1ad`.

### Step 34.6.2 final acceptance

Steps 34.6.1 and 34.6.2 are complete in the Wokwi Basic scope. The user
reported the following live acceptance results. Retained automated
evidence includes the six packaging checks, 12 web host checks, C++ asset
host fixture and three mocked browser suites.

| Group | Passed | Failed |
| --- | ---: | ---: |
| A — HTTP delivery and negotiation | 21 | 0 |
| B — Browser regression | 21 | 0 |
| C — Missing asset handling | 10 | 0 |
| C — Empty asset handling | 10 | 0 |
| **Total** | **62** | **0** |

| Group C evidence | A — Missing stylesheet | B — Zero-byte JavaScript |
| --- | --- | --- |
| Affected route | `/web/styles.css` | `/web/app.js` |
| Unauthenticated request | HTTP 401 | HTTP 401 |
| Authenticated request | HTTP 404, `not_found`, “Web asset unavailable” | HTTP 500, `unavailable`, “Web asset unreadable” |
| Error content encoding | Header absent | Header absent |
| Unaffected `/` | HTTP 200, gzip, 2,813 B encoded and 12,406 B decoded, exact source match | HTTP 200, gzip, 2,813 B encoded and 12,406 B decoded, exact source match |
| Post-error REST | System and Diagnostics HTTP 200, Wi-Fi connected, uptime increased | System and Diagnostics HTTP 200, Wi-Fi connected, uptime increased |
| Serial | POST complete, Wi-Fi connected and HTTP listener startup captured. No unexpected runtime markers observed. | POST complete, Wi-Fi connected and HTTP listener startup captured. No unexpected runtime markers observed. |

The 10 checks per Group C variant cover startup, authentication, error
handling, unaffected delivery, exact content comparison, REST continuity
and serial runtime evidence. The user ran these probes against the two
disposable Wokwi projects. The results required no implementation changes.

HTTP-01 is closed as a non-reproduced observation. The original empty
Accept-Encoding timeout and unavailable listener on retry are retained
above. Subsequent live testing passed the full negotiation matrix, including
two explicitly empty headers returning HTTP 406, with continued listener
operation. The original cause remains unknown. UX-27 and other physical
findings remain for Step 32. RES-01 remains for Step 34.6.3 and RES-02
for Step 34.6.4.

| Final resource baseline | Value |
| --- | ---: |
| Uncompressed web assets | 76,299 B |
| Compressed web assets | 21,731 B |
| Compressed budget | 32,768 B |
| Compressed budget headroom | 11,037 B |
| Mounted LittleFS capacity | 131,072 B |
| Mounted LittleFS used | 57,344 B (43.75%) |
| Mounted LittleFS available | 73,728 B |
| Mounted space recovered versus the 118,784 B Step 34.5 sample | 61,440 B |
| Wokwi Basic static RAM delta versus Step 34.5 | 0 B |
| Wokwi Basic application flash delta versus Step 34.5 | +1,192 B |

Mounted values are from user-reported Wokwi diagnostics and are separate
from the fresh-image programmed-block counts. The samples do not establish
long-duration stability, absence of fragmentation or persistence robustness.

Final review confirmed deterministic level-6 gzip within the documented
build environment, unchanged readable inputs, gzip-only asset packaging,
byte-identical uncompressed schema 17 configuration, and enforcement of
the 32 KiB packaged cap in place of the old 80 KiB source cap. Candidate
verification precedes promotion and preserves the previous valid image on
packing failure, including the observed mklittlefs exit-zero failure.
Authentication still precedes representation selection. Public URLs,
media types, security headers, cache behaviour, and the 1,024 B streamer
are preserved. Compression and decompression remain outside the firmware.
Production packaging, partitions, NVS and both OTA slots are unchanged.

Both disposable simulations were stopped. The normal manifests and all
six firmware artifacts matched their accepted hashes. The normal LittleFS
SHA-256 remains `7e7db373b90855ef28a93672d0666a5f214f9c3476a876382372a2a099fac1ad`.
The review found no reason to repeat builds, ELF checks or tests.
`git diff --check` passed. Step 34.6.3 runtime memory and resource
verification is next.

### Step 34.6.3 runtime resource investigation

Baseline `c77a66e651a762ba9d89188a1876ff489166531a`. This checkpoint
uses the existing accepted Wokwi Basic firmware and normal gzip image.
[The paced runtime harness](../test/runtime-resources.py) records HTTP
status and durations, configuration revisions and save state, boot ID,
asset fidelity and sampled resource metrics. It restores touched settings
and compares the full saved configuration with the initial saved content.
See the [run procedure](DEVELOPMENT.md#step-3463-paced-wokwi-basic-resource-verification).

The Step 34.4.4 complete location workflow observed a 1,280 B boot-wide
minimum, and Step 34.6.2 observed 9,976 B in its separate manual acceptance
boot. The earlier save-path correction replaced fixed 16 KiB buffers with
exact serialization and one compact comparison buffer. The original
allocation failure was not identified. Current storage still allows up to
16 KiB per file and verifies the staged file before promotion.
[Storage serialization and comparison](../src/config/ConfigurationStorage.cpp#L297)

The HTTP reader holds an owner snapshot, builds a JSON document and allocates
the measured response bytes. PATCH can briefly hold incoming JSON, a canonical
candidate document, and typed configuration and validation allocations.
Deferred persistence adds candidate, exact serialization and comparison work.
Compressed assets use a separate 1,024 B per-response buffer. Weather and
geocoding run against the same HTTPS transport, with TLS state, an up-to-16 KiB
response limit and JSON parsing. At startup, location resolution and its
persistence can occur near the first Weather fetch. Cross-task overlap
between HTTPS and configuration read, mutation or save work is a plausible
peak path. It requires timing evidence to establish for an individual run.
[HTTP response path](../src/services/RestDevelopmentServer.cpp#L757) ·
[Configuration owner](../src/config/ConfigurationManager.cpp#L914) ·
[HTTPS path](../src/services/HttpsJson.cpp#L131)

The diagnostics sample internal byte-addressable heap. Current free heap,
the cumulative minimum and the largest contiguous free block answer
different questions. ESP-IDF adds per-region low-water marks, which may
have occurred at different times. The minimum field is therefore not a
simultaneous total-free sample. HTTP and Weather allocate 8,192 B stacks and the display
task allocates 4,096 B. Diagnostics expose their task stack high-water marks.
The HTTP resource sample itself is taken while handling a request. Measures
from different boots or phases cannot identify an allocation without a matching
trace. [REST diagnostics](../src/services/RestDevelopmentServer.cpp#L814) ·
[ESP-IDF heap API](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32/api-reference/system/mem_alloc.html)

Phase E's existing Weather host fixture was compiled on the host and passed.
It covers Wi-Fi gating, transient provider failure and retry, a generation
change while a result is in flight, stale/obsolete result rejection and
recovery through a later fresh observation. This does not exercise a real
network outage. The normal Wokwi diagram has no controlled Wi-Fi/HTTPS fault
fixture, and the REST API does not expose live Wi-Fi mutation. Physical or
controlled transport interruption remains deferred to Step 32. No firmware or
diagnostic-level changes were made.

#### Wokwi Basic runtime results

The bounded run took 936.1 seconds (15 min 36 s) on the accepted image and
finished on one configuration boot ID. The harness recorded 428 successful
HTTP requests, including one preflight request and 15 PATCHes. Both
restoration passes reported saved and matched the original configuration
digest. The last revision was 17. The live intervals below are sampled
diagnostics. Values are bytes unless noted.

| Phase | Free heap start → end (lowest sampled) | Cumulative minimum start → end | Largest block start → end (lowest sampled) | Largest / free start → end | LittleFS used start → end |
| --- | ---: | ---: | ---: | ---: | ---: |
| A — startup and baseline | 100,308 → 99,560 (39,112) | 79,932 → 1,300 | 94,196 → 90,100 (18,420) | 93.9% → 90.5% | 49,152 → 57,344 |
| B — REST and gzip delivery | 99,152 → 99,604 (99,152) | 1,300 → 1,300 | 90,100 → 90,100 (90,100) | 90.9% → 90.5% | 57,344 → 57,344 |
| C — configuration and persistence | 99,340 → 98,032 (98,032) | 1,300 → 1,300 | 90,100 → 90,100 (90,100) | 90.7% → 91.9% | 57,344 → 57,344 |
| D — combined Weather activity | 98,032 → 98,892 (40,588) | 1,300 → 1,300 | 90,100 → 57,332 (17,396) | 91.9% → 58.0% | 57,344 → 57,344 |
| E — interruption | Live deferred, host fixture passed | — | — | — | — |
| F — recovery | 98,892 → 99,148 (98,888) | 1,300 → 1,300 | 57,332 → 57,332 (57,332) | 58.0% → 57.8% | 57,344 → 57,344 |

| Phase | HTTP requests / failures | Min / median / max (ms) | Display / Weather / HTTP stack headroom start → end (B) |
| --- | ---: | ---: | --- |
| A | 21 / 0 | 156 / 218 / 3,156 | 1,336 / 6,044 / 2,904 → 1,336 / 3,336 / 2,676 |
| B | 78 / 0 | 156 / 250 / 1,937 | 1,336 / 3,336 / 2,676 → 1,336 / 3,336 / 2,676 |
| C | 171 / 0 | 156 / 312 / 2,828 | 1,336 / 3,336 / 2,676 → 1,336 / 3,336 / 2,596 |
| D | 101 / 0 | 156 / 203 / 2,781 | 1,336 / 3,336 / 2,596 → 1,336 / 3,336 / 2,596 |
| E | Host fixture only | — | — |
| F | 56 / 0 | 156 / 187 / 2,110 | 1,336 / 3,336 / 2,596 → 1,336 / 3,336 / 2,596 |

The 1,300 B cumulative low appeared in A between samples at 11,961 and
23,071 ms uptime. Weather was still unavailable at the second sample.
By 35,502 ms uptime Weather was valid, the resolved location revision
reported saved and current free heap had recovered to 99,564 B. The
watermark remained 1,300 B for the rest of the run. The interval
identifies startup activity, but the responsible allocation and the
instantaneous free heap at the low-water mark remain unknown.

In D, sampled revision 16 was pending while Weather was unavailable and
later reported saved with a fresh valid observation. Direct inspection
of Wokwi terminal scrollback showed `retrieving`, authenticated REST
traffic and an owner PATCH, then `Configuration saved` before the first
fresh Weather observation. This establishes Weather, REST mutation and
persistence overlap at the operation level. Exact allocator lifetimes and
per-route timing are unavailable. The harness JSON records overlap as
unproven by its automated rules because RFC2217 capture was not attached
to this run. The supplemental console observation records the manual
confirmation separately.

Phase F ended with active display sequence, connected Wi-Fi, valid Weather,
synchronized NTP and the original saved configuration. No HTTP failures or
unexpected boot changes were recorded. Spot checks of the simulator terminal
showed no unexpected failure markers. A continuous serial fault log was not
collected. LittleFS reached 57,344 B during startup and stayed there through
mutation, restoration and recovery.

RES-01 remains open. Current heap recovered, and the largest block stayed
57,332 B throughout recovery, 32,768 B below the settled pre-D reading.
The ratio indicates a change in the distribution of free space on this
boot. One trace cannot distinguish retained allocation placement from
fragmentation or establish progressive degradation. The observed stack
headroom and absence of request failures apply to this run. No firmware
defect or universal threshold was established. Live Wi-Fi interruption
and the physical checks remain for Step 32.

Evidence is in the local ignored directory
`.pio/step3463-runtime/20261212T092145210414Z/`, including `results.json`,
`serial-observations.txt` and `overlap-observation.json`. The harness completed
while the interaction was interrupted. The simulator was closed on resumption.
Idle time after Phase F is outside the measured workload. The normal firmware
artifacts, manifests and verified LittleFS image retained their accepted
hashes. No firmware was rebuilt or modified.

#### Targeted RES-01 source review

The prior Step 34.4.4 location run also recorded a largest block settling
at 57,332 B from 90,100 B. Several ESP32 memory-map entries are 32,768 B,
and ESP-IDF coalesces adjacent compatible entries at heap initialization.
The diagnostic reports the maximum allocatable block across eligible
heaps with internal, byte-addressable memory. It does not identify the heap
region or the allocation responsible for a change in that maximum.
[ESP-IDF heap API](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32/api-reference/system/mem_alloc.html)
[ESP32 memory layout](https://github.com/espressif/esp-idf/blob/v5.5.5/components/heap/port/esp32/memory_layout.c#L61-L89)
[Heap initialization](https://github.com/espressif/esp-idf/blob/v5.5.5/components/heap/heap_caps_init.c#L93-L125)

The accepted SDK uses internal memory for Mbed TLS and symmetric
16,384 B record-content limits. These limits do not include protocol
overhead and do not describe a single 32,768 B allocation. The firmware
uses a request-local secure client, ends the HTTP transaction before
parsing JSON, and bounds the contiguous HTTPS body allocation at
16,385 B. The configuration file cap is 16,384 B. These application
bounds are below the prior settled 57,332 B block. That margin does not
establish that the same space is available at overlapping transient peaks
or for allocations with stricter capabilities. TLS teardown calls
`mbedtls_ssl_free()`. Available diagnostics provide no per-region heap
or allocation lifetime evidence to attribute the exact change to TLS,
another allocation or allocator placement.
[HTTPS implementation](../src/services/HttpsJson.cpp)
[Configuration limit](../src/config/ConfigurationLimits.h)
[Arduino secure client](https://github.com/espressif/arduino-esp32/blob/3.3.12/libraries/NetworkClientSecure/src/ssl_client.cpp)

The Weather serial success message uses the general ESP-IDF heap APIs.
Its free and minimum totals can differ from the capability-filtered REST
diagnostics. The cycle measurements use the same REST counters throughout.

#### Focused Wokwi Basic Weather run

The follow-up used disposable copies of the accepted firmware and image
at `c77a66e651a762ba9d89188a1876ff489166531a` on `main`. The serial
capture showed POST completion, schema 17, Wi-Fi and NTP synchronization.
The first Weather attempt returned retry status with no HTTP response at
host monotonic time 35162.000 s. The scheduled retry produced a valid first
observation at 35239.078 s. Basic serial does not log a second retrieval
start marker while retrying. The startup in-window minimum therefore
describes the first attempt. REST sampled 32,732 B free during the later
retry interval before the observation was valid.

At startup the first available REST sample showed a 94,196 B largest
block. After the first Weather attempt the block recovered to 57,332 B
and stayed at that value through startup settling. The focused run did
not reproduce the exact prior 90,100 B pre-drop baseline. It did reach the
same settled 57,332 B before any deliberate combined workload.

Refreshes 1, 2 and 4 used Weather controls and diagnostics only. The
enable operation itself uses normal saved configuration, so these cycles
still include its routine persistence. Refresh 3 added a gzip shell GET,
configuration GET and a persisted display timeout edit. The serial
retrieval window was 35446.953–35463.468 s on the host monotonic clock.
Inside that window, the owner PATCH completed at 35448.515 s, serial
reported `Configuration saved` at 35458.578 s, and a configuration GET
confirmed the new revision saved at 35458.703 s. The gzip shell returned
HTTP 200 and decoded to the source bytes. It started before the serial
boundary, so its exact overlap remains unconfirmed.

| Cycle | Current free heap before / in-window minimum / settled (B) | Largest block before / phase minimum / settled (B) | Cumulative minimum at settle (B) | Host monotonic retrieval window (s) | Outcome |
| --- | ---: | ---: | ---: | --- | --- |
| Startup | 100,476 / 19,636 / 99,268 | 94,196 / 6,644 / 57,332 | 4,212 | 35146.562–35162.000 | First attempt retry, then valid |
| 1 | 99,268 / 19,536 / 99,008 | 57,332 / 15,348 / 57,332 | 4,196 | 35285.421–35300.781 | Valid |
| 2 | 99,008 / 22,048 / 99,008 | 57,332 / 11,252 / 57,332 | 4,196 | 35364.015–35379.578 | Valid |
| 3, combined | 99,000 / 18,736 / 98,748 | 57,332 / 16,372 / 57,332 | 4,196 | 35446.953–35463.468 | Valid |
| 4 | 98,488 / 31,144 / 98,748 | 57,332 / 16,372 / 57,332 | 4,196 | 35539.343–35558.015 | Valid |

The minimum sampled Display, Weather and HTTP stack headroom in each
cycle was 1,272 / 3,336 / 2,600 B. All cycles used boot ID
`78b9d8866d00a2a59038b0212c745da1`. The timestamped serial log and
REST samples are in `.pio/step3463-weather/20261212T104922419132Z/`.

The run finished in 520.6 seconds with 431 HTTP 200 responses and one
connection refusal before the listener became available. Serial captured
one POST and no unexpected reboot, watchdog, stack overflow or confirmed
allocation failure. The final schema 17 configuration matched the
original in full and reported saved at revision 12. The final free heap
was 98,748 B, and mounted LittleFS used 57,344 of 131,072 B.

The settled largest block stayed at 57,332 B after the startup change
and all four refreshes, including the combined cycle. The sampled
transient blocks were smaller, and current free heap recovered
after each cycle. This supports a bounded change in free-space distribution
over the tested window. It does not establish the cause of the earlier
exact 32,768 B change, allocator fragmentation or long-duration stability.
Keep RES-01 open for Step 32 cold-start and overlapping Weather and
persistence checks on physical hardware. Retain the prior 1,300 B and
1,280 B watermark observations. A confirmed allocation failure,
repeatable progression, or a demonstrated capacity shortfall would
justify a narrower allocator investigation.

The disposable simulator was stopped after restoration. All nine normal
artifacts matched the accepted hash record, including both manifests
and LittleFS SHA-256
`7e7db373b90855ef28a93672d0666a5f214f9c3476a876382372a2a099fac1ad`.

#### Step 34.6.3 final acceptance

Complete within Wokwi Basic scope. Final review used `main` at
`c77a66e651a762ba9d89188a1876ff489166531a` with the runtime changes applied.

| Workload | Duration | Successful HTTP requests | Exceptions and limits |
| --- | ---: | ---: | --- |
| Initial runtime workload | 15 min 36 s | 428 | Zero HTTP failures |
| Focused Weather workload | 8 min 41 s | 431 | One connection refusal before listener startup and one Weather retrieval without an HTTP response, followed by a successful automatic retry |
| Combined | 24 min 17 s | 859 | Confirmed Weather and persistence overlap in both runs |

Both runs verified full original configuration equality and saved status
after restoration. No unexpected restart, confirmed allocation failure
or stack exhaustion was observed. The existing deterministic Weather retry
and obsolete-result fixture passed. Live Wi-Fi interruption is deferred
to Step 32. Exact gzip delivery overlap in the focused run remains
unconfirmed.

RES-01 remains open for [Step 32 physical hardware verification](ROADMAP.md#step-32-physical-hardware-validation-milestone).
Retain the historical 1,280 B watermark, the initial workload's 1,300 B
watermark and the focused workload's 4,196 B watermark. The focused
retrieval low was 18,736 B of sampled current free heap. The final
settled free heap was 98,748 B and the settled largest block held at
57,332 B across the four refreshes. No progressive largest-block
degradation was observed and no progressive memory leak was confirmed.
The earlier 32,768 B reduction remains unexplained.

The cumulative watermark adds the individual minima of eligible heap
regions, which can occur at different times. It cannot establish the
simultaneous free-heap minimum or the allocation responsible. Periodic
samples can miss shorter dips between observations. Settled allocation
capacity cannot establish capacity at every overlapping peak. The current
evidence does not justify firmware corrections or additional instrumentation.
[ESP-IDF heap API](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32/api-reference/system/mem_alloc.html)

Final review covered bounded phases, socket inactivity timeouts, guarded
configuration restoration, result reporting and reusable procedures.
Runtime evidence remains in ignored local directories. The nine normal
artifact hashes matched the accepted Step 34.6.2 baseline again.
Firmware, schema, partitions and packaging were unchanged.
`git diff --check` passed. The workloads, host fixture, builds and ELF
checks were not repeated during finalization.

### Step 34.6.4 storage and persistence verification

The verification baseline was `main` at
`60739a5a283129ece2b51ea7e5dc1473552434fc`. The disposable Wokwi Basic
project used the accepted firmware and identical gzip assets. Its unpacked
LittleFS fixture contained a malformed one-byte primary and a valid
**16,384 B** schema 17 backup, padded with trailing JSON whitespace to
exercise the exact read limit. POST completed, serial confirmed
`Configuration recovered from backup`, and REST returned the recovered
configuration with the expected runtime location resolution.

The live persistence candidate exercised the maximum 32 sequence entries,
255 bytes of scrolling text and two 253-byte NTP names while retaining the
working first NTP server. An overlength hostname in the first probe
correctly returned HTTP 422 without an accepted change. The corrected
candidate serialized to **10,478 B** with the production ArduinoJson
serializer. A saved readback and a software restart with a new boot ETag
verified exact configuration equality. The 16,384 B fixture tests the
maximum input size. Canonical writes omit input padding.

The existing deterministic storage fixture was rebuilt against schema 17
with local compatibility updates to its host stubs. It verified backup
rotation by comparing the backup with the exact previous primary bytes
across six candidate saves. It also verified temporary-file promotion
failure and rollback, recovery with a damaged primary, and two
allocation-failure paths.
Physical write interruption and electrical power-loss testing remain
open for Step 32.

Six additional live save cycles each reported saved and matched the
expected full configuration. The original configuration was restored
and matched in full at saved revision 8. The corrected run took 196.8 s,
with about 4 min 19 s elapsed from the initial fixture boot to the final
smoke test, including the initial validation probe. It recorded 105 HTTP
200 responses, one HTTP 202 restart response and one System probe timeout
during the expected restart interval. The listener returned on the new
boot and Configuration, Diagnostics, Sensors, System, Display and the
gzip shell all passed the final smoke test.

| Sample | Mounted LittleFS used / total (B) | Free heap (B) | Cumulative minimum (B) | Largest free block (B) | Display / Weather / HTTP stack headroom (B) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Before candidate | 69,632 / 131,072 | 99,268 | 6,188 | 73,716 | 1,396 / 3,336 / 2,680 |
| After candidate restart | 61,440 / 131,072 | 100,324 | 77,904 | 94,196 | 1,392 / 6,040 / 2,628 |
| Sixth saved cycle | 65,536 / 131,072 | 98,004 | 1,904 | 90,100 | 1,392 / 3,412 / 2,548 |
| Restored and saved | 61,440 / 131,072 | 97,988 | 1,904 | 90,100 | 1,392 / 3,412 / 2,548 |

All six large-configuration cycle samples showed 65,536 B used. The
fixture baseline included the deliberately padded backup. Final mounted
headroom was 69,632 B. These are sampled allocation values and cannot
establish peak allocation inside a save. No firmware allocation failure,
watchdog, stack overflow or unexpected restart was observed. The 1,904 B
watermark remains supporting evidence for RES-01. Local fixture, serial
and JSON evidence is in `.pio/step3464-persistence/`.

RES-02 is addressed within the accepted capacity, Wokwi Basic and
deterministic host scope. The existing partition layout and compressed
asset budget remain in force. Native interrupted-write recovery and
electrical power-loss verification remain deferred to Step 32.

### Step 34.6.5 final integration acceptance

Step 34 is complete within the verified scope. Final acceptance reuses
the accepted standard builds and ELF checks, HTTP and browser results,
configuration persistence and administration acceptance, compressed
packaging and delivery, and the Step 34.6.3 Wokwi runtime verification
of 24 min 17 s and 859 successful HTTP requests. The Step 34.6.4 final
REST and diagnostics smoke test supplies the last runtime sample.
No separate stability workload was run.

All nine normal artifacts matched the accepted Step 34.6.2 baseline.
Normal LittleFS SHA-256 remains
`7e7db373b90855ef28a93672d0666a5f214f9c3476a876382372a2a099fac1ad`.
Firmware, schema 17, partitions and packaging are unchanged.
`git diff --check` passed. RES-01, UX-27 and the existing physical
findings remain open in Step 32. Step 35 Wi-Fi provisioning and
recovery is next.

### Step 35.1 credential ownership and provisioning lifecycle

Implemented on `main` from `30bcd9194ddb3b0a8f06410adbf523be8a82aed9`.
Schema 18 removes the duplicated SSID and configured channel from
canonical LittleFS and REST configuration. The existing NVS record
remains authoritative. The Wi-Fi task verifies temporary credentials
before the configuration owner commits them. Provisioning has a
10-minute inactivity timeout. The Wokwi-only guest submission path
uses the same verification and commit. Step 35.2 retains SoftAP
and portal work.

The deterministic host Wi-Fi fixture passed activation, normal reconnect,
candidate failure and retry, successful verification and commit,
cancellation before commit, and timeout with and without stored credentials.
A focused host run of the serializer, storage and configuration manager
verified exact schema 17 migration for both profiles and byte-for-byte
preservation of the simulated NVS record despite a different legacy
SSID. The schema 18 decoder rejected the legacy fields on canonical input.
The existing factory-reset fixture and the new migration assertion
compiled in Extended. No simulator or browser session was automated.

| Build | Static RAM | Application flash | RAM / flash change vs Step 34 |
| --- | ---: | ---: | ---: |
| Production Basic | 73,092 B | 1,257,398 B | −16 B / +1,212 B |
| Wokwi Basic | 72,284 B | 1,305,226 B | 0 B / +1,348 B |
| Wokwi Extended, compile only | 60,328 B | 1,047,102 B | +160 B / +712 B |

`pio run -e esp32dev -e esp32dev_wokwi -j 6` and the isolated
`pio run -e esp32dev_wokwi -j 6` with `-D DIAGNOSTICS_LEVEL=1`
both exited successfully. The existing 4,096 B Wi-Fi task stack budget
is unchanged. The task now runs to service provisioning even when normal
station connectivity is disabled. Runtime resource use in that state
remains unmeasured. Normal Wokwi remains Basic with REST enabled and the
verified gzip bundle uses 21,776 B, leaving 10,992 B of budget headroom.
[Manual checklist](DEVELOPMENT.md#step-351-manual-acceptance)

#### Step 35.1 final acceptance

Accepted within the verified scope. Group A passed 9/9, Group B passed
6/6, and Group C passed 6/6. Existing deterministic host tests covered
C01–C02. Manual Wokwi Basic verification covered C03–C06. REST confirmed
schema 18 and the absence of Wi-Fi SSID and channel properties before
restart, after restart and after factory reset. Dashboard and normal
operation passed.

Post-restart free heap was 99,380 B, with a 32,264 B minimum and a
90,100 B largest free block. Mounted LittleFS used 57,344 of 131,072 B.
Display, Weather and HTTP stack headroom measured 1,336 B, 3,416 B and
2,984 B respectively. NTP was synchronized.

Physical credential erasure verification and active provisioning resource
assessment remain in Step 32. No tests, builds or
simulator runs were repeated for finalization.

### Step 35.2 SoftAP and captive provisioning portal

Implemented on `main` from `aedc0440ef22d575e67d881c05e9596f0611cdaa`.
Provisioning starts a WPA2 access point and a standalone portal at
`192.168.4.1`. The portal exposes asynchronous scanning, manual SSID
entry, retry and cancellation. The Wi-Fi task keeps the existing
verification and NVS commit path. After a successful save, the portal
shows the station address during an eight-second completion window.
The temporary access details are available through an internal snapshot
for Step 35.3.

The focused host fixture passed the AP endpoint address and association
policy, input bounds, concurrent submission rejection, normal reconnect
and teardown after success, cancellation and expiry. The six verified
gzip packaging tests and portal script syntax check passed. Wokwi
acceptance for Steps 35.2 and 35.3 is limited to a brief manual smoke
test of existing connectivity, REST and Dashboard behavior. Actual
provisioning runtime, end-to-end acceptance and active resource
measurements are deferred to Step 32. No simulator or browser automation
was run.
[Wokwi smoke test](DEVELOPMENT.md#steps-352-and-353-wokwi-smoke-test)
· [Physical provisioning checklist](HARDWARE.md#wi-fi-provisioning)

Production Basic and Wokwi Basic passed
`pio run -e esp32dev -e esp32dev_wokwi -j 6` after a compile correction.
Wokwi Extended passed a separate compile-only
`pio run -e esp32dev_wokwi -j 6` with `-D DIAGNOSTICS_LEVEL=1`.

| Build | Static RAM | Application flash | Change vs Step 35.1 |
| --- | ---: | ---: | --- |
| Production Basic | 73,756 B | 1,302,330 B | +664 B RAM, +44,932 B flash |
| Wokwi Basic | 72,940 B | 1,317,642 B | +656 B RAM, +12,416 B flash |
| Wokwi Extended, compile only | 60,976 B | 1,047,246 B | +648 B RAM, +144 B flash |

The portal asset is 2,389 B gzip. The verified Wokwi bundle is
24,165 B gzip, leaving 8,603 B under the 32 KiB cap. Production
packages only the provisioning page with its configuration. Both
images retain the 131,072 B LittleFS layout. The portal's HTTP server
reserves a 6,144 B task stack while active. Active heap usage, stack
headroom and recovery remain unmeasured on physical hardware.

#### Step 35.2 final acceptance

Accepted within the implementation, focused host, build, packaging and
Wokwi Basic smoke verification scope. Manual smoke acceptance passed
8/8 checks. Normal startup, Wi-Fi connectivity, NTP, Weather, matrix
operation, Dashboard and REST functionality passed. REST confirmed
schema 18.

Final free heap was 98,640 B, with an 8,924 B minimum and a 90,100 B
largest free block. Mounted LittleFS used 61,440 of 131,072 B. Display,
Weather and HTTP stack headroom measured 1,328 B, 3,328 B and 2,836 B
respectively. NTP was synchronized.

Actual provisioning, end-to-end acceptance and active provisioning
resource measurements remain deferred to Step 32. Step 35.3 remains
unstarted. No tests, builds or simulator runs were repeated for finalization.

### Step 35.3 physical menu and matrix provisioning feedback

Implemented on `main` from `8fbaed4ccd3e1cd36618a3ed4d14f2e2cc551b3f`.
Settings → System → Wi-Fi Setup defaults to No and requires a separate
confirmation. A fresh SET short press cancels active provisioning.
The display task uses the existing modal, gesture, presence and sequence
mechanisms. Setup shows the case-correct SoftAP SSID, temporary password,
portal address and cancellation instructions, with verification,
failure and success feedback. Success, cancellation and timeout
release the modal and resume normal presentation. Brightness control,
power limiting and schema 18 are unchanged.

The focused host fixture passed menu confirmation, SET gesture isolation,
display visibility through cancellation, timeout and successful teardown,
and render font restoration. No simulator or browser automation was run.
The remaining Wokwi check is a manual smoke test of normal operation and
menu navigation without confirming provisioning. Actual setup and active
resource measurement remain part of Step 32.
[Wokwi smoke test](DEVELOPMENT.md#steps-352-and-353-wokwi-smoke-test)
· [Physical provisioning checklist](HARDWARE.md#wi-fi-provisioning)

#### Step 35.3 build verification

`pio run -e esp32dev -e esp32dev_wokwi -j 6` and the isolated
`pio run -e esp32dev_wokwi -j 6` with `-D DIAGNOSTICS_LEVEL=1`
exited successfully. Wokwi Extended was compile-only.

| Build | Static RAM | Application flash | Change vs Step 35.2 |
| --- | ---: | ---: | --- |
| Production Basic | 73,900 B | 1,304,194 B | +144 B RAM, +1,864 B flash |
| Wokwi Basic | 73,076 B | 1,319,498 B | +136 B RAM, +1,856 B flash |
| Wokwi Extended | 61,120 B | 1,049,686 B | +144 B RAM, +2,440 B flash |

Both normal LittleFS images passed verified packaging. The Wokwi gzip
bundle is unchanged at 24,165 B with 8,603 B of budget headroom. Normal
Wokwi remains Basic with REST enabled. Active provisioning resource
measurements remain deferred to Step 32.

#### Step 35.3 final acceptance

Manual Wokwi Basic smoke acceptance passed 8/8 checks. Final diagnostics
reported 98,444 B free heap, a 17,712 B minimum, a 90,100 B largest free
block and 61,440 of 131,072 B mounted LittleFS allocation. Display,
Weather and HTTP stack headroom measured 1,336 B, 3,336 B and 2,752 B
respectively. NTP was synchronized.

The System menu now places Wi-Fi Setup immediately after IP Address,
followed by Restart, Factory Reset and Exit. Focused source inspection
confirmed that the action bindings and confirmation behavior were
unchanged. The navigation fixture now selects Wi-Fi Setup with one
forward move from IP Address. The single Wokwi Basic build
`pio run -e esp32dev_wokwi -j 6` exited successfully after the reorder.

Step 35.3 is complete within the agreed verification scope. Actual
provisioning acceptance and active resource measurements remain in
Step 32. Step 35.4 is next.

### Step 35.4 System subpages and authenticated station Wi-Fi

Implemented from `6abab17caad094b30db20a3ea3cba6768050762f` on `main`.
System now has General, Network and Administration subpages. The
former Network route opens System → Network. The station dialog uses
the shared scan and candidate workflow, with no SoftAP or captive DNS.
Acknowledgement and final outcome are separate. The Wi-Fi task
reconnects with the previous credentials after failure, and matrix
feedback displays the station IP after success. mDNS follows the
existing REST listener. Production REST remains disabled.

The focused Wi-Fi host fixture passed failed-acknowledgement handling,
conflict rejection, simulated persistence failure, old-network
reconnection and station operation without SoftAP. The existing
HTTP fixture now includes the authentication and malformed-input
checks for the new routes. Live HTTP and browser checks were left for
manual acceptance. JavaScript syntax and `git diff --check` passed.

| Build | Static RAM | Application flash | Change vs Step 35.3 |
| --- | ---: | ---: | --- |
| Production Basic | 73,932 B | 1,305,234 B | +32 B RAM, +1,040 B flash |
| Wokwi Basic | 75,220 B | 1,360,522 B | +2,144 B RAM, +41,024 B flash |
| Wokwi Extended, compile only | 63,272 B | 1,092,562 B | +2,152 B RAM, +42,876 B flash |

`pio run -e esp32dev -e esp32dev_wokwi -j 6` and an isolated Extended
build both exited successfully. The final normal Wokwi filesystem
passed `pio run -e esp32dev_wokwi -t buildfs` and verified its packaged
assets. Gzip sizes are 3,293 B HTML, 2,737 B CSS, 18,091 B JavaScript
and 2,389 B portal, totaling 26,510 B with 6,258 B of headroom.
The partition layout and schema 18 are unchanged.

Manual Wokwi Basic functional acceptance passed 27/27 checks. Observed
free heap was 89,960 B, minimum free heap was 6,828 B and the largest
block was 81,908 B. Resource assessment remains in Step 32. Actual scanning,
network switching, rollback on hardware, mDNS, matrix feedback and
active resource measurements are deferred to Step 32.
[Smoke checklist](DEVELOPMENT.md#step-354-wokwi-smoke-test)
· [Physical checklist](HARDWARE.md#wi-fi-provisioning)

#### Step 35.4.1 Wi-Fi UI and notifications

UX-30 and UX-31 split connection information and service settings into
separate cards. UX-32 aligns Configure Wi-Fi with the administration
dialogs and shows the SSID field only for manual entry.

UX-33 came from the render path replaying historical station status
whenever the notice was empty. Only the current submitted operation ID
can now produce a result notice. Connection interruption leaves the
result pending. For UX-34, success dismisses after five seconds, while
failures and unresolved reconnect guidance stay until dismissed or
superseded. Focused JavaScript checks passed without browser or
simulator execution.

#### Steps 35.4 and 35.4.1 final acceptance

Manual functional acceptance passed 27/27 checks. The corrected Network
subpage and Configure Wi-Fi dialog were visually accepted. Manual SSID
field visibility and cancellation without a false success notice passed.
UX-30 through UX-33 are closed. UX-34 is accepted within the focused
host verification scope. Physical notification lifecycle verification
remains in Step 32 alongside the existing networking and resource checks.

The final verified compressed bundle is 26,954 B, with 5,814 B of
headroom under the 32 KiB cap. Steps 35.4 and 35.4.1 are complete within
the accepted scope. Parent Step 35 remains open. Step 35.5 is planned
and remains unstarted.

### Step 35.5 Production web and unified asset packaging

Implemented from `71f836075e6ed48f0c5ff2f84c570d0429caea7c` on `main`.
Both Basic profiles compile the same authenticated REST, web
administration, station reconfiguration and mDNS paths. Fresh
Production defaults enable Wi-Fi and start provisioning with empty
Wi-Fi NVS. The synthetic guest candidate remains Wokwi-only.
Regression-only startup behavior and schema 18 are unchanged.

Both profiles package their own `config.json` and the same four gzip
files from `web/`. The files are `index.html.gz` (3,408 B),
`styles.css.gz` (2,856 B), `app.js.gz` (18,301 B) and
`provision.html.gz` (2,389 B). The combined gzip size is 26,954 B,
leaving 5,814 B under the 32 KiB cap. Each LittleFS partition remains
131,072 B.

| Build | Static RAM | Application flash | App partition headroom |
| --- | ---: | ---: | ---: |
| Production Basic | 76,524 B | 1,377,998 B | 588,082 B |
| Wokwi Basic | 75,220 B | 1,360,514 B | 605,566 B |
| Wokwi Extended, compile only | 63,272 B | 1,092,598 B | 873,482 B |

Wokwi Basic and isolated Wokwi Extended compiled with `pio run`.
Production Basic passed after guarding a Wokwi-only heap diagnostic
call exposed by the initial compile. The focused packaging and Wi-Fi
host checks passed. No simulator or browser session was automated.

Normal build packaging and explicit
`pio run -e esp32dev -e esp32dev_wokwi -t buildfs` succeeded. Unpacking
both final images confirmed identical gzip bytes and exact round trips
to all four sources. Each image contained only those assets and its
matching configuration (7,166 B Production, 7,167 B Wokwi). ELF checks
confirmed the REST listener in all three builds. Production Basic had
the administration, provisioning, station and mDNS markers without
the synthetic Wokwi guest credential.

Production deployment
requires the firmware and matching LittleFS image. Physical runtime
and networking remain in Step 32.
[Manual smoke and deployment](DEVELOPMENT.md#step-355-wokwi-smoke-test)
· [Physical verification](HARDWARE.md#wi-fi-provisioning)

#### Step 35.5 and Step 35 final acceptance

Manual Wokwi Basic smoke acceptance passed 9/9. Startup, matrix
operation, connectivity, authenticated web access, System navigation,
Configure Wi-Fi dialog and cancellation passed. REST confirmed schema 18.

Final diagnostics reported 89,276 B current free heap, a 492 B
cumulative minimum and a 51,188 B largest contiguous free block.
Mounted LittleFS used 65,536 of 131,072 B. Display, Weather and HTTP
stack headroom measured 1,340 B, 3,308 B and 2,668 B respectively.
NTP was synchronized.

RES-01 retains the 492 B low-water mark and reduced 51,188 B largest
block for Step 32. The watermark sums per-region minima that can occur
at different times. The 89,276 B current free heap is a separate
acceptance sample. No memory investigation or optimization was performed.

Step 35.5 and parent Step 35 are complete within the agreed scope.
Production feature enablement and byte-identical shared gzip assets
are verified by the accepted build and packaging evidence. Physical
provisioning, Production runtime, networking, security, notifications
and resource verification remain open in Step 32.

### Step 35.6 cold boot versus software restart heap investigation

Completed diagnostic follow-up for RES-01 after Step 35 completion. Baseline
`42dd6fa016707e0d7a7ed49a3e7b3cdf67f4d7ca` on `main`. The user reported
about 12 hours of Wokwi Basic uptime without crashes or a change to the
492 B cumulative watermark.

| Wokwi Basic observation | Warm restart | Cold boot |
| --- | ---: | ---: |
| Current free heap (B) | 89,852 | 90,004 |
| Cumulative minimum free heap (B) | 23,184 | 320 |
| Largest contiguous free block (B) | 81,908 | 81,908 |
| LittleFS used (B) | 65,536 | 65,536 |
| Display / Weather / HTTP stack headroom (B) | 1,352 / 3,416 / 2,668 | 1,340 / 3,324 / 2,668 |

The warm restart retained uptime, consistent with UX-27. The cold start
reset uptime. Application setup has no reset-reason-dependent path.
The isolated trace confirmed that both software restarts reset the heap
watermark even though Wokwi uptime continued. The low watermarks developed
after application setup entry. Both cold boots used fresh storage with no
Wi-Fi credentials and an unresolved location. Both warm runs loaded stored
credentials and reused the persisted resolved location.

| Startup trace metric (bytes unless noted) | Cold 1 | Warm 1 | Cold 2 | Warm 2 |
| --- | ---: | ---: | ---: | ---: |
| Setup entry current free heap | 212,000 | 211,676 | 212,000 | 211,676 |
| Setup entry cumulative minimum heap | 177,468 | 177,320 | 177,468 | 177,320 |
| Current free heap before Weather | 90,536 | 90,676 | 90,520 | 90,684 |
| Current free heap at first valid Weather | 90,240 | 90,272 | 90,156 | 90,276 |
| Cumulative minimum heap at first valid Weather | 1,272 | 22,604 | 1,108 | 22,600 |
| Largest block at first valid Weather | 77,812 | 77,812 | 45,044 | 77,812 |
| First valid Weather (s) | 27.73 | 17.65 | 94.93 | 17.69 |

Both cold runs confirmed transient contention between location persistence
and Weather HTTPS. The 1,024 B persistence allocation failed with 1,572 B
current free and a 260 B largest block in Cold 1, and 1,244 B current free
and a 468 B largest block in Cold 2. Both location persistence retries
succeeded. Cold 2 also recorded a first Weather request failure (result 1,
HTTP status 0) of unknown cause. Automatic retry succeeded. Neither warm
run recorded a persistence allocation failure, and both initial Weather
requests succeeded. Warm 2 observed NTP synchronization inside the HTTPS
window without severe memory pressure. Display refresh remained near 30 FPS.

| Final REST diagnostic (B) | Cold 2 | Warm 2 |
| --- | ---: | ---: |
| Current free heap | 89,616 | 89,736 |
| Cumulative minimum heap | 1,108 | 22,600 |
| Largest contiguous block | 45,044 | 77,812 |
| LittleFS used / total | 65,536 / 131,072 | 65,536 / 131,072 |
| Display / Weather / HTTP stack headroom | 1,312 / 3,328 / 6,236 | 1,216 / 3,408 / 6,224 |

Cold 1 and Warm 1 lack final REST diagnostics because the disposable
project could not bind localhost:8180 (EADDRINUSE). Forwarding the
disposable project on localhost:8181 resolved the conflict.

Current heap recovered, and the runs showed no progressive memory leak.
The 32,768 B largest-block reduction recurred in Cold 2. Its precise cause
remains unknown. The cumulative watermark sums per-region minima that may
occur at different times. Current-free checkpoints may miss short peaks.
Reset type and persistent-storage state were coupled in these runs.
Physical cold boots with retained NVS and LittleFS remain unverified.

The isolated Wokwi Extended trace build passed with 75,268 B static
RAM and 1,363,878 B application flash, leaving 602,202 B of application
partition headroom. Compared with Step 35.5 Wokwi Basic, the increases
are 48 B RAM and 3,364 B flash. Compared with ordinary Extended, the
increases are 11,996 B RAM and 271,280 B flash. The trace profile runs
application services, while ordinary Extended runs the regression path.
Verified packaging produced the disposable 131,072 B LittleFS image
with the current Wokwi defaults and web assets.

[Manual trace procedure](DEVELOPMENT.md#step-356-startup-heap-trace).
RES-01 and UX-27 retain Step 32 physical verification. The
OperationScheduler decision remains deferred until that verification.

### Step 35.7 location persistence and Weather retrieval sequencing

Implemented on baseline `7ad47c05731d4353a66474a34755964d8296ff6a`
(`main`). Complete within the tested Wokwi scope. Weather submits each new geocoding
result through the existing mailbox after transport cleanup. The configuration
owner acknowledges the location generation after its first persistence attempt
returns and releases its temporary allocations. Weather can then retrieve
using the resolved location in memory even when the attempt failed. The
existing owner retry deadline still applies. A short critical section grants
exclusive access to either the location save attempt or Weather HTTPS work.
Storage and network I/O run outside the critical section.

An obsolete completion cannot release a newer location. Disable/re-enable
preserves a pending result for the same location, and retrieval still requires
connectivity and valid time. An already resolved stored location skips the
handoff. Other configuration writes retain their existing behavior. RES-01
remains open for Step 32 physical validation.

The focused Weather host fixture passed, including successful and failed
first attempts, stale completions, retry exclusion and resumption,
re-enable, and reconnect. `pio run -e esp32dev -e esp32dev_wokwi -j 6`
passed for both Basic profiles in an isolated build directory.
`pio run -e esp32dev_wokwi -j 6` passed in separate directories with
`DIAGNOSTICS_LEVEL=1` for ordinary Extended and with the additional
`MATRIX_STARTUP_HEAP_TRACE=1` flag for the disposable trace. Extended
regressions compiled and were not executed. LittleFS verification passed.

| Build | Static RAM (B) | Application flash (B) | RAM / flash delta (B) |
| --- | ---: | ---: | ---: |
| Production Basic | 76,548 | 1,378,378 | +24 / +380 |
| Wokwi Basic | 75,244 | 1,360,890 | +24 / +376 |
| Wokwi Extended | 63,296 | 1,092,630 | +24 / +32 |
| Wokwi Extended startup trace | 75,292 | 1,364,298 | +24 / +420 |

Standard profile deltas use the accepted Step 35.5 builds carried forward
at the Step 35.6 baseline. The startup trace delta uses the accepted
Step 35.6 trace build.

#### Step 35.7 final acceptance

All four manual startup trace runs passed. Both fresh-storage cold boots
observed `geocode.first.cleaned` → `location.persistence.completed` →
`weather.first.before` → `weather.first.valid`. Both location saves
succeeded on their first attempt without allocation failures. Both warm
restarts reused the persisted location and skipped the persisting state.
Initial Weather retrieval succeeded in all four runs. Display refresh
remained near 30 FPS and all four runs synchronized NTP.

| Startup trace metric (B unless noted) | Cold 1 | Warm 1 | Cold 2 | Warm 2 |
| --- | ---: | ---: | ---: | ---: |
| Setup entry current free heap | 211,976 | 211,652 | 211,976 | 211,652 |
| Current free heap before Weather | 90,492 | 90,656 | 90,496 | 90,636 |
| Current free heap at first valid Weather | 90,184 | 90,248 | 90,188 | 90,236 |
| Cumulative minimum heap | 22,480 | 22,456 | 22,480 | 22,560 |
| Largest block at first valid Weather | 77,812 | 77,812 | 51,188 | 77,812 |
| First valid Weather (s) | 28.69 | 16.29 | 30.85 | 18.01 |

| Final REST diagnostic (B) | Cold 1 | Warm 1 | Cold 2 | Warm 2 |
| --- | ---: | ---: | ---: | ---: |
| Current free heap | 89,644 | 89,700 | 89,648 | 89,696 |
| Cumulative minimum heap | 22,480 | 22,456 | 22,480 | 22,560 |
| Largest free block | 77,812 | 77,812 | 77,812 | 77,812 |
| LittleFS used | 65,536 | 65,536 | 65,536 | 65,536 |
| Display stack headroom | 1,344 | 1,328 | 1,344 | 1,344 |
| Weather stack headroom | 3,152 | 3,232 | 3,152 | 3,232 |
| HTTP stack headroom | 6,084 | 6,148 | 6,288 | 6,148 |

Average cold-start cumulative minimum rose from 1,190 B to 22,480 B
(+21,290 B). The average cold-to-warm gap narrowed from 21,412 B to
28 B. Cold persistence allocation failures fell from 2/2 to 0/2.
These watermarks sum per-region minima and are separate from sampled
current free heap. Cold 2 temporarily dropped from a 77,812 B largest
block to 51,188 B during Weather, then recovered to 77,812 B without
restart. The cause of transient largest-block reductions remains unknown.
No functional regression or progressive heap depletion was observed.

The specific location-persistence and Weather HTTPS contention is resolved
within the tested Wokwi scope. Failed-save and retry exclusion/resumption
coverage comes from the accepted host fixture. The manual runs did not
exercise those paths. RES-01 remains open for Step 32 physical hardware
validation, and the OperationScheduler decision remains deferred.

[Manual acceptance](DEVELOPMENT.md#step-357-manual-startup-sequencing-acceptance)

### Step 35.8 Dashboard UI refinements

Implemented on `main` from `13f8fefb6b8330c371731ff0a1b44356e0894792`.
Display and Sensors lead the Dashboard, followed by Date & Time and
Weather, then Network and Configuration. The card links use existing
settings pages. Configuration opens System General, and Weather targets the
Weather group in Services. Indicators follow the readings and use the
existing REST states. Browser connectivity and device Wi-Fi remain separate.
The sensor endpoint reports effective availability, validity and freshness.
The Dashboard shows a waiting indicator while the first sensor response is
pending. A received unavailable status does not identify its underlying cause.

The old Refresh button already queued a Dashboard GET for System, Config,
Display, Sensors and Diagnostics. Network and Configuration were covered
by the first two routes. It had no progress feedback, and repeated clicks
could re-add a route that had already completed. The button now tracks a
single manual batch through the existing serialized poller. Snapshot
timestamps advance only after successful reads. Manual browser acceptance
confirmed the layout, hyperlinks, right-aligned status indicators and
Refresh behavior. Step 35.8 is complete.

JavaScript syntax, all 14 frontend host checks, the mocked Chromium
Dashboard regression in three locales, and all six asset-budget tests
passed. `pio run -e esp32dev -e esp32dev_wokwi -t buildfs` verified both
normal LittleFS packages. The shared gzip assets total 27,814 B, leaving
4,954 B under the 32 KiB cap. The normal Wokwi manifest resolves to the
previously accepted Step 35.7 Basic firmware and the updated LittleFS image.
This step made no firmware changes or rebuilds. Finalization reused the
accepted test and packaging results.

#### RES-01 normal Wokwi observation

| Metric | Observed (B) |
| --- | ---: |
| Current free heap | 89,804 |
| Cumulative minimum free heap | 7,248 |
| Largest free block | 73,716 |
| LittleFS used / total | 65,536 / 131,072 |
| HTTP stack headroom | 2,708 |
| Display stack headroom | 1,392 |
| Weather stack headroom | 3,140 |

The user observed significantly faster initial Weather retrieval following
Step 35.7. The cumulative watermark was lower than in the controlled
Step 35.7 startup trace. Additional browser activity is a possible
contributor, and the cause remains unknown. The cumulative watermark sums
per-region minima and is separate from the current free heap sample.
RES-01 remains open for Step 32 physical validation. The
OperationScheduler decision remains deferred.

[Dashboard acceptance checklist](DEVELOPMENT.md#step-358-dashboard-acceptance)

### Step 36 TextView refactoring

Implemented on `main` from `b6743918a3978485c27e595f7e4093dbbb1397ce`.
Step 36 is complete. TextView uses the existing static,
clipping and scrolling implementation. The registry, physical menu,
REST configuration and display representations, and web bindings use
`text`. The schema 19 decoder and REST writes use
`display.views.text`. Both packaged and compiled profile defaults use
schema 19, including the defaults used by factory reset.

The legacy reader maps the old view key and sequence ID before validating
and persisting the canonical configuration. It preserves text, appearance,
view availability, sequence order and durations and applies the existing
rules for older schemas. Existing recovery copies may retain their original
schema until rotated. RES-01 remains open for Step 32 and the
OperationScheduler decision is deferred.

Focused host checks covered customized schema 18 and 17 inputs against both
profiles, exact canonical comparison after save and reload, historical
migration, owner-side REST edits and legacy-name rejection, display sequence
and TextView rendering, and the physical Text menu binding. JavaScript
syntax, 14 frontend host tests, the mocked Chromium configuration fixture
and six asset-budget tests passed.

`pio run -e esp32dev -e esp32dev_wokwi -j 6` passed for both Basic
targets, including verified LittleFS packaging. Sizes are compared with
the accepted Step 35.7 firmware carried forward at the Step 35.8 baseline.

| Build | Static RAM (B) | Application flash (B) | RAM / flash delta (B) |
| --- | ---: | ---: | ---: |
| Production Basic | 76,548 | 1,379,582 | 0 / +1,204 |
| Wokwi Basic | 75,244 | 1,362,130 | 0 / +1,240 |

The four shared gzip files total 27,807 B, leaving 4,961 B under the
32 KiB cap. The normal Wokwi manifest and partition layout were unchanged.

#### Step 36 final acceptance

All 16 manual Wokwi acceptance tests passed. The user confirmed migration,
configuration preservation, persistence across restart, rendering, physical
menu and web administration behavior, manual and automatic navigation,
factory reset and general regression smoke checks.

Live REST reported `schemaVersion: 19`, `display.views.text` and the
`text` sequence identifier. The legacy `display.views.scrolling` key
was absent. Text content, appearance, scrolling attributes, mode and
duration policy matched the accepted configuration.

Finalization reused the accepted builds, packages and automated results.

[Wokwi acceptance checklist](DEVELOPMENT.md#step-36-textview-acceptance).

### Step 37.2 Empty TextView

Implemented on `main` from `614102d0a57cd7cd03ad5e09f1c87705cfb32f30`.
Step 37.2 is complete. The user confirmed that all tested functionality
passed manual Wokwi acceptance. The browser submitted an explicit empty
string, and the REST merge and decoder preserved it. The baseline
validator rejected the empty value, returning HTTP 422 before runtime
handoff or persistence. The Text leaf now permits empty strings and
retains its existing type, termination, length and UTF-8 checks.

The existing display path clears each frame to the view background.
An empty string supplies zero-width content and completes presentation
without scrolling. The standard duration and navigation behavior still
applies. Empty TextView provides background-only rendering using the
existing color and brightness settings. Schema 19, defaults and web
assets are unchanged. RES-01 remains
open for Step 32, and the OperationScheduler decision remains deferred.

Focused host checks passed for merge-patch semantics, invalid values, live
display handoff, saved JSON and restart reload, black and colored backgrounds,
scrolling restoration and the extended duration decision. Both Basic builds
passed with zero static RAM and application flash deltas against Step 36. Production used
76,548 B RAM and 1,379,582 B flash. Wokwi used 75,244 B RAM and 1,362,130 B
flash. The build hooks confirmed both LittleFS images were up to date.
Compressed assets remain at 27,807 B with 4,961 B headroom.
Finalization reused the accepted build, packaging and host test results.

[Manual acceptance checklist](DEVELOPMENT.md#step-372-empty-textview-acceptance)

### Step 37.3 BackgroundRenderer and global appearance

Implemented on `main` from `357046021bc5bad718727f65d708d4afce5aa9c6`.
Step 37.1 design and Step 37.3 implementation are complete. All 38 manual
Wokwi functional checks passed. A shared renderer fills the existing
framebuffer with the effective solid background before the view draws its
foreground. Foreground and background independently use local values,
per-view inheritance, or a global master override. Overlays keep their
existing appearance and rendering. Empty TextView and Weather sequencing
retain their existing behavior.

Schema 20 migrates local view colors and brightness, retains presentation
and overlay settings, and defaults all inheritance and master flags to
off. It reserves animation data and rejects background types other than
solid. Web Display → Appearance edits global layers. Individual
controls preserve local values while showing effective global values.
The physical Display menu offers global controls and a color palette.
The Views menu offers separate inheritance flags and hides each flag
while its corresponding master is enabled. Custom RGBW values entered
through the web are retained until explicitly changed.

Focused host checks passed for customized schema 19 and 17 migration,
schema 1 migration, factory-reset defaults, live PATCH and persistence,
background type, color and brightness
validation, all 16 foreground/background precedence combinations,
foreground rendering, empty text, overlays and physical menu bindings.
JavaScript syntax, 14 frontend host tests, the mocked Chromium configuration
fixture and six asset-budget tests passed.

`pio run -e esp32dev -e esp32dev_wokwi -j 6` and both verified LittleFS
packages passed. Compared with Step 37.2:

| Firmware | Static RAM | Application flash | RAM / flash delta |
| --- | ---: | ---: | ---: |
| Production Basic | 77,084 B | 1,391,214 B | +536 B / +11,632 B |
| Wokwi Basic | 75,780 B | 1,373,598 B | +536 B / +11,468 B |

The final four gzip assets total 28,852 B (+1,045 B against Step 37.2),
leaving 3,916 B after the accepted UX35 spacing correction.
Packaged defaults grew by 3,111 B per profile to 10,008 B and 10,009 B
for Production and Wokwi respectively, below the 16 KiB configuration
file limit. The partition layout is unchanged. RES-01 remains open for
Step 32, and the OperationScheduler decision remains deferred.

[Manual Wokwi acceptance](DEVELOPMENT.md#step-373-appearance-acceptance)

#### UX35 effective appearance layout

All 38 functional manual acceptance checks passed. The appearance editor's
inherited summaries used literal ASCII question marks in the JavaScript
strings. The correction uses read-only label/value rows with the existing
metrics styling. It retains separate inheritance and master-override
messages, shows pending global values, and preserves local values, flags
and the link to global settings. The user visually accepted the rows
and the subsequent 1rem gap above the button. UX35 is closed.

JavaScript syntax, 14 frontend host tests, the mocked Chromium appearance
and draft regression, and `git diff --check` passed. Both normal LittleFS
packages verified again after the CSS spacing correction. Finalization
reused the accepted builds, packages and tests.

#### RES-01 normal Wokwi observation

| Metric | Observed (B) |
| --- | ---: |
| Current free heap | 89,324 |
| Cumulative heap watermark | 5,268 |
| Largest free block | 77,812 |
| LittleFS used / total | 73,728 / 131,072 |
| Display stack headroom | 1,396 |
| Weather stack headroom | 3,224 |
| HTTP stack headroom | 2,436 |

NTP synchronized. These are observations from normal Wokwi use outside
a controlled resource benchmark. The cumulative watermark sums per-region
minima and is separate from the current heap sample. RES-01 remains open
for Step 32 physical verification. The OperationScheduler decision
remains deferred.

### Step 37.4 animated backgrounds and continuity

Implemented on `main` from `27fd5c4c076d9ab7e45a7d4ab184add25944339e`.
Complete. Manual Wokwi acceptance passed. The renderer dispatches Checkerboard,
Waves, Colour Cycle and Diagonal Stripes through the compile-time effect
registry. All effects draw directly into the existing framebuffer. The
global clock continues across view changes and hidden intervals. A local
clock restarts on view activation. The display skips animated drawing when
blanked or covered by the existing overlay path.

Schema 20 and the packaged defaults remain unchanged. Speed is 1–100 and
Solid remains the default. The authenticated System response discovers
effects through `backgroundEffects`. Web and physical controls reuse the
registry, preserve inactive settings and enforce inheritance restrictions.

Focused host checks covered rendering determinism, RGBW and zero brightness,
speed bounds, phase continuity, foreground composition, metadata, migration,
validation, menu bindings, persistence and factory reset. JavaScript syntax,
14 frontend host tests, the mocked Chromium appearance regression and
`git diff --check` passed. Both Basic builds and verified LittleFS packages
passed using `pio run -e esp32dev -e esp32dev_wokwi -j 6`.

| Basic build | Static RAM | Application flash | RAM / flash delta vs Step 37.3 |
| --- | ---: | ---: | ---: |
| Production | 77,428 B | 1,399,706 B | +344 B / +8,492 B |
| Wokwi | 76,124 B | 1,382,186 B | +344 B / +8,588 B |

Shared compressed assets total 29,354 B (+502 B), leaving 3,414 B.
Configuration fields and partition sizes are unchanged. RES-01 remains
open for Step 32 physical verification. The OperationScheduler decision
remains deferred.

[Manual acceptance and effect contract](DEVELOPMENT.md#step-374-animation-acceptance)

#### Foreground scrolling completion correction

Manual acceptance found that Extended could leave a bouncing TextView at
the far end. Bounce shared Once's endpoint completion signal. Loop also
used visible glyph coverage, allowing completion before the gap passed.
The scroller now uses its own movement timing for both completion signals.
Bounce includes the start delay, both travel legs and far-end delay. Loop
includes the initial delay and one text width plus the configured gap.
Both present the starting position at completion. Timed and existing
duration constraints still apply independently of background animation.

The focused host fixture passed for Bounce, Loop, Once, duration policies
and limits, and static, clipped and empty text. It also checked foreground
scrolling continuity through overlays and presence suspension. The
correction passed manual Wokwi retest after the final dwell adjustment below.

Both Basic builds passed after the correction. Compared with the original
Step 37.4 builds, Production uses 77,108 B RAM (−320 B) and 1,399,354 B
flash (−352 B). Wokwi uses 75,804 B RAM (−320 B) and 1,381,842 B flash
(−344 B). The build hooks reused both unchanged LittleFS images.

#### Bounce final dwell correction

The next manual retest confirmed the return traversal but found that the
completion signal arrived at the start of the return-position dwell.
Bounce now waits one `scrollStartDelayMs` dwell at the starting position
before reporting completion. The movement period is unchanged. That dwell
also serves as the next cycle's initial pause during continuous bouncing.
The existing Content and Extended caps and the independent Timed policy
still apply. The adjustment passed targeted manual Wokwi retest.

The focused host fixture and both Basic builds passed. Against the prior
scrolling correction, static RAM was unchanged and application flash fell
by 52 B in each profile. Production used 77,108 B RAM and 1,399,302 B
flash. Wokwi used 75,804 B RAM and 1,381,790 B flash. Both builds reused
their existing LittleFS images.

Manual acceptance covered the effect registry, global and individual
timelines, inheritance, master overrides, the physical menu and web
administration, Loop and Bounce completion, and the final Bounce dwell.

### Step 37.4.1 LED transmission and flash persistence diagnostics

Diagnostic acceptance is complete. The disposable project reused byte-identical
copies of the existing Wokwi Basic artifacts. In manual isolation,
checkerboard-like corruption appeared after Weather interval and foreground
colour changes and cleared just before the settings-saved message. Rapid view
navigation and repeated brightness adjustment did not reproduce it.

The legacy NeoPixelBus RMT transmitter refills its 64-symbol memory block in
32-symbol increments. Its interrupt is registered without
`ESP_INTR_FLAG_IRAM`, so flash operations that suspend the cache can mask
refills while asynchronous LED output overlaps deferred persistence. This
is a confirmed integration hazard. The Wokwi capture contains 240 complete
frames: 230 valid-length and 10 overlength, all with excess in multiples of
64 symbols.
All 10 contain exact nontrivial 64-bit tandem repeats. None of the 230 controls
do. The strongest event repeats one primitive 64-bit word 45 times. Nine
overlength frames also contain 101 total high/low pairings outside the driver
timings. Repeat removal can restore length, but did not recover a verified
reference image. The evidence strongly supports stale RMT data replay and
missed refilling in Wokwi. Serial events correlate approximately with
persistence. The exact replay mechanism, flash overlap and physical ESP32
behavior remain unverified.

Transmission corruption remains open for [Step 32](HARDWARE.md#led-transmission-and-persistence).

During Step 39.1 Wokwi acceptance, Weather interval saves produced visible
corruption with changing animations and with static red. The user observed
more severe and longer corruption as display activity increased. Identical-red
Colour Cycle showed corruption in four of five saves. Active static black
showed no visible corruption. An all-zero payload can conceal malformed
transmissions visually.

Source review confirmed a 1,000 ms forced refresh and unchanged-frame
comparison before final brightness scaling, power limiting and colour
conversion. Identical Colour Cycle colours keep the rendered background
constant, but static frames can still be retransmitted. Active black uses
the normal refresh path. Presence OFF sends an entry clear and skips normal
refreshes while held OFF.

A Weather-only change and ordinary save completion do not directly request
LED transmission. NeoPixelBus submits RMT asynchronously, and the LittleFS
save path does not wait for LED idle or prevent a new submission. The
1,000 ms refresh and 5,000 ms deferred save could align. Exact flash
overlap, the cause of the new observations and physical behaviour remain
unverified. The RMT finding remains open.
The historical pre-POST LED initialization restart stall remains a separate
finding. Corrective design is deferred. Step 37.5 is the next implementation
step.

#### Animated background editor layout follow-up

Global and individual Animated editors now use a full-width Effect row,
paired RGBW colour cards, and paired Brightness and Speed controls. Narrow
viewports stack them in the same order. Removed the outer animation fieldset
border while retaining the colour card borders. JavaScript syntax, 14
frontend host tests and mocked Chromium checks passed, including wide and
narrow layouts, RGBW edits, inheritance, master overrides, Apply and Discard.
Both LittleFS packages verified at 29,391 B of compressed web assets, leaving
3,377 B of headroom. Manual visual acceptance passed.

### Step 37.5 integration and final validation

Reviewed on `main` at `198ad18c9db683b36c2a4d1e1baa9e2d7142803a`.
The UI follow-up is committed separately. No new integration defect was
identified in the focused source review. Schema 20 defaults, migration,
validation and persistence share the existing configuration path. Physical
and web editors target the same settings, and global overrides select
effective values while preserving local values. The factory reset path
restores compiled defaults.

The display task draws the effective background into the existing framebuffer,
then foreground content; overlays use their own composition when active.
Presence controls output and visible presentation time, and the driver
applies power limiting before transmission. Background phase uses monotonic
time independently of foreground scrolling and sequence dwell. The effect
registry supplies the physical menu and REST metadata used by the web editor.

Reused the accepted Basic builds, focused rendering and configuration host
checks, JavaScript syntax, 14 frontend tests, mocked Chromium checks and both
verified LittleFS packages. Existing checks cover timeline and scrolling
interactions, the appearance configuration paths and cross-page draft
behavior. Remaining combined behavior is covered by manual INT-01 through
INT-12. No additional automated test execution was warranted. The current
package fingerprints and image hashes matched the saved verification receipts.

| Metric | Production Basic | Wokwi Basic |
| --- | ---: | ---: |
| Static RAM | 77,108 B (+560 B) | 75,804 B (+560 B) |
| Application flash | 1,399,302 B (+19,720 B) | 1,381,790 B (+19,660 B) |
| Packaged configuration default | 10,008 B (+3,111 B) | 10,009 B (+3,111 B) |

Deltas are against accepted Step 37.2. Build sizes were reused. Default
sizes and package receipts were checked from the current files. The final shared
compressed assets total 29,387 B (+1,580 B), leaving 3,381 B of the 32 KiB
budget. The configuration limit remains 16 KiB per file and LittleFS
capacity remains 128 KiB.

[Manual integration acceptance](DEVELOPMENT.md#step-375-manual-integration-acceptance)
passed all 12 scenarios (INT-01 through INT-12). The normal Wokwi REST snapshot
after the persistence restart gave the following comparison with Step 37.3.

| Metric | Step 37.3 | Step 37.5 | Change |
| --- | ---: | ---: | ---: |
| Free heap | 89,324 B | 89,804 B | +480 B |
| Cumulative heap watermark | 5,268 B | 22,676 B | +17,408 B |
| Largest free block | 77,812 B | 77,812 B | 0 B |
| LittleFS used / total | 73,728 / 131,072 B | 73,728 / 131,072 B | 0 B |
| Display stack headroom | 1,396 B | 1,152 B | −244 B |
| Weather stack headroom | 3,224 B | 3,216 B | −8 B |
| HTTP stack headroom | 2,436 B | 6,240 B | +3,804 B |

NTP synchronized in both observations. Step 37.5 reported one successful
sync at UTC epoch 1797263385, age 20,111 ms, with a 3,600,000 ms active
interval. These are observations from separate sessions. The cumulative
per-region heap watermark is distinct from simultaneous free heap. Step 32
retains the lower display stack headroom observation for physical validation.

The remaining visual correction resets structural configuration fieldsets.
Mocked Chromium reproduced the browser's 2 px groove border on the local
appearance group. The shared CSS reset preserves the fieldsets and leaves
the styled RGBW cards intact. All 14 frontend host tests and the focused
mocked browser regression passed. Production and Wokwi LittleFS packaging
verified 29,387 B of compressed web assets with 3,381 B headroom.

The final structural fieldset correction passed manual visual acceptance.
Step 37.5 and parent Step 37 are complete, including Steps 37.1–37.4.1,
the scrolling completion and final Bounce dwell corrections, UX35, and
the responsive animation layout follow-up. Step 32 retains transmission corruption and
the RMT cache-safety hazard, the separate pre-POST restart stall, uptime
verification, native flash and power-loss recovery, RES-01 and physical RGBW
appearance and animation quality. The OperationScheduler decision remains
deferred. The next planned activity is final system integration and UX polish,
including the [Wi-Fi notification backlog](ROADMAP.md#wi-fi-notification-lifecycle-and-readability).

### Steps 38.1 and 38.2 software integration

The Step 38.1 roadmap reconciliation is complete. Hardware has arrived and
assembly is pending. The approved sequence is 38.2 notification readability,
38.3 temporary AUX reboot retirement, 38.4 software release candidate
preparation, Step 32 physical validation, then provisional Step 39.

Step 38.2 was implemented on `main` from
`2621c6ef9ba59ac1267ec413bfbaf5b0013aaa09`. The observed feedback comes from
the Wi-Fi Setup modal, including simulated guest provisioning and authenticated
station changes. The old modal depended on the portal being open or the
station feedback window still running. The headless Wokwi flow has no portal,
so a success could make the modal ineligible before the first success frame.
Timed portal or station teardown could also end the former looping scroll.
Ordinary stored-credential startup and retries do not use this modal.

The display task now keeps a verified, saved success eligible until the
existing scroller completes one forward pass of `CONNECTED` and its address,
with a 450 ms start and end dwell at 24 pixels/s. The first rendered frame
starts the scroll. A new successful operation has its own identity, and
connection loss invalidates the displayed address. Pending and failure
instructions keep their existing lifecycle. Portal grace, station result
publication and service scheduling do not wait for the display.

The deterministic host fixture passed fast and slow attempts, end-column
rendering, end dwell, completion, repeated observation, supersession and
provisioning eligibility. The unchanged DisplayEngine modal dismissal path
resumes the normal presentation. Manual Wokwi Basic acceptance passed
12/12 (WIFI-01 through WIFI-12), including immediate replacement of obsolete
progress, independent service initialization, duplicate suppression and
unchanged ordinary stored-credential startup and reconnection. See the
[Wokwi checklist](DEVELOPMENT.md#step-382-wi-fi-display-acceptance).
Physical SoftAP provisioning, station switching and real link interruption
remain in Step 32.

`pio run -e esp32dev -e esp32dev_wokwi -j 6` passed with diagnostic
overrides cleared. Production Basic used 77,116 B static RAM and
1,399,486 B application flash (+8 B and +184 B versus Step 37). Wokwi
Basic used 75,812 B static RAM and 1,381,970 B application flash (+8 B
and +180 B). The normal build hooks verified both LittleFS images from
unchanged inputs. No separate packaging or Extended/Full run was needed.

| Wokwi Basic metric | Step 37.5 | Step 38.2 snapshot 1 | Step 38.2 snapshot 2 |
| --- | ---: | ---: | ---: |
| Free heap | 89,804 B | 89,864 B | 89,796 B |
| Cumulative minimum free heap | 22,676 B | 22,696 B | 22,660 B |
| Largest free block | 77,812 B | 81,908 B | 77,812 B |
| LittleFS capacity | 131,072 B | 131,072 B | 131,072 B |
| LittleFS used | 73,728 B | 73,728 B | 73,728 B |
| Display stack headroom | 1,152 B | 1,164 B | 1,320 B |
| Weather stack headroom | 3,216 B | 3,036 B | 3,224 B |
| HTTP stack headroom | 6,240 B | 6,284 B | 6,248 B |
| NTP synchronized | Yes | Yes | Yes |

LittleFS usage was unchanged. Heap and task stack observations were broadly
consistent with the baseline, with no material regression observed. These
samples do not establish a resource optimization or justify allocation
changes. All Step 32 resource validation remains open.

Step 38.2 is complete. Step 38.3 release input cleanup is next.

### Step 38.3 release input cleanup

Implemented on `main` from `299c06cad5a2a093e47da4e126500baff709df5f`.
The button task debounced and published the AUX hold through the shared
event queue. The display-task input controller mapped it to
`TemporaryRestart`, flushed serial and called `ESP.restart()` directly.
That bypassed owner-mediated restart preparation and the pending settings
and brightness save.

Removed the action, mapping, handler and its AUX-specific modal generation
exception. AUX remains wired and scanned, emits generic button events, and
participates in presence wake. It has no assigned application action.
Physical Settings → System → Restart and authenticated REST/web restart
retain their current confirmation, save, failure and restart semantics.
Existing restart and persistence acceptance remains applicable.

The focused host fixture passed AUX gesture generation with no mapped action,
existing button mappings, modal and wake routing, and shared confirmation
binding checks. `pio run -e esp32dev -e esp32dev_wokwi -j 6` passed with
diagnostic overrides cleared. Production Basic used 77,116 B static RAM
and 1,399,370 B application flash. Wokwi Basic used 75,812 B static RAM
and 1,381,846 B application flash. Static RAM was unchanged from Step 38.2
and flash decreased by 116 B and 124 B respectively. Both LittleFS images
were verified current by the build hooks. No separate packaging was run.

[Manual Wokwi Basic acceptance](DEVELOPMENT.md#step-383-release-input-acceptance)
passed 10/10 (AUX-01 through AUX-10). Short and long AUX presses in normal
operation and Settings triggered no application action. Generic wake and
SELECT, PLUS, MINUS and SET worked as expected. Physical restart cancellation
and confirmed restart with pending brightness persistence passed. Web restart
cancellation, confirmation and browser recovery also passed.

Step 38.3 is complete. Physical button and restart validation remain in
Step 32. The historical pre-POST restart stall remains a separate open
finding. Step 38.4 release candidate preparation and documentation
reconciliation is next.

### Step 38.4 software release candidate preparation

Candidate provenance and artifact receipts were checked on `main` at
`e2e511e23b44d599c120c3b83a59a0acd4900b53`. The
[candidate record](RELEASE_CANDIDATE.md) consolidates accepted software
evidence, build and dependency versions, final resource observations, package
limits and artifact hashes. Both existing LittleFS hashes and input
fingerprints matched their receipts. No firmware, package or simulator runs
were repeated. The Production deployment procedure, Step 32 commissioning
plan and consolidated software acceptance record were accepted. The
[Future BoW](ROADMAP.md#future-bow) records deferred features, the coordinated
maintenance proposals, proposed Version 1.0 documentation and conditional
technical debt. Step 38.4 and parent Step 38 are complete. Physical validation
is the next milestone once hardware assembly is ready. The final Version 1.0
scope and release decision remain pending.

### Step 39.1 additional background animations

Implemented on `main` from `072c34f99b984071d96ca6d3ecdb724487fbf27e`.
BOW-01 adds Breathing, Horizontal Gradient, Vertical Gradient, Ripple,
Twinkle and Plasma after the four existing entries. Registry-driven menu,
REST and web discovery continue to use the same configuration fields.
Schema 20 and both packaged defaults are unchanged. The effects use
integer rendering in the existing framebuffer. Twinkle is stateless and
Ripple computes its spatial phases at compile time. Frame rate and runtime
resources have not yet been measured for these effects.

Focused host checks passed catalogue and ID resolution, RGBW participation,
brightness and speed bounds, deterministic large-time rendering, cycle wraps,
gradient orientation, Ripple symmetry and Twinkle lifecycle continuity. The
existing shared animation fixture also passed. Both default configurations
passed validation and all ten IDs passed global and local codec round trips,
menu choice binding, REST catalogue discovery and unknown ID rejection.

Both Basic profiles passed via `pio run -e esp32dev -e esp32dev_wokwi -j 8`
with `PLATFORMIO_BUILD_DIR=.pio/step391-build` and diagnostic overrides cleared.

| Basic profile | Static RAM | Application flash | App-slot headroom |
| --- | ---: | ---: | ---: |
| Production | 77,116 B (0 B) | 1,402,126 B (+2,756 B) | 563,954 B |
| Wokwi | 75,812 B (0 B) | 1,384,674 B (+2,828 B) | 581,406 B |

Deltas are against Step 38. The normal build hooks verified isolated
LittleFS images with unchanged input fingerprints. No separate packaging
was run. Compressed assets remain 29,387 B with 3,381 B headroom. The
accepted firmware, ELF and LittleFS hashes at the normal candidate paths
were verified unchanged.

[ANIM-01 through ANIM-09](DEVELOPMENT.md#step-391-wokwi-animation-acceptance)
passed. ANIM-10 passed functionally. Quantitative physical performance and
resource validation are deferred to Step 32. BOW-01 and Step 39.1 are complete.
A separate animation performance investigation is unnecessary at this stage.

Running two Wokwi instances together significantly reduced simulation speed.
With one instance running, the user observed:

| Colour Cycle colours | Brightness | Speed | Wokwi simulation speed |
| --- | ---: | ---: | ---: |
| Red / Blue | 200 | 1 | 80–90% |
| Red / Blue | 200 | 100 | 80–90% |
| Red / Blue | 20 | 1 | 95–100% |
| Red / Blue | 20 | 100 | 95–100% |
| Red / Red | 200 | 100 | 95–100% |

LED transmission frequency is a plausible contributor to simulator overhead.
Simulation speed is distinct from ESP32 CPU utilization and rendered FPS.
No physical animation performance defect has been established. The
[persistence observations](#step-3741-led-transmission-and-flash-persistence-diagnostics)
remain part of the open RMT investigation.

### Step 39.2 temperature-dependent foreground colours

Implemented on `main` from `9af7600d3f4a45459a4cf4b7f34e2e108c8b2164`.
BOW-02 adds optional indoor and outdoor RGBW foreground gradients. Five
independent anchors use canonical tenths of a degree Celsius. Schema 20
migrates to schema 21 with Fixed mode, the original foreground settings
and the respective default gradients. Factory reset restores Fixed and
the same defaults. The physical and web editors present thresholds in the
selected unit. Global fixed appearance takes precedence, and invalid
measurements use the effective fixed fallback. Background animation and
the display update, measurement and persistence schedules are unchanged.

The deterministic rendering and menu-value fixture, schema 20 migration
and schema 21 round-trip checks, invalid gradient cases, 14 frontend host
tests, JavaScript syntax and mocked browser checks passed. The owner fixture
verified atomic rejection of an invalid REST configuration PATCH, live
foreground updates and acceptance of a valid physical-menu anchor change.
The normal Production and Wokwi Basic builds used isolated artifacts.
The separate Wokwi acceptance build provides deterministic outdoor samples
through the existing Weather event using a dedicated GPIO39 potentiometer and
GPIO4 fault switch. Indoor, ambient light and presence wiring are unchanged.
The fixture-only rebuild passed. Focused mocked GPIO checks passed independent
values, faults, recovery and endpoint coverage. Manual fixture validation
confirmed independent indoor and outdoor adjustment, fault and recovery,
default and custom gradients, interpolation and endpoint clamping.

| Basic profile | Static RAM | Application flash |
| --- | ---: | ---: |
| Production | 77,508 B (+392 B) | 1,412,386 B (+10,260 B) |
| Wokwi | 76,204 B (+392 B) | 1,394,810 B (+10,136 B) |

Deltas are against Step 39.1. Both verified LittleFS images contain the
matching schema 21 profile defaults (10,712 B and 10,713 B). Shared
compressed web assets total 30,106 B, leaving 2,662 B of budget headroom.
The [Step 38 release candidate](RELEASE_CANDIDATE.md) was archived and its
hashes verified. The accepted Step 39.2 Basic artifacts were restored to the
main workspace for routine builds and standard Wokwi.

[TEMP-C01 through TEMP-C12](DEVELOPMENT.md#step-392-temperature-foreground-acceptance)
passed (12/12). Step 39.2 and BOW-02 are complete.

The sequence editor usability issue remains open for a separate design
decision. Removing an Automatic-mode view from the sequence blocks Apply
until its mode is changed. Current validation is consistent with the
configuration contract. Step 32 commissioning remains open. See the
[D32 defect and acceptance record](#d32-software-stabilization) for the
later LED transmission and restart recovery evidence.

### Step 39.3 outdoor humidity and atmospheric pressure

Implemented on `main` against `81641c0c740f6ad9ba5ca6f121cb9f18e4fea84b`.
**Open for manual acceptance.** Schema 22 adds two Manual views and live
pressure units. Current readings and the three-hour pressure trend share
the existing weather acquisition and retained event. The font, event size
limit, partition layout and live Production and Wokwi providers are unchanged.

With `PLATFORMIO_BUILD_SRC_FLAGS` cleared, the main workspace command
`pio run -e esp32dev -e esp32dev_wokwi -j 6` passed. The filesystem
hook verified and packaged both 131,072 B LittleFS images with schema 22
defaults of 12,413 B and 12,414 B respectively. The four gzip web assets
total 30,329 B (+223 B), leaving 2,439 B under the 32,768 B limit.

| Basic profile | Static RAM (change from 39.2) | Application flash (change) | Slot remaining |
| --- | ---: | ---: | ---: |
| Production | 78,604 B (+1,096) | 1,425,646 B (+13,260) | 540,434 B |
| Wokwi | 77,300 B (+1,096) | 1,408,066 B (+13,256) | 558,014 B |

The first compile exposed a 68 B settings event. Reordering the fields
restored the 64 B limit. Host checks used MSVC C++17 and disposable
in-memory LittleFS and NVS substitutes in the main workspace.

- `.pio\393host\compile.cmd` passed schema 21 migration from fixtures
  reconstructed from both profile defaults, including a full 32-row
  sequence, schema 22 round-trip, validation, manual selection, automatic
  exclusion, REST PATCH, physical-menu setting transactions and persistence.
  The fixtures were not legacy firmware exports.
- `.pio\393host\weather.cmd` ran [weather-views-host.cpp](../test/weather-views-host.cpp)
  against the provider parser, REST read model and real framebuffer code.
  Independent validity, stale recovery, 0 and 100 percent, trend thresholds,
  out-of-order times, interpolation, missing data, unit changes, rounding,
  masks, widths, Bounce, Loop and foreground inheritance passed. Both
  command wrappers are local build artifacts.
- `node --test test/web-configuration.test.cjs` passed 14/14.
  `node test/web-datetime.browser.cjs` passed in three Chrome locales.
  `node test/web-shared-draft.browser.cjs` passed the combined view-mode
  and pressure-unit PATCH. Both used mocked HTTP responses. OpenAPI YAML
  parsing and field checks passed. `git diff --check` passed.

No live Wokwi or physical run, Extended or Full diagnostics, or stress loop
was performed. Confirm live HTTPS, runtime heap and stack, physical controls,
animated appearance, reboot persistence and visual output with
[WX-01 through WX-06](DEVELOPMENT.md#step-393-weather-acceptance).
The existing sequence editor usability issue and Step 32 findings remain open.

### Step 39.3.2.5 asynchronous mutations and resource serialization

**Functionally complete within the reported acceptance scope.** Browser startup,
authentication, configuration, restart, factory reset and conflict recovery
passed. The focused weather location change followed by a time zone change
passed after the editor baseline and queued-edit corrections. The commit is
still pending.

The current filesystem footprint was validated with 128 KiB LittleFS, a
64 KiB compressed web asset cap and the unchanged 16 KiB configuration file
limit. Current resource utilization was accepted for the exercised workload.
This acceptance does not establish worst-case writable capacity, precise
scheduler contention timing, or coverage of unexercised exceptional paths.

Deferred work includes worst-case LittleFS capacity validation, possible
expansion to 256 KiB and further heap optimization when justified, exhaustive
concurrency, fault-injection and long-duration testing, and physical ESP32
resource validation. Reopen the original mutation outcome warning investigation
only if it recurs.

### Step 39.4.5a.8 diagnostic cleanup

Removed 45 embedded diagnostic test files and approximately 23,750 net
source lines. Removed the Basic, Extended and Full diagnostic levels,
`DiagnosticsConfig.h`, and regression-only hooks and startup paths.
Standard application execution is unconditional. Reordered `SettingsResult`
to fit the existing 64-byte event payload without increasing capacity.

Retained PowerOnSelfTest, serial operational health reporting,
`/api/v1/diagnostics`, heap and task stack monitoring,
`ConfigurationHeapDiagnostics`, and independent host-side tests.
`MATRIX_STARTUP_HEAP_TRACE` (Wokwi only) and `MATRIX_OPERATION_HEAP_TRACE`
remain available and default to disabled.

Wokwi compilation and smoke tests DC11–DC21 passed. The Production build
and enabled optional tracing paths remain unverified. Independent host
tests were not executed for this diagnostic cleanup record.

### D32 software stabilization

| Defect | Disposition |
| --- | --- |
| D32-01 | CLOSED — LED corruption during flash operations. The accepted implementation uses modern RMT TX and coordinated flash protection. |
| D32-02 | CLOSED — Default colour palette restored. |
| D32-03 | CLOSED — Not a defect. |
| D32-04 | CLOSED — Web UI configuration synchronization. |
| D32-05 | OPEN, deferred — Transient minimum free heap of 6,792 bytes against the unchanged 8,192-byte threshold. |

The root causes of the original RMT corruption and the low-heap observation
remain unproven. Temporary Wokwi logic analyzer instrumentation was removed.

**D32-05.5 CLOSED/PASS — application code investigation.** The review found no
concrete cause for the low minimum internal heap that justified further
application changes. Library, framework and SDK internals were identified as a
possible next avenue and deliberately left uninvestigated. Keep the diagnostic
capabilities and reconsider deeper investigation only if representative native
testing shows a meaningful resource or reliability problem.

**D32-05.6 DEFERRED — native validation.** The resource issue remains open.
See [SD-12-R01](#sd-12-r01-native-resource-acceptance) for the related acceptance
record and unchanged thresholds.

**Intermittent display corruption follow-up.** During final Step 39.6 Wokwi
testing, the user observed momentary visual corruption while adjusting manual
brightness with physical buttons at gamma 2.2. The display recovered without
intervention and subsequent attempts did not reproduce it. Diagnostics recorded
zero transmission failures and timeouts. Successful transmission completion
does not establish pixel correctness. Possible concurrent weather activity was
unverified, and no causal relationship with gamma, button adjustment, weather,
persistence, RMT or another operation has been established. Retain the original
D32-01 disposition and observe the recurrence during native endurance testing.

Standard Wokwi and native builds passed. User-executed Wokwi migration smoke
tests, configuration-preserving native deployment and startup smoke tests
passed. User-executed native regression results follow.

| Check | Result | Observations |
| --- | --- | --- |
| NR-01 Display integrity | PASS | None |
| NR-02 Weather synchronization | PASS | None |
| NR-03 Apply and Discard | PASS | None |
| NR-04 Temperature conversion | PASS | None |
| NR-05 Inactive gradient | PASS | None |
| NR-06 Restart recovery | PASS | None |

The forced deferred-reconciliation timeout path was not explicitly verified.
Native deployment negative paths and rollback were not exercised.

### Step 39.5 diagnostics and monitoring

**Functionally CLOSED/PASS.** Integrated validation covered estimated matrix
power and energy, Wi-Fi association, rendering and transmission, flash
protection, heap and stack, LittleFS, configuration persistence, NTP, weather,
location, scheduler and HTTP request diagnostics through REST and the scoped Web
UI. Step 39.5.5 and Step 39.5.6 heap observations are recorded under SD-12-R01.
Native resource acceptance and physical power accuracy remain deferred.

### Step 39.6 gamma correction

**Functionally CLOSED/PASS.** GT-01 through GT-10 passed. GT-11 migration and
factory defaults passed implementation review without dedicated destructive
runtime testing. GT-12 passed functionally with resource acceptance deferred.
Saved off-step slider values and pending gamma during immediate saves were
accepted by source review only. The intermittent display corruption recurrence
is retained in the [D32 record](#d32-software-stabilization).

At 80% manual brightness, all three samples per setting matched:

| Gamma | Effective output | Estimated power |
| --- | ---: | ---: |
| 1.0 | 204 | 14.895 W |
| 2.2 | 156 | 11.680 W |
| 3.0 | 131 | 10.000 W |

The user confirmed automatic brightness, ambient response, presence dimming,
presence OFF and recovery, and physical brightness adjustment. Physical
adjustment retained gamma and the existing 5-point increments.

The firmware build used 84,952 / 327,680 bytes static RAM, up 256 bytes from
84,696 within the 320-byte budget, and 1,460,421 / 1,966,080 firmware bytes,
up 5,728 from 1,454,693. Compressed JavaScript used 44,061 / 65,536 bytes.
These measurements precede the final frontend-only corrections.

The schema 25 frontend decoder was corrected. A later stale JavaScript response
was resolved by forced LittleFS regeneration and a Wokwi restart. Invalidation
source review found no concrete defect and the cause remains unconfirmed.
Packaging code was untouched. Revisit only on recurrence or new evidence.
[Recovery procedure](DEVELOPMENT.md#wokwi-stale-web-asset-recovery)

### SD-12-R01 native resource acceptance

**DEFERRED.** Originated in Step 39.5.5 and tracked alongside
[D32-05.6](#d32-software-stabilization) in existing native validation. This is
an acceptance item for native commissioning and the 24–48-hour endurance test.

| Workload | Minimum internal free heap |
| --- | ---: |
| 39.5.5 normal operation | 13,880 B |
| 39.5.5 concurrent activity | 7,900 B |
| 39.5.6 integrated validation | 7,908 B |
| 39.6 initial startup | 11,852 B |
| 39.6 final GT-12 | 7,040 B |

| Final GT-12 metric | Observed | Threshold where applicable |
| --- | ---: | ---: |
| Free heap | 80,220 B | |
| Minimum internal free heap | 7,040 B | ≥8,192 B |
| Largest free block | 42,996 B | |
| Display stack headroom | 1,128 B | ≥1,024 B |
| Weather stack headroom | 3,080 B | ≥2,048 B |
| HTTP stack headroom | 2,076 B | ≥2,048 B |
| Rendering | 30 FPS | Approximately 30 FPS |
| Accepted / completed transmissions | 1,488 / 1,488 | |
| Transmission failures / timeouts | 0 / 0 | |
| Configuration saves | 21/21 successful, 0 failed, none pending | |
| Flash protection | 21/21 completed, 0 acquisition timeouts | |
| Diagnostics payload | 1,955 B | ≤2,560 B |
| LittleFS used / total | 102,400 / 131,072 B | |

GT-12 reported schema 25, manual 80%, gamma 2.2, effective output 156/255,
active presence, saved persistence, and no restart required. Weather retrievals
were 2/2 successful, location was resolved and NTP was synchronized. All 61 HTTP
server error responses were scheduler-busy responses.

GT-12 was 1,152 bytes below the minimum heap threshold. HTTP stack passed by
28 bytes. Recovered free heap remained approximately 80 KB and no allocation
failures were observed. Workloads differed and the cause of the lower minimum
remains unknown. The evidence does not establish gamma as the cause, progressive
fragmentation or a memory leak. Full resource acceptance, physical gamma
perception and power accuracy, and native persistence across power cycles remain
outstanding.

### Step 39.4 final acceptance

Step 39.4 functional acceptance and final integrated Wokwi acceptance
passed. The firmware version and updated percentage glyph were accepted.
The integrated scope included AUX configuration and runtime actions,
temporary display navigation, Copyright, schema 24, the physical menu,
the Web UI and REST contract, and the Wokwi diagram.

| Final integrated Wokwi snapshot | Measurement |
| --- | ---: |
| Free heap | 81,916 bytes |
| Minimum free heap | 15,300 bytes |
| Largest free block | 73,716 bytes |
| Display stack headroom | 1,148 bytes |
| Weather stack headroom | 3,020 bytes |
| HTTP stack headroom | 2,664 bytes |
| LittleFS used | 90,112 / 131,072 bytes |

These measurements describe one integrated snapshot. Sustained production
stress testing, physical resource and timing validation, and commissioning
remain in Step 32. Optional tracing and independent host test results are
outside this acceptance record.
