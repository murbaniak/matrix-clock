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

- Step 26.4 completed button brightness adjustment, feedback overlays, and deferred persistence with schema 6 migration. Manual Wokwi validation confirmed persistence across AUX software reboots.

- Step 27.1 completed the core physical settings menu engine and schema 7 migration. Manual Wokwi validation passed.

- Step 27.2 completed reusable draft editors, read-only entries, confirmed actions and
  targeted deferred configuration transactions. Manual validation passed.

- Step 27.3 implemented production physical settings, Restart and protected Factory Reset,
  with schema 8 migration. All 23 manual validation items passed.
- Step 27.3.1 restores stationary numeric clock presentation and introduces schema 9
  view modes. All 19 manual validation items passed.
- Step 27.4 completed the engineering review, corrections, host validation and partial
  Wokwi Basic baseline for the current development stage. [Engineering review](STEP_27_4_REVIEW.md)

- Step 27.5 added named RGBW colours to schema 9 configuration. All eight manual
  acceptance tests passed, completing the Step 27 milestone.

- Step 27.6 completed content-aware view duration and schema 10 migration.
  All 17 manual acceptance checks and the separate menu inactivity check passed.

- Step 28 integrated BH1750 ambient light measurement and schema 11 migration.
  Targeted Wokwi acceptance checks passed after the DevKit v1 pin naming correction.
- Step 29.2 unified the brightness overlay icon and layout in both modes.
  All four manual acceptance tests passed.

- Step 30.1 completed LD2410C acquisition, Wokwi simulation and schema 13 migration.
  All eight manual Wokwi acceptance tests passed.

- Step 30.2 completed presence-based display inactivity control. All 17 manual
  Wokwi acceptance tests passed.

- Step 30.2.1 consolidated view and overlay appearance under schema 14.
  All 16 manual Wokwi acceptance tests passed.

- Step 30.3 completed presence-aware button wake-up and interaction overrides.
  All 25 manual Wokwi acceptance tests passed.

- Step 30.4 completed physical sensor configuration and persistence. All 36 manual
  Wokwi acceptance tests passed. Ambient light, automatic brightness and presence
  detection functional implementation are complete.

- Step 31.1 completed MAX6675 indoor temperature acquisition and schema 15 migration.
  All 11 manual Wokwi acceptance tests passed.

- Step 31.2 added indoor temperature view integration regressions for retained
  delivery, rendering, recovery and scroll continuity. Step 31.1 already
  satisfied the functional requirements. Both focused host checks and all
  five manual Wokwi acceptance tests passed.

- Step 31.3 added global temperature formatting preferences and the physical
  Temperature submenu. Schema 16 migration preserves the legacy indoor unit.
  All 26 manual Wokwi acceptance tests passed.

- Step 31.4.2 resolved the independent P2 presence event coalescing finding.
  Nine focused host checks and all 15 manual Wokwi acceptance tests passed.

- Step 31.4.3 completed shared expiry of retained indoor temperature, weather,
  ambient light and presence measurements. Eight focused host checks and all
  20 manual Wokwi acceptance tests passed.

- Step 31.4.4 resolved the independent P3 loop scrolling completion finding.
  Eight focused host checks and all 18 manual Wokwi acceptance tests passed.

- Step 31.4.5 accepted the integrated technical review and closed Step 31 with
  95/95 manual Wokwi checks and 25/25 focused Step 31.4 host checks.

## Earlier delivery order

Step 33 moved ahead of Step 32 while physical hardware delivery was pending.
See the [Step 38 delivery order](#step-38-delivery-order) for the current plan.

| Step | Scope |
| --- | --- |
| 32 | Physical hardware integration and validation. Deferred while hardware is assembled. |
| 33 | Application services and comprehensive versioned REST API. Complete within the accepted scope. |
| 34 | Complete within the accepted Wokwi Basic scope. [Design and coverage review](WEB_INTERFACE.md). |
| 35 | Wi-Fi provisioning and recovery. Complete within the accepted implementation, host, build, packaging and Wokwi Basic scope. Physical acceptance remains in Step 32. |
| 36 | TextView refactoring. Complete. |

Future client work includes a mobile application and home automation integration.

Step 35.2 integrates SoftAP and the captive portal. Step 35.3 connects
the local controls and matrix feedback. Both increments use essential
focused host tests, standard builds, verified asset packaging and a brief
manual Wokwi smoke test of existing functionality. Step 32 owns
[actual provisioning runtime, end-to-end acceptance and active resource measurements](HARDWARE.md#wi-fi-provisioning).

Step 35.4 merges Network into System, with General, Network and
Administration subpages. It adds authenticated web-based Wi-Fi
configuration without SoftAP, reusing scanning, verification and
credential persistence. It adds mDNS discovery and matrix IP address
feedback. Physical runtime acceptance remains in Step 32.

**Step 35.5 — Production web enablement and unified asset packaging**

- Use a common web asset source directory.
- Verify gzip packaging for both Production and Wokwi.
- Retain environment-specific default configurations.
- Enable REST, web administration and Wi-Fi provisioning in Production.

**Step 35.6 follow-up is complete.** Wokwi fresh-storage cold boots
reproduced transient contention between location persistence and Weather
HTTPS. RES-01 and the OperationScheduler decision remain with Step 32.

**Step 35.7 follow-up is complete.** All four Wokwi startup trace runs
passed after sequencing resolved-location persistence with Weather HTTPS.
RES-01 retains its Step 32 physical verification scope. The
OperationScheduler decision remains deferred.

**Step 35.8 follow-up is complete.** Manual browser acceptance confirmed the
Dashboard layout, card links, status indicators and Refresh behavior.
The additional normal Wokwi resource observation remains under RES-01
for Step 32 physical validation.

**Step 36 — TextView refactoring is complete.** Schema 19 renames the Text
view and its sequence and configuration identifiers. All 16 manual Wokwi
acceptance tests passed.

**Step 37.2 — Empty TextView is complete.** Manual Wokwi acceptance passed.
Reuse TextView with empty text for
background-only display. The existing background color and brightness
control the result. A dedicated BackgroundView is unnecessary.

**Step 37.1 design and Step 37.3 implementation are complete.** All 38
manual functional checks passed, and UX35 and its spacing correction
were visually accepted.

**Step 37.4 — Animated backgrounds.** Complete. Four registry-backed effects and
monotonic global and per-view timelines are implemented in schema 20.
Manual Wokwi acceptance passed, including the TextView scrolling corrections.

**Step 37.4.1 — LED transmission and flash persistence diagnostics.** Complete.
One Wokwi GPIO23 capture confirms overlength frames and nontrivial repeat
patterns. Flash/RMT timing correlation and physical hardware verification
remain open in [Step 32](HARDWARE.md#led-transmission-and-persistence).

**Step 37.5 — Integration and final validation.** Complete. All 12
[manual integration scenarios](DEVELOPMENT.md#step-375-manual-integration-acceptance)
and the final structural fieldset visual check passed. Parent Step 37 is
complete. The next planned activity is final system integration and UX polish.

### Step 38 delivery order

Hardware has arrived and is awaiting assembly. Continue the following software
work in Wokwi while Step 32 waits for the physical bench.

| Step | Scope |
| --- | --- |
| 38.1 | Roadmap and backlog reconciliation. Complete and accepted. |
| 38.2 | Wi-Fi notification lifecycle and readability. Complete. WIFI-01 through WIFI-12 passed. |
| 38.3 | Next implementation step. Release input cleanup and retirement of the temporary AUX reboot. |
| 38.4 | Software release candidate preparation and documentation reconciliation. |
| 32 | Physical hardware integration and validation. |
| 39 | Hardware-driven corrections and final release (provisional). |

Existing Step 32 findings and post-release items retain their scope.

#### Wi-Fi notification lifecycle and readability

Scheduled for final system integration and UX polish after Step 37. Startup
`WI-FI CONNECTING` and `WI-FI CONNECTED` notifications sometimes appear
briefly, and the connected text can disappear before it is fully shown. The
existing setup and station-change modal used service-side portal and feedback
lifetimes to decide when to close, independent of what had been rendered.

`WI-FI CONNECTING` reflects the current attempt and may be interrupted by a
connection state change. `WI-FI CONNECTED` should complete one readable
scrolling presentation before the normal view sequence resumes. Drive that
transition from content completion, respecting scroll speed and start and end
delays. Wi-Fi, NTP, Weather, REST and other services continue independently.
Preserve notification priority, provisioning interactions and handling of
obsolete states. Reuse the existing notification and scroller lifecycle
without adding blocking delays, tasks, queues or configuration properties.

### Step 33 delivery order

| Step | Scope |
| --- | --- |
| 33.1 | Lightweight API design and contract. [Approved and complete](REST_API.md). |
| 33.2 | Configuration ownership, concurrency and shared application operations. Complete. All 15 manual Wokwi acceptance tests passed. |
| 33.3 | HTTP server and read-only endpoints. Complete for opt-in Wokwi development. Ten manual groups passed, one deferred. |
| 33.4 | Configuration updates, runtime commands and authentication |
| 33.4.1 | HTTP Basic authentication for Wokwi opt-in reads. Complete. All 12 default-authentication Wokwi groups passed. Custom-password acceptance carries forward. |
| 33.4.2 | Configuration PATCH and password-change API functionally complete for opt-in Wokwi. Manual acceptance recorded 38 passes, zero failures and one deferred measurement (E2). |
| 33.4.3 | Display navigation, restart and factory reset complete. All seven planned manual groups passed. Wokwi Basic enables REST and localhost forwarding by default. |
| 33.5 | Integration, security review and validation complete. Step 33 REST phase closed. Group J demonstrated overlap and settled recovery. Physical validation continues in Step 32. |

Step 34 completed under the
[web interface resource constraints](DECISIONS.md#step-34-web-interface-resource-constraints).

### Step 34 delivery order

| Step | Scope |
| --- | --- |
| 34.1 | Web interface design and architecture. Approved and complete. |
| 34.2 | Static asset serving, authentication and responsive application shell complete. Software restart accepted on retest with a deferred early-startup finding. |
| 34.3 | Complete. Dashboard and live polling accepted after a targeted restart and confirmation-menu retest. Intermittent pre-POST restart stall is not recently reproducible. Physical hardware verification remains open in Step 32. |
| 34.4.1 | Complete. REST PATCH coverage and all five Wokwi Basic acceptance stages passed. |
| 34.4.2 | Complete. Browser configuration editors accepted in Wokwi Basic (193/193 checks). |
| 34.4.2.1 | Complete. Web interface UX refinements and final horizontal layout accepted. |
| 34.4.3 | Complete. Live Configuration Application accepted within the verified Wokwi scope. |
| 34.4.3.1 | Live Display and Overlay configuration (RT-01). Complete. 130/130 manual checks passed. |
| 34.4.3.2 | Complete. Live DateTime configuration and NTP synchronization diagnostics accepted, 208/208. |
| 34.4.3.3 | Complete. Live Weather and Sensor configuration accepted. All 228 applicable manual checks passed. |
| 34.4.3.4 | Complete. Integrated live configuration acceptance reconciled from 566 passed manual checks and existing automated evidence. |
| 34.4.4 | Complete. Location Search and Regional Configuration. All 87 Wokwi Basic manual checks passed. |
| 34.5 | Complete. Web administration accepted in Wokwi Basic with 143 of 145 checks passed and two deferred to Step 32. |
| 34.5.1 | Complete. Administration refinements and automatic uptime polling accepted. |
| 34.5.2 | Complete. Password validation focus, notification text and final password dialog spacing accepted. |
| 34.5.3 | Complete. Acceptance closed with UX-27 deferred and resource and storage work retained in Step 34.6. |
| 34.6.1 | Complete. Accepted gzip level 6 and retention of the existing flash layout. |
| 34.6.2 | Complete. Verified gzip-only Wokwi packaging and authenticated delivery passed all 62 Wokwi Basic acceptance checks. |
| 34.6.3 | Complete within Wokwi Basic scope. The largest settled block held at 57,332 B across four focused refreshes. RES-01 remains open for Step 32 physical verification. |
| 34.6.4 | Complete within Wokwi Basic and deterministic host scope. Physical write interruption and power-loss verification remain in Step 32. |
| 34.6.5 | Complete. Final acceptance reuses accepted Step 34 evidence and the final persistence-run REST smoke test. |

**Step 34.4.2.1**

- UX-01: Display subpages and individual view/overlay selectors.
- UX-02: Fixed bottom action and status bar.
- UX-03: Decouple Apply and Discard availability from deferred persistence.
- UX-04: Human-readable time units.
- UX-05: Inline validation on focus loss.
- UX-06: Display permitted input ranges.
- UX-07: Human-readable timezone selector.
- UX-08: Consolidate regional presentation preferences in the web interface while preserving the configuration schema.

**Step 34.4.3**

- RT-01: Closed in Step 34.4.3.1.
- UX-21: Closed after targeted manual retest.
- UX-22: Closed as expected browser behaviour. The reported browser confirmed en-US, Europe/Berlin and h12.
- UX-23, DIAG-01 and CFG-02: Closed after targeted manual acceptance.
- UX-24: Closed. Dashboard refresh accepted, with the provider-dependent Berlin postcode check deferred under LOC-01.
- RT-02: Resolved within the verified Wokwi Basic scope. Live DateTime, Weather and Sensor configuration accepted.
- RES-02: Addressed for Step 34.4.3.2 by the combined 72 KiB asset guardrail. Group E observed 24,576 B of mounted LittleFS headroom. Continue asset and filesystem capacity monitoring.
- RT-03: Investigate recurring Wokwi clock drift and verify periodic synchronization
  and drift correction during physical hardware testing in Step 32.

**Step 34.4.4**

- LOC-01: Closed within Wokwi Basic scope. City and postal searches and the UX-24 refresh regression passed. DE/10115 remained unresolved and is recorded as a provider limitation.
- CFG-01: Closed within Wokwi Basic scope. Schema 17 migration and live regional preferences passed.

**Step 34.5**

- UX-25, UX-26, UX-28, UX-29 and AUTH-01 are closed. See the [final acceptance record](PROJECT_STATUS.md#step-3453-final-acceptance).
- UX-27 remains open for Step 32 physical verification. Wokwi checks C12 and D15 are deferred.
- Step 34.5 closed with a temporary 80 KiB combined web asset cap pending the Step 34.6 storage evaluation.

**Step 34.6.2**

- HTTP-01 is closed as a non-reproduced observation. The initial empty-header timeout has an unknown cause. See the [final acceptance record](PROJECT_STATUS.md#step-3462-final-acceptance).
- RES-01, UX-27 and the existing hardware findings remain open for Step 32.

RES-01 also belongs to Step 32 physical validation. Investigate the 5,816 B
minimum free heap observed during Step 34.4.2 and the 3,052 B minimum
observed during Step 34.4.2.1, plus the 3,444 B minimum and reduced largest free block observed during Step 34.4.3.1.

RES-02 is addressed for the accepted LittleFS layout and Wokwi Basic
persistence workload. Step 32 retains native interrupted-write and
physical power-loss verification on disposable storage. Step 32 also
retains the RES-01 resource and interruption checks, including the
historical 1,280 B heap low-water mark, along with RT-03, sensor, cold-start
and software restart verification.

Keep endpoints within controlled development testing until HTTP Basic
authentication is operational on every route. Initial deployment is limited
to trusted intranets. Step 34 owns the administrator password change interface. Step 35 remains focused on Wi-Fi provisioning.

The physical menu and REST API will share application services and configuration
transactions. Factory reset remains a confirmed operation. See the
[reset safeguards](CONFIGURATION.md#factory-reset-and-restart).

Other backlog work includes an OpenWeather adapter, runtime location and provider
selection, and Google Calendar integration. Physical commissioning remains open.

## Step 32 physical hardware validation milestone

Hardware has arrived and is awaiting assembly. Use the annotated `step-31-complete` tag at
`af66168f25f783aa5212a663103d5342e1f2d716` for pre-REST physical validation
and runtime resource measurements. The full checklist remains open.

- Verify LED matrix wiring, orientation, signal integrity, level shifting and
  physical RGBW colour order. Measure supply capacity, current limiting,
  voltage drop, grounds and power distribution.
- Verify cold starts and repeated software restarts through the retained
  startup checkpoints. [Restart finding](PROJECT_STATUS.md#step-32-open-software-restart-finding)
- Verify UX-27 on a physical ESP32 in an authorized REST-enabled test build.
  Record serial boot output, reset reason, configuration ETag and raw System
  uptime before and promptly after software restart. Compare post-restart
  uptime with elapsed startup time. Repeat the uptime check across factory
  reset only under separate authorization.
- Verify all physical buttons, debounce, repeat, long presses and wake routing.
- Verify Wi-Fi connectivity and recovery, NTP and weather operation. Verify dual
  OTA slots and update/reboot behaviour where the deployment path is available.
- Calibrate ambient brightness on the physical matrix and verify LD2410C radar
  detection in the installed enclosure.
- Verify native factory reset interruption and recovery, including credential
  clearing and preservation of unrelated storage. Verify physical erasure
  of the Wi-Fi SSID and password record.
- Verify HTTP listener shutdown and single-instance restart after Wi-Fi loss
  and reconnection in a REST-capable build. Interrupt the actual Wi-Fi link
  during Weather HTTPS and verify service recovery.
- For RES-01, record cold-start and runtime free heap, the cumulative minimum,
  largest contiguous free block and stack headroom per task.
  Include the Step 35.5 Wokwi observations of a 492 B cumulative per-region
  low-water-mark sum and a 51,188 B largest free block. Treat these as
  separate from the 89,276 B of current free heap sampled at acceptance.
  Repeat Weather HTTPS retrieval with representative REST requests and configuration
  persistence, and confirm the overlap. Assess the minimum watermark,
  largest-block stability, heap recovery and long-duration resource stability.
  Compare physical cold boots with initialized NVS and LittleFS, fresh-storage
  initialization and software restarts. Measure concurrent location persistence
  and Weather HTTPS before deciding whether to implement OperationScheduler.
  Check for allocation failures, watchdogs and stack exhaustion. Re-measure
  HTTP task stack and heap once authentication and mutation endpoints exist.
  Measure detailed custom-authentication and password derivation timing,
  physical ESP32 performance, peak concurrent resource use and long-term stability.
  [Physical acceptance checklist](HARDWARE.md#step-32-network-storage-and-memory-acceptance)


Physical MAX6675 protocol, conversion timing, wiring and electrical behaviour,
open thermocouple detection, and measurement accuracy remain outstanding.

Physical LD2410C UART communication, radar performance and electrical validation
remain outstanding.
Physical BH1750 operation, alternate-address verification, conversion timing,
I²C timeout and electrical fault recovery remain outstanding. The following
Step 27.4 checks also remain outstanding.

- Native LittleFS and NVS interruption recovery on disposable storage.
- Native credential absence verification.
- Actual electrical power interruption testing.
- Investigation of peak allocations at the minimum free-heap point.
- Complete runtime heap and task stack measurements.
- Long-running stability and heap fragmentation assessment.

## Final development tasks

- Acquisition task liveness diagnosis and recovery remain open. Shared
  measurement expiry is complete.
- Step 33.2 completed coherent configuration snapshots and owner-mediated writes.
  Later REST increments must use those operations and preserve their runtime
  application and persistence rules.

- Minor technical debt. Send the BH1750 power-down command when sensing is disabled.
- Remove the temporary AUX long-press reboot shortcut after persistence validation and
  before final release.

## Weather and indoor display backlog

- Outdoor humidity view.
- Apparent temperature view.
- Wind speed view.
- Weather condition view with weather icons and day/night variants.
- Indoor humidity view after the indoor sensor service is implemented.
- Evaluate shared rendering for the indoor and outdoor humidity views.

Use existing service events wherever possible. These views should require no additional API requests or background tasks.
