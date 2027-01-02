# Development

## Wokwi stale Web asset recovery

If Wokwi serves stale JavaScript, stop the simulation, run
`pio run -e esp32dev_wokwi -t buildfs` from the repository root, restart Wokwi,
then hard-refresh the browser. This recovered stale delivery after the schema 25
decoder fix. Packaging source review identified no invalidation defect.
The cause is unconfirmed and further review is deferred until recurrence or
new evidence.

Use PlatformIO with the Arduino ESP32 framework. The project declares BH1750, ArduinoJson and Adafruit BME280 in [platformio.ini](../platformio.ini). The last recorded builds resolved Espressif32 8.0.0 and Arduino ESP32 3.3.12. The dependency declarations are unpinned, so record what resolves when reproducing a build.

```powershell
pio run -e esp32dev
pio run -e esp32dev_wokwi
```

| Environment | Filesystem input | Notes |
| --- | --- | --- |
| `esp32dev` | `data/` | Physical ESP32 profile, authenticated REST and web administration on station port 80 |
| `esp32dev_wokwi` | `data_wokwi/` | Operational diagnostics and REST on localhost port 8180 by default |

[configure_filesystem.py](../scripts/configure_filesystem.py) combines
the common [web sources](../web) with the selected profile's configuration.
Both profiles verify the same gzip assets against the 64 KiB compressed
cap. Normal builds check the input and image fingerprints; explicit
`buildfs` verifies a fresh candidate. [Wokwi flash preparation](../scripts/prepare_wokwi.py)
stages `boot_app0.bin` and verifies the simulator's flash artifacts.

Launch Wokwi from the project in VS Code after building the simulation environment. [wokwi.toml](../wokwi.toml) points at the Wokwi ELF and [flasher_args.json](../flasher_args.json), which stages the bootloader at `0x1000`, partition table at `0x8000`, OTA initialization at `0xE000`, app at `0x10000` and LittleFS at `0x3D0000`. Both profiles use the same [4 MiB partition layout](HARDWARE.md#flash-layout). Recheck the manifest offsets if the board or partition table changes.

### Notification regression

Run the existing host and Wokwi regression runners from the repository root.

```powershell
python test/run-event-scheduler-host.py
python test/run-telemetry-service-host.py
python test/run-weather-views-host.py
python test/notification-regression.py --scenario TS-11 --serial-port 4000
```

The notification runner supports TS-11 through TS-15 on Wokwi Basic. It uses
RFC2217 serial and REST and automatically restores configuration. Evidence
defaults to `.pio/ar072638-notification-regression`.

TS-11 through TS-13 cover observable subsets through serial and REST. Exact
internal notification latency, application-loop cadence and flash-write
delivery latency remain unverified.

## Production deployment and recovery

### Initial serial installation

1. Confirm the board and wiring using the [Step 32 checklist](HARDWARE.md#step-32-commissioning-order).
   Identify the ESP32 and actual flash capacity using esptool
   `--port <PORT> flash-id`. Record the detected chip and capacity before
   writing. The configured 4 MiB layout needs at least 4 MiB of working flash.
   [Espressif flash identification](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/basic-commands.html#read-spi-flash-id)
2. Use the matching Production Basic firmware and LittleFS from the
   [candidate record](RELEASE_CANDIDATE.md). When building a replacement
   bundle intentionally, clear diagnostic overrides and run
   `pio run -e esp32dev`. The normal build verifies LittleFS from `data/`
   and `web/`. Use `pio run -e esp32dev -t buildfs` if explicit regeneration
   is needed, then record the new artifact hashes.
3. On a fresh board, install the bootloader at `0x1000`, partition table at
   `0x8000`, framework `boot_app0.bin` at `0xE000`, Production firmware at
   `0x10000` and matching Production LittleFS at `0x3D0000`. From source,
   `pio run -e esp32dev -t upload` installs the firmware components and
   `pio run -e esp32dev -t uploadfs` installs LittleFS. To deploy the exact
   existing candidate without invoking a build, use esptool `write-flash`
   with the verified files and offsets above. Verify the selected serial
   port and close any monitor holding it open before writing.
4. Open `pio device monitor -e esp32dev` at 115200 baud. Check startup,
   POST and filesystem diagnostics. With empty Wi-Fi NVS and Wi-Fi enabled,
   follow the matrix provisioning instructions. Use the assigned station IP
   or `matrixclock-xxxx.local` on a trusted intranet. Change the factory
   administrator password on first use. Confirm authenticated web and REST
   access, save a setting, and verify it after a supported restart.

For an exact-candidate initial installation from PowerShell, set the checked
serial port and the PlatformIO package directory for this machine. Run
`flash-id` first and review the result before running `write-flash`.

```powershell
$serialPort = 'COMx'
$pioPackages = "$HOME/.platformio/packages"
$esptool = "$pioPackages/tool-esptool/esptool.exe"
$otaInit = "$pioPackages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
$productionImage = '.pio/build/esp32dev'
& $esptool --port $serialPort flash-id
# On a verified fresh target only:
& $esptool --chip esp32 --port $serialPort write-flash `
  0x1000 "$productionImage/bootloader.bin" 0x8000 "$productionImage/partitions.bin" `
  0xE000 $otaInit 0x10000 "$productionImage/firmware.bin" `
  0x3D0000 "$productionImage/littlefs.bin"
```

### Updates and recovery

For routine updates, preserve NVS and LittleFS. Back up configuration before
maintenance and check partition and schema compatibility. With a confirmed
matching layout and active app slot, use a firmware-only update path.
PlatformIO's serial firmware upload also installs boot components and OTA
initialization and targets `app0`. Confirm that this is the intended boot
state before using it on a previously deployed device. `uploadfs` replaces
the entire LittleFS partition with the build image, including packaged
defaults in place of the device's settings and backup. Reserve it for
initial installation or intentional replacement. Use the
[configuration-preserving workflow](#configuration-preserving-native-deployment)
for routine Web UI asset updates. Keep credentials and backups outside Git.

If a deployment fails, save serial output and check the port, flash capacity,
partition table and image identities before retrying. Re-enter the serial
bootloader if normal startup is unavailable. Restore a compatible known-good
firmware and matching web/filesystem image as needed. Preserve NVS and any
recoverable configuration unless erasure is intentional. Use the supported
[Restart or Factory Reset](CONFIGURATION.md#factory-reset-and-restart) when
the running application is reachable. Restart flushes pending settings and
brightness. Factory Reset intentionally replaces settings and clears the
application Wi-Fi and administrator credentials. Reserve whole-chip erase
for an explicitly chosen recovery that can lose all persistent data.

The layout reserves two OTA slots. Physical OTA update and rollback remain
unverified, so serial is the commissioning and recovery path for this candidate.

### Configuration-preserving native deployment

Build the native LittleFS image before running
[`prepare_native_deployment.ps1`](../scripts/prepare_native_deployment.ps1).
Pass the device serial port as `-Port` and an external backup workspace as
`-OutputRoot` (defaults to the per-user local application data directory
under `MatrixClock\Deployments`). `-Environment` defaults to `esp32dev` and
selects the PlatformIO image and printed firmware upload command.
`-ExpectedSchema` defaults to 24. Specify the actual port explicitly.

1. The script reads the device partition table and checks the `spiffs`
   entry at `0x3D0000` for a size of 131,072 bytes. It saves the raw
   LittleFS backup as `littlefs-backup.bin` in a unique run directory and
   records its SHA-256. Keep that backup outside Git.
2. It extracts the device and build images separately. It checks the schema
   in the device's required `config.json`, optional `config.backup.json`,
   and the build's `config.json`. It starts with the device's files and
   replaces only `app.js.gz`, `index.html.gz`, `provision.html.gz` and
   `styles.css.gz`. Both device configuration files are preserved byte for
   byte when present.
3. It builds `deployment.bin`, checks its size, re-extracts it to compare
   inventory and file hashes, checks the original backup hash, and writes
   `deployment-manifest.json`. Preparation performs no flash writes and
   can leave the ESP32 in bootloader mode until reset.
4. Review the manifest and target. Run the printed firmware upload command
   if a compatible firmware update is needed, then explicitly run the
   printed filesystem upload command to write `deployment.bin` at
   `0x3D0000`. Reset if needed and verify startup, configuration and the Web
   UI. Filesystem deployment leaves NVS credentials untouched.
5. To roll back the filesystem, verify the original backup hash and
   compatible partition layout, then explicitly run the printed filesystem
   rollback command to restore `littlefs-backup.bin` at the same address.
   Restore compatible firmware separately if needed.

Normal preparation and deployment smoke tests passed. Negative paths and
rollback remain unexercised.

### Migrating a physical device to Step 24.1

Back up the device's configuration before migrating. Save the active JSON separately and use
it as the local input for the new LittleFS image if you want to restore those settings. Keep
private device settings and any flash backup outside Git. Use a serial upload so the bootloader,
partition table, OTA initialization and new `app0` image are installed together. An ordinary
application-only OTA update leaves the old table in place.

```powershell
pio run -e esp32dev -t buildfs
pio run -e esp32dev -t upload
pio run -e esp32dev -t uploadfs
```

The old filesystem starts at `0x290000`, which falls inside the new `app1`. Restore
individual files into the new 128 KiB image at `0x3D0000`. The old raw filesystem image
is too large for the new partition. The NVS address and size stay the same. Avoid a whole-chip
erase if the device must retain its credentials. The moved `app1` needs a firmware image
at its new address before it can serve as a rollback target.

For manual Wokwi validation, close any existing simulator tab, build Wokwi Basic and open a
fresh simulator tab. Check that LittleFS mounts, the deployed JSON loads, and startup reports
a filesystem capacity of 131,072 bytes.

## Validation policy

Use the main VS Code workspace for routine development, standard builds and
standard Wokwi acceptance. Reserve isolated workspaces for specifically
justified diagnostic builds, deterministic fixtures and destructive storage or
recovery tests. Keep archived release candidates separate from active outputs
so routine builds continue to use `.pio/build`.

The [engineering guide](../AGENTS.md#strict-token--execution-guardrails)
requires explicit authorization for builds and tests. The default requested
build is `pio run -e esp32dev_wokwi`. Limit authorized host tests and
runtime checks to the requested scope. Reuse accepted results during
finalization.

Any stress loop, including
serializer, storage and credential loops, requires explicit user instruction to execute.
Do not automatically repeat complete regression suites after implementation changes or run
prolonged Wokwi simulations solely for exhaustive validation. Adding a stress test requires
a concrete technical justification and user approval.

Report successful compilation, functional checks actually executed,
outstanding manual validation, and known limitations.

### View presentation checks

Use Wokwi Basic for focused display checks. In a temporary schema 5 configuration,
enable the scrolling sequence entry for at least 10 seconds and set its text to
`1234.,`. Its 28-pixel width allows a one-pixel bounce on the 27-pixel display.
Compare `clip` and `scroll` with bounce selected. Restore the normal configuration
afterward. [Presentation properties](CONFIGURATION.md#content-presentation)

### Brightness feedback checks

Use a temporary Wokwi Basic configuration and a fresh simulator tab. Test both brightness
modes. In manual mode, tap and hold PLUS/MINUS, checking 5-point steps and both 5% and 100%
limits. Automatic mode uses a 20% to 200% grid in 10-point increments. Check that the
overlay shows the correction while the target responds to usable light data.
Release after a hold and check that there is no extra adjustment. At a limit, verify that the overlay still appears.

Check the sun icon and matching spacing in both modes. Verify that short values
are centered and that the full 100% and 200% values scroll into view. Lower overlay scroll speed to verify it stays visible through
the endpoint delay. Let it expire during cycling and during manual navigation, checking
the underlying view and remaining time. Try SELECT short and long presses and SET
while the overlay is active. PLUS and MINUS have no global effect in settings.

Use several rapid adjustments and look for one `[BRIGHTNESS] Configuration saved`
line after five seconds of inactivity. Repeated gestures at the limit should not
produce another save.

To verify persistence, wait for the save line and confirm **Settings → System →
Restart**. Verify that the startup logs reappear and the saved percentage is
restored in the same mode. Restore the normal configuration after testing.

### Settings menu checks

All 23 Step 27.3 and 19 Step 27.3.1 manual Wokwi checks passed. Use the
following checks when changing menu behavior.

Step 27.1 passed manual Wokwi validation. Use this checklist for future changes.

Use Wokwi Basic with schema 9. Open settings by holding SELECT or tapping SET when
brightness feedback is clear. Check that PLUS moves backward and MINUS moves forward,
with wraparound and repeat on a hold. SET enters a submenu. SELECT short press backs
out and restores the parent selection. At the root it exits. SELECT long press exits
from anywhere. In System, select Exit and press SET to verify explicit dismissal.

Enter from both automatic cycling and a manually selected view. Check that the menu
dismisses any brightness overlay, holds the underlying view and timer, and resumes
both when dismissed if the underlying view is still enabled. Hold PLUS or MINUS across a dismissal to check that brightness
does not change until a new gesture. Adjust brightness just before opening settings
and verify that the pending save still completes. Observe a long menu label scrolling
and a short label staying centered. For faster timeout testing, use a temporary
shorter `display.overlays.settings.inactivityTimeoutMs`; confirm navigation extends it and
scrolling alone does not. Restore the normal configuration afterwards.

### Settings editor checks

Use Wokwi Basic with a fresh simulator tab. In **Display**, edit Brightness Mode
and verify the two brightness values remain independent. Change Manual View Timeout
while a manual view is paused by the menu, then verify the new timeout after dismissal.
Confirm an unchanged draft and verify no save occurs. Use SELECT or inactivity to
cancel an unconfirmed draft.

Under **Views**, check that AUTO cycles and is SELECT-selectable, MANUAL is
SELECT-selectable, and OFF is skipped. Change the underlying view to OFF while the
menu is open and verify dismissal selects an automatic replacement when one exists.
Set every available view to MANUAL and verify manual navigation and timeout retain a
view. Restore an AUTO view and check cycling resumes. Try setting the last available
view to OFF. Confirm that an absent view set to AUTO is appended with its default
duration once, and that subsequent mode changes preserve ordering and duration.
Verify draft cancellation with SELECT and inactivity, and verify saved modes after
Restart. Under **Time**, verify the same stationary HH:MM layout and blinking
separator in both formats. Check 00:45 maps to 12:45 and 13:15 maps to 01:15.
Under **System**, check the IP address while connected and disconnected, then use
SELECT to return from the read-only screen.

Check that confirmed edits apply before the five-second persistence deadline.
Confirm a change and select **Restart** before that deadline. The firmware
must save the change before rebooting.

For Factory Reset, use a disposable simulator configuration and synthetic credentials.
Verify the default NO, SELECT cancellation, inactivity cancellation, and that short
SET on YES leaves the confirmation pending. Hold SET on YES and verify one reset,
compiled profile defaults and absent stored credentials after reboot. Production
can run offline until credentials are provisioned. Use isolated regression fixtures
for interrupted resets and injected write failures. Restore the normal firmware and
profile after manual validation.

See the [Step 27.4 review](STEP_27_4_REVIEW.md#focused-follow-up-validation) for scoped queue, reset and resource checks on disposable flash. Reproduce the weather
handoff by confirming an unrelated menu edit during an unresolved lookup, then
check for the location persistence message and verify the edited setting is retained.

### Named colour checks

All eight Step 27.5 manual acceptance tests passed. Use these focused checks
when changing colour parsing or serialization.

Use the normal Wokwi Basic build with the named values in the deployable profile.
Start a fresh simulator tab and verify the existing view, overlay and menu colours.
In a disposable JSON copy, use mixed-case `AqUa` for one colour field and keep an
unnamed hexadecimal colour in another. Rebuild the Wokwi filesystem image and
check startup. After a configuration save, inspect the disposable file for
canonical `cyan` and the unchanged hexadecimal value. Test `white` and `rgbwhite`
on physical RGBW hardware to distinguish the dedicated channel. Restore the normal
profile after manual checks.

### Content-aware view duration checks

All 17 Step 27.6 manual acceptance tests and the separate settings menu
inactivity check passed. Use the following checks when changing duration or
presentation behavior.

In a disposable Wokwi Basic configuration, use oversized scrolling text with
scroll overflow. Set a short sequence duration and manual timeout, and compare
`timed`, `content`, and `extended`. Exercise once, bounce and loop. The last
part of the text should appear before the next view for content-aware policies
unless the safety limit wins. Use short SELECT partway through to check immediate
navigation. Pause at the scroll endpoint with settings, and separately trigger
a brightness overlay mid-scroll. Check that dismissal resumes the presentation
with its remaining visible time. Verify that a manual-only sequence still retains
a view after timeout. Rebuild the filesystem image after changing JSON, start a
fresh simulator tab, and restore the normal profile after the checks.

### Ambient light manual checks

Use a fresh Wokwi Basic tab and watch `[LIGHT]` serial output. The ambient
potentiometer on the right maps GPIO34 (ADC1 channel 6) readings from 0 to 4095
linearly to 0 to 1000 lux. Check both endpoints and the midpoint (about 500 lux).
Leave it stationary for several reports and verify that the readings hold while
the clock and Wi-Fi operate. Changes should be sampled within the normal 500 ms
interval, though the periodic serial report is every five seconds. Move the
adjacent fault switch right to fail reads and left to restore them. With defaults, three consecutive
failed samples make the sensor unavailable. The next recovery probe is due
five seconds after the threshold, then the first valid reading confirms
recovery. For missing-at-startup coverage, set the switch value to `"1"` in a
disposable diagram copy before launching. The clock should keep running and
changing illumination should leave brightness unchanged in manual mode.

Wokwi prints lux, validity, freshness and counters every five seconds.
To validate boot-time disabled behavior, set `sensors.ambientLight.enabled`
to false in a disposable configuration, rebuild the Wokwi filesystem and normal
firmware, then confirm the counters stop advancing. Restore both normal files
afterward. Runtime enable/disable application is checked with focused fixtures.
Use a physical BH1750 for bus timeout, timing and address validation.

### Automatic brightness manual checks

Use Wokwi Basic in a fresh simulator tab. The deployable Wokwi profile starts in
automatic mode on a clean filesystem. Select AUTO in Display settings if needed and
watch the five-second `[BRIGHTNESS]` report. Compare filtered lux, candidate,
target, current and effective brightness. Move the potentiometer between dark and
bright positions. The rise should settle faster than the fall. The endpoints
should settle at internal levels 3 and 255 at 100% correction, subject to power
limiting for effective output.

Move the fault switch right and watch for HOLD followed by FALLBACK. The short
hold may require observing the state transition log. Fallback is 51 at factory
defaults and should ignore PLUS/MINUS corrections. Move the switch left and wait
for the retry and a new valid sample. Tracking should resume from that sample.
Check that PLUS/MINUS changes the target with fresh light, and that the overlay
continues to show the correction. Check that 100% is reachable from both
limits by tapping and holding PLUS or MINUS. At a boundary, confirm the overlay
still appears and the no-op does not schedule a save. Start from a disposable
configuration with a saved 25% correction and check that it stays 25% until
you press PLUS (30%) or MINUS (20%). Switch to MANUAL and change illumination.
Manual output should remain fixed. Switch to AUTO to reuse the fresh filter.
After five seconds without editing, confirm **Settings → System → Restart**
and check that manual brightness and correction persist independently.

### Presence sensor manual checks

Open a fresh Wokwi Basic tab. Confirm normal clock startup and watch
`[PRESENCE]`. The upper switch starts right (present); the lower fault switch
starts left (healthy). Move the upper switch left and confirm valid absence.
Leave it in either healthy position through consecutive five-second serial
reports and verify that timestamps advance while the state stays stable.

Move the lower switch right. Check that valid readings stop, then availability
drops after three missed report windows (about 1.5 seconds by default). Toggle the
upper switch while faulted and confirm neither position creates a valid report.
Move the lower switch left and allow the next retry (every five seconds by
default) to recover the currently selected presence state. Confirm that
buttons and the clock continue operating. Use the checks below to verify
brightness and cycling across presence transitions. Runtime settings and
persistence acceptance follow in Step 30.4. Physical UART communication, radar
performance and electrical validation follow in Step 32.

### Presence-driven display manual checks

All 17 Step 30.2 manual acceptance tests passed. These checks remain available
for reproducing the key display and recovery scenarios.

Use a fresh Wokwi Basic tab with a disposable filesystem. The shipped profile
uses DIMMED after 30 seconds of absence. An existing saved schema 13 file may
still use 300 seconds. Keep illumination steady and use `[PRESENCE-DISPLAY]`
and `[POWER]` to compare unrestricted and restricted brightness.

1. Start present and healthy. Move to absent and hold that position for 30
   seconds. Verify brightness reduces to 10% of normal, with clock, scrolling
   and view cycling still operating. Return to present and verify immediate
   restoration.
2. Repeat in a disposable configuration with `inactiveMode: "off"`. Confirm
   the matrix goes black and remains black. On return to present, verify the
   same view and scroll position resume. Check a manual selection and a view
   using content-aware duration.
3. While inactive, open settings and show a brightness overlay in separate
   trials. Verify both use normal brightness and the inactivity restriction
   returns after a fresh inactivity period when the last overlay ends. If the
   display is OFF, use a wake-only press before opening either overlay.
4. While inactive, inject a sensor fault. A brief invalid report can hold the
   restriction while fresh. Unavailable or stale reports restore normal output.
   Recover with the presence switch absent and verify a new inactivity period.
5. Verify the stored manual percentage and automatic correction survive the
   presence transitions. Restore the original Wokwi profile after the checks.

### Schema 14 presentation manual checks

All 16 Step 30.2.1 manual acceptance tests passed. Use the following procedure
to reproduce the migration and presentation checks.

Use a fresh Wokwi Basic tab with a disposable filesystem. Boot once with a
schema 13 configuration containing distinct view colours, scroll settings, a
custom brightness overlay duration and a custom settings editing colour. Confirm
migration saves schema 14 with nested appearance under every view and both
overlays. Compare the remaining settings, including sequence and presence
timeout, to the starting file. Reboot and verify the same settings load.

Compare view cycling and manual selection, scrolling of oversized content,
brightness feedback and settings editing. Check that settings take priority
over the brightness overlay and that dismissing either resumes the underlying
view. Verify DIMMED and OFF still follow the existing presence policy.

### Button wake-up manual checks

All 25 Step 30.3 manual Wokwi acceptance tests passed. The procedure below
reproduces key wake-up and interaction override scenarios.

Use Wokwi Basic with a fresh tab and a disposable filesystem. Keep the radar
healthy and set the presence switch to absent.

1. In DIMMED mode, wait for dimming and tap SELECT. Confirm normal brightness
   returns and the view advances once. Repeat with PLUS or MINUS and check the
   normal adjustment and overlay. Verify that continued absence waits for a
   fresh full interval.
2. Set `sensors.presence.inactiveMode` to `off` in the disposable profile and
   let the matrix blank. Repeat the wake test separately with SELECT, PLUS,
   MINUS, SET and AUX. Check wake on press and no actions from repeats, long
   presses or release. Hold AUX to check that the wake gesture does not reboot.
   A new independent gesture should act normally.
3. Hold a wake-only PLUS or MINUS and press another button after wake. Check that
   the held button stays suppressed and the other button works. Confirm the view
   and scroll position resume when the display wakes.
4. Open settings or a brightness overlay during absence. Keep settings open
   across the inactivity deadline and exercise a brightness-to-settings
   handoff. Confirm normal brightness throughout and a fresh inactivity period
   after the last override ends. Inject a radar fault and verify fail-open
   operation and a fresh interval when valid absence returns.

### Sensor configuration manual checks

All 36 Step 30.4 manual acceptance tests passed, including runtime sensor
configuration and persistence through the physical menu.

Use Wokwi Basic in a fresh tab. Open Settings ? Sensors and verify Presence
and Ambient Light retain their order, followed by Temperature.

1. Open Presence. Check 30-second timeout steps, DIMMED/OFF and five-point dim
   brightness steps. Cancel a draft and confirm an unchanged draft. Verify no
   save is requested in either case.
2. Disable Presence and confirm the other three items hide. Re-enable it and
   check the saved values return. Switch to OFF and confirm Dim Brightness
   hides, then switch back and check its value is preserved. Check the menu
   stays at normal brightness during absence. Close it and verify a fresh
   inactivity interval with the confirmed policy.
3. Open Ambient Light ? Light Level. Set the potentiometer to zero and another
   position and verify raw lux updates. Leave the knob steady and check the
   text continues its scroll. Introduce a fault and confirm status replaces the
   lux reading. Recover, disable the sensor and verify the screen remains
   accessible and shows OFF. Re-enable and verify lux and automatic brightness
   recover without a mode change.
4. After the deferred save, reboot and verify confirmed sensor values persist.
   Repeat with a cancelled edit to verify the prior value survives.

## Diagnostics

The embedded Basic, Extended and Full diagnostic test framework was removed
in Step 39.4. Independent host tests remain available.

Standard application execution is unconditional. PowerOnSelfTest runs at
startup. Serial operational health reporting, `/api/v1/diagnostics`, heap
and task stack monitoring, and `ConfigurationHeapDiagnostics` remain
available. Wokwi forwards REST through `localhost:8180`. Production starts
authenticated REST when the station connects.

`MATRIX_STARTUP_HEAP_TRACE` is Wokwi-only. It and
`MATRIX_OPERATION_HEAP_TRACE` are disabled by default. Independent host
tests remain available under the [validation policy](#validation-policy).

### Wokwi runtime checks

The diagram uses standalone labels and five buttons: Select blue, Plus
green, Minus red, Set yellow and AUX orange. The ambient light and indoor
temperature columns contain level potentiometers and fault switches. The
radar column contains presence and radar fault switches.

After rebuilding firmware for an authorized check, close the simulator tab
and launch **Wokwi: Start Simulator** in VS Code. A reset in an existing tab
can continue running the previously loaded firmware.

For targeted checks, capture the relevant startup or runtime evidence. Useful startup
evidence includes POST, the configuration profile and revision, `[HEALTH]`, and the configured
display sequence.

### Firmware identity

The root `VERSION` file is the single version source and currently contains
`step-39.4`. Both firmware profiles run `scripts/firmware_version.py` before
building. It validates the token and sets the quoted
`MATRIX_FIRMWARE_VERSION` compiler definition. Changing the token changes
the compiler command for the next build. Firmware reports it with the
existing build date and time suffix using compile-time literals and no
runtime filesystem access. Step 39.4 also updated the five-pixel-wide 5×7
percentage glyph.

## Weather validation

Use these checks when relevant to the change. Leave prolonged outage and recovery checks
for manual validation when a targeted Basic run is sufficient.

Normal production and Wokwi boots use NTP. For a simulated-time development build, set
`$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D MATRIX_CLOCK_SIMULATED_TIME=1'` in the build shell and clear
the override afterward. Weather waits for actual NTP synchronization even in a development build.

Use the Basic Wokwi image with a disposable filesystem. For the unresolved Zurich fixture,
watch for POST, Wi-Fi, NTP, the successful exact postcode lookup, the location commit and the
first weather observation. Verify that the Outdoor temperature view changes from `--°` to the
rounded temperature and that display FPS remains near its normal rate. Compare reported heap
and WeatherService stack headroom after the first HTTPS request. To validate a subsequent boot,
reset the ESP32 without reloading the original filesystem image or export and reload the
mutated flash. If your runner reloads the bundled filesystem, use a manually resolved JSON
fixture to validate the already-resolved path separately. That exercise gives no evidence of
flash persistence across boots.

To exercise loss and recovery, use a disposable image with `updateIntervalMs` set to 300000
and `staleTimeoutMs` set to 360000. After the first observation, disconnect the simulator
network and verify that the last value stays visible until it expires, then changes to
`--°`. Reconnect and verify that a fresh observation restores the temperature. A separate
boot with `services.weather.enabled` set to false should stay at `--°` and start no weather task.

The [geocoding API](https://open-meteo.com/en/docs/geocoding-api) supplies candidate locations
and postcode associations. The [forecast API](https://open-meteo.com/en/docs) supplies the
current observation.

The firmware validates both Open-Meteo hosts using Arduino NetworkClientSecure and HTTPClient
with [ISRG Roots X1, YE and YR](https://letsencrypt.org/certificates/). The response body limit
is 16 KiB. The configured timeout bounds connection, response reads and the production TLS
handshake. Wokwi allows 60 seconds for the handshake because the emulated CPU takes longer
to verify P-384 signatures. A trust-chain change requires reviewing the deployed CA bundle.
Public geocoding and weather data are provided by [Open-Meteo](https://open-meteo.com/),
with geocoding data based on [GeoNames](https://www.geonames.org/). Attribute data under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) and use the free endpoints under
the [non-commercial API terms](https://open-meteo.com/en/terms). Review applicable limits
before deploying multiple devices behind one public IP.

## Indoor temperature manual checks

Step 31.2 used the now-removed Extended diagnostics
`Indoor temperature delivery and rendering` and
`Indoor temperature scroll continuity`. They compared rendered framebuffers.
The scrolling fixture uses a four-digit Fahrenheit reading because the
simulated 0?50 ?C range fits the normal indoor layout. Both focused host
regressions passed. Separately, all five Step 31.2 manual Wokwi acceptance
tests passed.

Step 31.1 passed all 11 manual Wokwi acceptance tests. The separate host results
and build sizes are recorded in [project status](PROJECT_STATUS.md#step-311-indoor-temperature-acquisition).

Use the normal Wokwi Basic firmware in a fresh simulator tab. Watch
`[INDOOR]` serial readings and select the indoor temperature view.

1. With the fault switch left, move the temperature potentiometer to minimum,
   midpoint and maximum. Expect 0, approximately 25 and 50 ?C in the trace.
   The existing view rounds for display. Hold the knob steady through multiple samples.
2. Move the fault switch right. The next sample invalidates the display (`--?`).
   After three consecutive failed samples, expect an unavailable message. Verify
   that the clock and other services continue operating.
3. Move the switch left. Allow the default five-second retry interval and
   conversion time. Confirm the recovery trace and fresh displayed reading.
4. To check configured disablement and re-enablement, use a disposable Wokwi
   config and filesystem image with `sensors.temperature.enabled` set to false,
   then restore true. Confirm the indoor view starts unavailable with acquisition
   disabled and resumes acquisition with it enabled. Restore the stock image
   after testing.

## Temperature settings manual checks

All 26 Step 31.3 manual acceptance tests passed in Wokwi. The focused host
checks and compile-only diagnostics are recorded separately in [project status](PROJECT_STATUS.md#step-313-temperature-sensor-menu-and-formatting-preferences).

Start a fresh Wokwi tab with Basic firmware. Open settings and confirm the root
order is Display, Views, Format, Sensors, System.

1. In Format, select 12-hour and 24-hour Time Format options and confirm the
   clock remains numeric. Cancel a draft and verify the displayed format stays.
2. In Format, confirm Fahrenheit and verify both temperature views apply it
   without waiting for a new sample. Check that Celsius restores the defaults.
3. In Sensors ? Temperature, inspect the live value, including the
   potentiometer at zero. Observe the unit, fractional precision and continuous
   scrolling while the formatted reading stays the same.
4. Switch the simulated thermocouple fault on and then off. Verify the status
   changes and that recovery updates the screen. Toggle Enabled off and back on.
   The read-only item remains accessible and reports OFF while disabled.
5. Confirm settings, allow deferred persistence to complete, and restart.
   Verify the selected unit and enabled setting survive. Check that active
   settings still override presence dimming and blanking.

## Presence transition manual checks

All 15 Step 31.4.2 manual Wokwi acceptance tests passed. The focused host
checks and compile-only Extended results are recorded separately in
[project status](PROJECT_STATUS.md#step-3142-coalesced-presence-transitions).

Use Wokwi Basic and open a fresh simulator tab. Set presence to absent and allow
the configured interval to expire. Verify DIMMED, then hold the switch at
present until a report appears in the serial trace and return it to absent.
Confirm normal brightness returns and the full new interval
elapses before dimming. Repeat in OFF mode. After returning to absence, press
SELECT and confirm it advances the view. Compare with SELECT after uninterrupted
OFF, which should wake without advancing. Dismiss an interaction overlay during
absence and check that a fresh inactivity interval follows dismissal.

The host regression deterministically puts present and absent snapshots into the
same pending queue slot. Manual switching exercises integration and may deliver the
two reports separately. Restore the agreed test profile settings when finished.

## Shared measurement freshness manual checks

All 20 Step 31.4.3 manual Wokwi acceptance tests passed. Focused host results
and compile-only Extended results are recorded separately in
[project status](PROJECT_STATUS.md#step-3143-shared-measurement-freshness).

Use Wokwi Basic in a fresh simulator tab. Verify that indoor and outdoor values
render normally with their selected unit. Use the indoor fault switch and
enablement setting to check the unavailable display, live status and recovery.
Use the ambient fault switch to verify brightness fallback and the presence
fault switch to verify fail-open output. Repeat relevant checks during a
settings interaction and with presence blanking enabled. Existing switches
exercise acquisition failure. The focused host regression tests publication
silence directly without adding a task-stall control to the firmware.

## Loop completion manual checks

All 18 Step 31.4.4 manual Wokwi acceptance tests passed. The focused host
results and compile-only Extended build are recorded separately in
[project status](PROJECT_STATUS.md#step-3144-loop-scrolling-completion).

Start a fresh Wokwi Basic session. Configure scrolling text wider than the
matrix with Loop mode, a visible gap and Content duration. Verify that the
sequence advances after one full repetition, including the gap, and after
the minimum duration has elapsed. Try sparse frames with a high scroll speed
and a finite maximum duration. The maximum still caps the content wait.
Repeat with Extended duration and verify that the configured base duration
also applies. Suspend mid-scroll in settings, with a brightness overlay, and
in presence OFF, then verify continuation. In DIMMED, verify that scrolling
and completion continue. Compare Once and Bounce after the end delay.
Once can advance at the far end. Bounce must return to its starting position
and remain there for the configured start delay before completion. With a
longer sequence duration, check that continuous Bounce uses one dwell at
each return. Repeat with zero delays and with a maximum that cuts the dwell short.
Switch to Timed and verify the sequence can interrupt either scroll mode, and
confirm manual navigation still overrides the duration policy.

The Step 37.4 correction replaced the earlier column-coverage completion
criterion with a timed full repetition. The updated host fixture checks
both duration branches and sparse frames. Restore the normal profile afterwards.

## Configuration owner manual regression checks

All 15 Step 33.2 manual Wokwi acceptance tests passed. The focused host checks
and recorded builds are listed separately in [project status](PROJECT_STATUS.md#step-332-configuration-ownership).

Use the normal Basic build in a fresh Wokwi simulator tab. Confirm a physical
menu edit, cancel a second draft, change manual brightness and wait for the
deferred save. Reboot through the existing Restart action and verify confirmed
values persist. Check sensor enablement, format settings and navigation after
the reboot. On disposable Wokwi storage, verify Factory Reset restores the
profile and normal startup. The configuration mailbox has no HTTP caller in
this increment. Use the focused host regressions for its ordering and timeout
states. Native LittleFS and NVS interruption tests remain deferred.

## Wokwi read-only HTTP manual checks

Use Wokwi for VS Code with its bundled Private IoT Gateway. The project
already uses the Wokwi Wi-Fi profile and full Flash manifest. The public
gateway cannot forward inbound connections. The checked-in localhost forward needs a
working VS Code gateway and license. If the port is unreachable, verify the
gateway and port availability before treating it as an endpoint failure.
[Wokwi VS Code networking](https://docs.wokwi.com/vscode/project-config#iot-gateway-esp32-wifi)

1. Stop Wokwi and close its tab. In a PowerShell terminal at the repository root,
   build Wokwi Basic.

   ```powershell
   Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS -ErrorAction SilentlyContinue
   pio run -e esp32dev_wokwi
   ```

2. Run **Wokwi: Start Simulator** and keep its tab visible.
   Wait for `[REST-DEV]` to report port 80, then run the commands below.

   ```powershell
   $matrixApi = 'http://localhost:8180/api/v1'
   $matrixUser = 'admin:admin'
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/system"
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/config"
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/display"
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/sensors"
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/diagnostics"
   curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/missing"
   curl.exe --max-time 10 -i --user $matrixUser -X POST "$matrixApi/config"
   ```

   Expect JSON and 200 on the five reads once startup completes, 404 for the
   unknown path and 405 with Allow GET, PATCH for POST. Repeat the config read before
   and after a menu edit. Check that the ETag changes on acceptance and that
   persistence goes from pending to saved. Test valid zero, fault and recovery
   using the sensor controls, and check settings, overlay and presence state.
   If gateway disconnection is available, verify the listener stops and
   starts again without duplicate instances.

3. Stop Wokwi and close its tab after validation. Keep the authenticated
   development listener on localhost and off untrusted networks.

### Wokwi HTTP persistence and heap checks

Leave the Wokwi gateway available for outbound Wi-Fi, NTP and HTTPS.
Start with the unresolved location in the Wokwi LittleFS profile. Stop
Wokwi and close its tab, then build Wokwi Basic.

```powershell
Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS -ErrorAction SilentlyContinue
pio run -e esp32dev_wokwi
```

1. Open a fresh **Wokwi: Start Simulator** tab without sending HTTP requests.
   Capture the `[REST-DEV]` heap lines before and after listener startup and
   confirm the port 80 startup line appears.
2. Wait for NTP, `[LOCATION] Resolved location persisted` and the first weather
   observation. Confirm the outdoor temperature view shows the observation.
   Capture the `[LOCATION] Persistence heap` line and the weather heap line.
   The listener and persistence samples report free internal byte-addressable
   heap, its per-region low-water-mark sum, and the largest free block.
3. Confirm a setting such as the temperature unit in the physical settings menu.
   Let the menu close and wait for `[SETTINGS] Configuration saved`. Restart
   through the device's **Restart** action in the same simulation. Verify that
   the new setting persists, the saved location is reused, and weather resumes.
4. Watch for `[CONFIG] Allocation failed` and location-save retries throughout.
   If a failure occurs, capture the stage, requested bytes, and all three
   heap values with the surrounding weather and configuration messages.
5. Stop and close Wokwi.

Use the separate inbound HTTP checklist only when validating forwarding and
endpoints. The persistence check requires no incoming traffic.

### Heap diagnostic semantics

Listener startup, location persistence, failure logs, and REST diagnostics
sample regions with both `MALLOC_CAP_INTERNAL` and `MALLOC_CAP_8BIT`.
The first-weather observation uses Arduino `ESP.getFreeHeap()` and
`ESP.getMinFreeHeap()`. The installed Arduino core passes only
`MALLOC_CAP_INTERNAL`, which can include internal regions that lack
8-bit access. The weather value of 50,364 B is therefore from a different
pool than the persistence value of 17,132 B.

ESP-IDF sums individual matching heap-region low-water marks, which can
have occurred at different times. This sum is distinct from the lowest
simultaneous total free heap. The largest-block value is an instantaneous
allocation limit for the selected capabilities. Application code never
starts local minimum monitoring and the HTTP build links neither of its
start/stop functions. A fixed set of regions within one boot should have a
non-increasing low-water-mark sum. Persistence and REST use the same mask,
so the later REST reading of 17,212 B cannot be explained by capability
selection or local monitoring. The supplied captures do not establish
whether those two readings came from the same uninterrupted boot.
Use serial and REST samples from a single uninterrupted boot for a direct
comparison. The review found no diagnostic code defect to correct.

### Manual Wokwi authentication checks

The default-credential checklist passed in Step 33.4.1. Custom-password
manual acceptance carries forward to Step 33.4.2.
[Results and outstanding diagnostics](PROJECT_STATUS.md#step-3341-manual-acceptance-and-diagnostics)

Close any running simulator and build Wokwi Basic.

```powershell
Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS -ErrorAction SilentlyContinue
pio run -e esp32dev_wokwi
```

Start Wokwi normally. Wait for the port 80 startup line. No credentials are written
on startup. On a clean profile, the first request should return 401 and the
second should return 200.

```powershell
$matrixApi = 'http://localhost:8180/api/v1'
$matrixUser = 'admin:admin'
curl.exe -i "$matrixApi/config"
curl.exe -i --user $matrixUser "$matrixApi/config"
curl.exe -i -H 'Authorization: Bearer disposable' "$matrixApi/config"
curl.exe -i -H 'Authorization: Basic !bad' "$matrixApi/config"
curl.exe -i "$matrixApi/missing"
curl.exe -i "$matrixApi/config" # Cooldown probe, expect 429
Start-Sleep -Seconds 2
curl.exe -i --user 'guest:admin' "$matrixApi/config"
curl.exe -i --user 'admin:wrong' "$matrixApi/config"
curl.exe -i -H 'Authorization: Basic YWRtaW4=' "$matrixApi/config"
Start-Sleep -Seconds 2
curl.exe -i -H ('Authorization: Basic ' + ('A' * 100)) "$matrixApi/config"
foreach ($route in 'system','config','display','sensors','diagnostics') {
    curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/$route"
}
curl.exe -i --user $matrixUser "$matrixApi/missing"
curl.exe -i --user $matrixUser -X POST "$matrixApi/config"
1..5 | ForEach-Object {
    curl.exe -sS -o NUL -w "%{http_code} %{time_total}s`n" --user $matrixUser "$matrixApi/config"
    curl.exe -sS -o NUL -w "%{http_code} %{time_total}s`n" --user 'admin:wrong' "$matrixApi/config"
}
curl.exe -sS --user $matrixUser "$matrixApi/diagnostics"
```

Verify 401 with a Basic challenge, 429 with `Retry-After` during cooldown,
and authenticated 404/405 for the last two route probes. Confirm a setting
and probe configuration before and after the deferred save, after the device's
**Restart** action, and after **Factory Reset**.

```powershell
curl.exe --max-time 10 -i --user $matrixUser "$matrixApi/config"
```

Expect pending to become saved at the same ETag. After Restart the same
credentials and saved setting should survive with a new boot-scoped ETag.
After Factory Reset, `admin:admin` must return 200. When the password-change API is available, first verify the custom password succeeds and the default
fails. After reset, confirm the custom password fails and the default succeeds.
See the Step 33.4.2 checks below for the password change endpoint.

Capture default verification time separately from custom verification time
where a diagnostic fixture can set a custom record. Record serial handler
time, stack headroom,
curl wall time, and diagnostics free heap, per-region minimum and largest
block before and after repeated requests. Check that configuration, diagnostics
and serial output contain no Authorization value, password, salt, or verifier.
Check for watchdog resets and
capture timing during weather retrieval and persistence. The native SDK parser may reject over-limit
wire headers before a structured API response. Stop Wokwi after validation.

### Manual Wokwi mutation checks

The final salted SHA-256 implementation passed 38 functional assertions
with zero failures. Groups A–C were repeated on that firmware. E1 passed,
and E2 internal authentication and derivation timings were not measured.
Step 32 owns the deferred measurements. See the
[final acceptance record](PROJECT_STATUS.md#step-3342-final-acceptance).

If the simulator has a version 1 PBKDF2 credential, start the new firmware
and open **Settings > System > Factory Reset** on the simulated clock.
Select **Yes** and hold **SET** to confirm. This
resets stored settings and erases stored Wi-Fi and administrator credentials.
Wait for reboot and REST startup, then verify `admin:admin` returns 200
for GET `/api/v1/config` before repeating Group D. The obsolete credential
fails closed, so use the physical menu to recover.

Build and start Wokwi Basic using the read-only checks above.

```powershell
$api = 'http://localhost:8180/api/v1'
$auth = 'admin:admin'
$headers = Join-Path ([IO.Path]::GetTempPath()) 'matrix-config-headers.txt'
$requestHeaders = Join-Path ([IO.Path]::GetTempPath()) 'matrix-patch-headers.txt'
function Get-MatrixTag {
  curl.exe -fsS --max-time 15 --user $auth -D $headers -o NUL "$api/config"
  if ($LASTEXITCODE) { throw 'GET /config failed' }
  $line = Select-String -LiteralPath $headers -Pattern '^ETag:\s*(.+)$'
  if (!$line) { throw 'No ETag returned' }
  $line.Matches[0].Groups[1].Value.Trim()
}
function Send-MatrixPatch([string]$body, [string]$tag) {
  "If-Match: $tag" | Set-Content -LiteralPath $requestHeaders -Encoding ascii
  $body | curl.exe --max-time 15 -si --user $auth -X PATCH "$api/config" `
    -H 'Content-Type: application/merge-patch+json' -H "@$requestHeaders" --data-binary '@-'
}
```

**A. PATCH, ETag and persistence**

```powershell
$originalTag = Get-MatrixTag
Send-MatrixPatch '{"display":{"temperatureUnit":"fahrenheit","views":{"time":{"blinkColon":false}}}}' $originalTag
$acceptedTag = Get-MatrixTag
Send-MatrixPatch '{}' $acceptedTag
Start-Sleep -Seconds 6
curl.exe -si --user $auth "$api/config"
```

Check 200, one revision increment for the effective change, no increment
for the empty patch, and saved with the same ETag after deferred persistence.
If the profile already has both values, first choose a different value.

**B. Invalid patches and atomic rejection**

```powershell
Send-MatrixPatch '{"display":{"temperatureUnit":"celsius","manualViewTimeoutMs":0}}' $acceptedTag
Send-MatrixPatch '{"display":{"temperatureUnit":null}}' $acceptedTag
Send-MatrixPatch '{"schemaVersion":16}' $acceptedTag
Send-MatrixPatch '{"display":' $acceptedTag
Send-MatrixPatch '{}' $originalTag
'{}' | curl.exe -si --user $auth -X PATCH "$api/config" -H 'Content-Type: application/json' --data-binary '@-'
'{}' | curl.exe -si --user $auth -X PATCH "$api/config" -H 'Content-Type: application/merge-patch+json' --data-binary '@-'
Send-MatrixPatch (' ' * 4096 + '{}') $acceptedTag
'{}' | curl.exe -si -X PATCH "$api/config" -H 'Content-Type: application/merge-patch+json' --data-binary '@-'
Get-MatrixTag
```

Expect 422, 422, 422, 400, 412, 415, 428, 413 and 401 respectively.
Check the configuration and accepted ETag remain unchanged.

**C. Runtime and menu interaction**

```powershell
Send-MatrixPatch '{"services":{"dateTime":{"ntpServers":["pool.ntp.org","time.nist.gov","time.google.com"]}}}' (Get-MatrixTag)
$beforeMenu = Get-MatrixTag
```

Verify all three entries replace the original array and restart-required is
true for a change. Verify live temperature format and colon behavior when
their views are visible. Confirm a different physical menu setting and send
`Send-MatrixPatch '{}' $beforeMenu`. Expect 412 and verify the menu update.

**D. Password change and custom authentication**

```powershell
$passwordTag = Get-MatrixTag
'{"newPassword":""}' | curl.exe --max-time 15 -si --user $auth -X POST "$api/system/password" -H 'Content-Type: application/json' --data-binary '@-'
'{"newPassword":"Wokwi test:Pass!"}' | curl.exe --max-time 15 -si --user $auth -X POST "$api/system/password" -H 'Content-Type: application/json' --data-binary '@-'
curl.exe --max-time 15 -si --user $auth "$api/system"
$auth = 'admin:Wokwi test:Pass!'
curl.exe --max-time 15 -si --user $auth "$api/system"
(Get-MatrixTag) -eq $passwordTag
```

Expect 422, 204 with no response body, 401, then 200. Confirm the ETag did
not change. If a claimed request times out, allow it to finish and test
authentication before attempting another change.

**E. Timing and resources**

```powershell
1..5 | ForEach-Object {
  curl.exe --max-time 15 -sS -o NUL -w "%{http_code} %{time_total}s`n" --user $auth "$api/config"
}
curl.exe --max-time 15 -sS --user $auth "$api/diagnostics"
```

Capture default-auth timings before changing the password and compare with
custom-auth timing, password-update and PATCH owner timing. Record free heap,
minimum heap, largest block and both owner and HTTP stack high-water marks.
Check for resets, timeouts and unusual weather/persistence overlap.
For E2, retain the serial lines for internal custom verification and
password derivation. Curl durations include more than the firmware's
authentication work. Compare heap figures only within comparable boots and
background service phases when benchmarking.

**F. Restart and factory reset**

After menu Restart, verify the correct custom credentials and prior settings
still work. Send `Send-MatrixPatch '{}' $passwordTag` to confirm a pre-boot
ETag is rejected. After menu Factory Reset, verify custom authentication
fails, then set `$auth = 'admin:admin'` and check GET and the default
configuration. Close the simulator. Delete the temporary
header files with `Remove-Item -LiteralPath $headers,$requestHeaders`.

#### Focused nested PATCH and rejection retest

Run the PATCH helper above with the current ETag for each request.
On the original Wokwi profile, run the multi-branch no-op first.

```powershell
Send-MatrixPatch '{"display":{"brightness":{"mode":"automatic","manualPercent":100},"views":{"scrolling":{"text":"MATRIX CLOCK","appearance":{"foregroundColor":"lime"}}}},"services":{"dateTime":{"ntpServers":["ch.pool.ntp.org","pool.ntp.org","time.google.com"]}}}' (Get-MatrixTag)
Send-MatrixPatch '{"display":{"brightness":{"mode":"manual","manualPercent":40}}}' (Get-MatrixTag)
Send-MatrixPatch '{"display":{"brightness":{"manualPercent":80}}}' (Get-MatrixTag)
Send-MatrixPatch '{"display":{"views":{"scrolling":{"text":"REST API TEST","appearance":{"foregroundColor":"red"}}}}}' (Get-MatrixTag)
Send-MatrixPatch '{"services":{"dateTime":{"ntpServers":["pool.ntp.org","time.google.com"]}}}' (Get-MatrixTag)
```

Expect 200 each time. Check the first revision stays unchanged, manual
brightness updates on the display, and the second manual patch preserves
manual mode. Check that scrolling content and exactly two NTP servers are
stored, with the third NTP slot empty. Scrolling changes take effect after
restart. Confirm saved status carries the same ETag.

From the same session, retry the two reported transport cases. Capture
the HTTP status, complete JSON and curl exit code.

```powershell
'{"display":{"temperatureUnit":"fahrenheit"}}' | curl.exe -si --user $auth -X PATCH "$api/config" -H 'Content-Type: application/json' --data-binary '@-'
$LASTEXITCODE
Send-MatrixPatch (' ' * 5044 + '{}') (Get-MatrixTag)
$LASTEXITCODE
```

Expect 415 and 413. Do not interpret complete error delivery here as a
guarantee for larger, incomplete or slow uploads.

#### Step 33.4.2 heap acceptance

Run the existing PowerShell acceptance suite against Wokwi Basic
without changing its polling cadence. Capture the storage JSON
and HTTP encoded heap samples, deferred save result, revision and
weather status in the same run. Compare the largest internal
byte-addressable block with allocation sizes. Keep the Arduino weather
heap figures separate because they use a broader capability mask.

### Manual Wokwi runtime command checks

Final Step 33.4.3 acceptance passed Groups A–D and G–I. The PowerShell
results cover navigation, restart and reset. The retained serial log
covers only the final A–C regression. See the
[final acceptance record](PROJECT_STATUS.md#step-3343-final-acceptance).
Measure peak concurrent memory use in Step 33.5 before adding the embedded
web interface. Physical ESP32 timing, resources, interrupted-operation
recovery and long-term stability remain under Step 32.

Build and start [Wokwi Basic](#wokwi-read-only-http-manual-checks).
Groups A–F and the `All` invocation retain
their existing scope. Run G, H and I individually. Use a disposable
simulator instance. If needed, use Group D to create a disposable custom
administrator password before H and I.

```powershell
$current = [pscredential]::new('admin', (Read-Host 'Active disposable password' -AsSecureString))
.\Test-MatrixClock.ps1 -Group G -Credential $current
.\Test-MatrixClock.ps1 -Group H -Credential $current
.\Test-MatrixClock.ps1 -Group I -Credential $current
```

- G expects authentication and unsupported-action errors, a 200 with
  the resulting manual view and unchanged configuration and ETag, and
  409 while the settings modal is open. With an awake display and at
  least two eligible views, confirm the manual view times out normally.
  Check separately that a brightness overlay or presence blanking
  blocks navigation without dismissing the overlay or waking the display.
- H expects 202 before the listener disconnects. A pending display
  setting and the active administrator credential must survive on a
  new boot. The script restores the changed setting.
- I requires an explicit `YES` before the destructive POST. It expects
  202 before disconnect, then a new boot, saved Wokwi defaults, rejection
  of the old password, and access with `admin:admin`. Stored Wi-Fi
  credentials are cleared by the same reset path as the physical menu.

Use serial output to confirm the sequence across restart or reset.
If a response is lost, inspect the boot and authentication state
before retrying. Direct reliance on the transport-send result cannot
prove the client received it. Keep physical ESP32 transport and storage
fault validation under Step 32. Use standard Wokwi firmware with REST enabled.

### Step 33.5 focused integration checks

The final manual run demonstrated overlap and verified settled recovery.
The original automated J-stable timeout remains recorded. See the
[acceptance results and measurements](PROJECT_STATUS.md#step-335-final-acceptance).

**Group J — Startup, REST and persistence**

Start the already-built Wokwi Basic firmware on a disposable instance
and keep the simulator tab visible. Wait for the current REST listener
to start and begin capturing serial output. Run Group J at the repository
root using the checked-in localhost forward.

```powershell
.\Test-MatrixClock.ps1 -Group J -TimeoutSeconds 30 -SaveTimeoutSeconds 60
```

If the disposable instance has a custom password, pass its active
credential with `-Credential (Get-Credential -UserName admin -Message 'Active disposable password')`.
If you already have a live serial capture file, optionally add
`-SerialLogPath C:\path\to\wokwi-serial.log`. Otherwise retain the Wokwi
serial output from the reset through the settled sample and correlate it
with the script's UTC-stamped requests. For a timestamped local
PowerShell record, start a transcript before running Group J and stop it
afterwards.

Type `YES` only when ready to erase settings and stored Wi-Fi and
administrator credentials on the disposable target. The script sends the
factory reset once, switches to default credentials and polls for a new
boot. Only response-free connection errors and a complete
`503 unavailable` with `Server is stopping` are tolerated during that
reboot probe. It does not wait for weather before starting authenticated
configuration and diagnostics reads. It toggles clock-colon blinking,
polls configuration through deferred persistence, restores the original
setting and verifies the second save. The later sample requires saved
location coordinates and a valid weather observation. A location-only
revision during polling is expected. HTTP errors, incomplete responses,
stale PATCH preconditions and reported save failures stop the test.
Check current device state before repeating a failed mutation or reset.

Compare the startup, pending-save and settled samples for free heap,
minimum heap, largest block and available task stack headroom in the same
run. Match HTTP activity to the serial markers for location resolution and
persistence, weather retrieval and the first observation. The startup
sample can arrive after some background work ends. Report overlap only for
activities that can be correlated in the same boot. The script leaves
overlap as `NOT MEASURED` pending that review and applies no resource
acceptance threshold.

**Group K — Wi-Fi reconnect deferred**

The existing VS Code simulation uses the built-in Wokwi-GUEST access point
and a localhost gateway forward. The documented controls do not expose a
runtime switch for that access point. Stopping the simulation reboots the
ESP32, and losing the host forward would alone establish only a gateway or
transport interruption. No standalone Group K was added. Verify same-boot
Wi-Fi loss, one listener stop and restart, authenticated reads, ETag
continuity and resource recovery on physical hardware in Step 32.
[Wokwi VS Code gateway](https://docs.wokwi.com/vscode/project-config#iot-gateway-esp32-wifi)
· [Custom access-point reference](https://docs.wokwi.com/parts/wokwi-wifi-ap)

### Step 34.2 manual web shell acceptance

Manual acceptance is complete. Software restart was accepted on retest
with an intermittent pre-POST stall still open. See the
[acceptance record](PROJECT_STATUS.md#step-342-final-acceptance).

Use a disposable instance and the restored Wokwi Basic firmware. The
checked-in forward serves `http://localhost:8180/`. If an asset changes
later, rebuild the filesystem image with
`pio run -e esp32dev_wokwi -t buildfs` while the simulator is stopped.
The ordinary firmware build may reuse an image when only web assets changed.

1. Start Wokwi and wait for the REST listener. Open the root URL in a fresh
   browser profile or private window. Confirm the native Basic prompt.
   Use the active administrator credential, which defaults to
   `admin:admin` on a fresh instance.
2. Visit all six pages. Confirm the active page indicator, heading focus,
   keyboard navigation and skip link. Check desktop, tablet and narrow
   mobile layouts for readable navigation and no horizontal overflow.
   Refresh on a non-default page and verify that it remains selected.
   The shell shows placeholders and no live readings.
3. In browser Network tools confirm root, CSS and JS return 200 with
   `text/html`, `text/css` and `text/javascript` respectively. Refresh
   several times and confirm all requests complete without a 429.
4. Use a fresh curl process without credentials and expect 401 with a
   Basic challenge for each of the three routes. With credentials, expect
   404 for `/config.json`, `/config.backup.json`, `/config.tmp.json`,
   `/web/index.html`, `/web/missing.js` and an
   unnormalized traversal path. Native parsing may reject malformed paths
   before the handler. No internal file should be returned.

   ```powershell
   $root = 'http://localhost:8180'
   curl.exe --max-time 10 -si "$root/"
   curl.exe --max-time 10 -si "$root/web/styles.css"
   curl.exe --max-time 10 -si "$root/web/app.js"
   Start-Sleep -Milliseconds 1250
   curl.exe --max-time 10 -si --user admin "$root/config.json"
   curl.exe --max-time 10 -si --user admin "$root/config.backup.json"
   curl.exe --max-time 10 -si --user admin "$root/config.tmp.json"
   curl.exe --max-time 10 -si --user admin "$root/web/index.html"
   curl.exe --max-time 10 -si --user admin "$root/web/missing.js"
   curl.exe --max-time 10 -si --path-as-is --user admin "$root/web/../config.json"
   ```

   Curl prompts for the password when given only the username. After the
   three unauthorized probes, allow the existing one-second cooldown to
   expire before sending authenticated requests.
5. Use authenticated `GET /api/v1/config` and `GET /api/v1/diagnostics`
   before and after the refreshes. Verify schema 16, the unchanged ETag
   in the absence of background configuration changes, and complete JSON.
   Record free and minimum heap, largest block, HTTP stack headroom and
   LittleFS use, with serial output from the same boot. Record any
   allocation failures or truncated asset responses.
6. Use the physical menu to restart, then verify that the same credentials
   and all three assets still work. On the disposable instance only, use
   **System → Factory Reset** and explicitly confirm. After restart,
   verify all three assets with default credentials and check that REST
   reports saved schema 16 defaults. Use a fresh browser profile if it
   retains the old Basic credentials.

Native socket behavior and factory reset with installed web assets need
this manual run. Host checks substitute filesystem reads and HTTP sends.

### Step 34.3 manual dashboard acceptance

Use one disposable Wokwi Basic session with the matching LittleFS image.
Keep the simulator running and capture serial output. Open
`http://localhost:8180/` and use the native Basic prompt. In browser
Developer Tools, filter Network to `/api/v1/` to exclude static assets.

| Group | Procedure and expected result |
| --- | --- |
| A — Startup and dashboard | Verify native auth and initial System, Config, Display and Sensors requests. Compare fields with response bodies and config headers. Confirm view changes appear. Check desktop and narrow layouts, Console errors and external requests. |
| B — Dynamic data | Change ambient light, presence and indoor temperature. Exercise both brightness modes and physical view selection. Toggle available sensor faults and restore them. Verify valid zero handling, status labels, Celsius/Fahrenheit conversion after a config refresh and effective brightness scaling. |
| C — Polling | On Dashboard expect Display at 2 s and Sensors at 5 s. On Sensors expect only Sensors and on System only Diagnostics at 10 s. At that baseline, Display and the former Clock & Weather page do not poll. Outside boot, recovery or Refresh status, Config polls only while pending on Dashboard. Navigate during a slow request and check that late results for the old page are ignored. Hide and show the browser document and verify no backlog or concurrent requests. |
| D — Recovery | Interrupt browser transport to the Wokwi forward, then restore it. Check backoff, last-known labels and System/Config refresh. Where practical, check that 401 pauses polling and 429 honors Retry-After. Use the physical menu to restart with the page open. Verify a changed config boot ID clears previous-boot samples. If the pre-POST stall recurs, retain serial evidence and report before closure. |
| E — Resources | Capture settled diagnostics, observe about five minutes of Dashboard polling and capture a final settled sample. Include weather retrieval if observable in the same boot. Check free heap, largest block, HTTP/display/weather headroom, LittleFS use and display FPS. Record allocation or filesystem errors, unexpected resets and any progressive resource losses. |

Next view and Wi-Fi signal strength are unavailable through REST. The SSID
is the configured setting. Config status is a timestamped snapshot. Use
**Refresh status** after external edits or when reauthentication is needed.
Transport loss and recovery here do not exercise physical Wi-Fi reconnect.

### Step 34.3 restart investigation and confirmation regression

After the banner, [setup](../src/main.cpp#L538) configures the radar GPIO
as input, then [initializes the LED driver](../src/display/LedMatrixDriver.cpp#L20).
The driver object is constructed before setup. Its explicit strip and RMT
initialization occurs after the banner.
NeoPixelBus 2.8.4 `Begin()` calls its ESP32 RMT method to configure the TX
channel, install the driver and register the translator; it then zeros the
pixel buffer (`NeoPixelBus.h:104`, `NeoEsp32RmtMethod.h:602` in the installed
dependency). RMT configuration and driver installation are the first calls
that could wait on synchronization inside the LED backend. The following
[driver clear](../src/display/LedMatrixDriver.cpp#L168)
sets black and calls `Show()`. The library's RMT `Update()` waits up to
10 seconds for previous transmission (`NeoEsp32RmtMethod.h:625`) before submitting samples asynchronously
and copying/swapping buffers. A returned initial transmission checkpoint
means the call returned. It provides no confirmation that the LEDs received the
frame. The driver then assigns default brightness, and
[POST](../src/diagnostics/PowerOnSelfTest.cpp#L109) sets test brightness and
prints its header before showing colors, corners and a column sweep with
configured delays. POST clears the display and restores brightness. The
application initializes the event queue, storage and services after POST.
Both cold and software-reset boots follow the same application initialization
path. RMT configuration and the previous-TX wait depend on the peripheral
and driver state at entry. The source alone cannot establish whether the
simulator restores that state incorrectly after software reset.

The [physical restart handler](../src/main.cpp#L785) suspends configuration
submissions, revokes REST permission and freezes pending brightness. The
owner [flushes pending persistence](../src/config/ConfigurationManager.cpp#L957)
or commits pending brightness before logging, flushing serial and calling
`ESP.restart()` on success. The Wi-Fi task [stops the listener](../src/services/RestDevelopmentServer.cpp#L344)
when it observes permission revoked. New requests are gated and waiting
mutation handlers observe permit loss. An in-progress response may still be
sending when restart occurs. The physical path does not wait for HTTP
shutdown or the display/RMT transfer to finish. That ordering is unchanged
from Step 34.2 and its role in the stall is unknown.

1. Cold-start one Wokwi Basic session and retain serial output. Verify the
   temporary `[STARTUP]` messages bracket radar GPIO, LED/RMT initialization,
   the initial LED transmission and POST in that order. Each flushes UART
   output to make the last reached checkpoint observable.
2. In physical Settings > System, open Restart. Confirm NO by default, then
   press PLUS twice and MINUS twice, checking NO → YES → NO for each. Cancel
   with SELECT or short SET while on NO and verify no reboot. Repeat on
   Factory Reset. While on YES, short SET must not execute the reset. Cancel
   with SELECT and verify configuration and credentials are intact. Do not
   execute a factory reset for this check.
3. With the browser closed, execute one restart through the physical menu.
   Repeat once with the Dashboard actively polling. If a stall recurs, stop
   acceptance and preserve serial output, the last checkpoint reached,
   simulation speed, watchdog output and browser state before restarting
   Wokwi.
4. If restart succeeds, complete Group D by observing the Dashboard report
   unavailability, reconnect by itself, detect a new boot ID, refresh its
   snapshots and resume polling. Check serial and browser console for errors.
   Review the restart evidence before resuming Group E. Groups A–C already
   passed.

### Step 34.4.1 manual PATCH acceptance

All five stages passed in Wokwi Basic. See the [acceptance record](PROJECT_STATUS.md#manual-wokwi-basic-acceptance).

Start a fresh Wokwi Basic session with disposable flash and wait for POST
and the REST listener. Use PowerShell 7 and the current administrator login.
The checks below change the disposable clock configuration.

```powershell
$api = 'http://localhost:8180/api/v1/config'
$auth = Get-Credential -UserName admin -Message 'Wokwi REST administrator'
function Read-ClockConfig {
    Invoke-WebRequest $api -Authentication Basic -Credential $auth -AllowUnencryptedAuthentication
}
function Update-ClockConfig($base, [string]$body) {
    Invoke-WebRequest $api -Method Patch -Authentication Basic -Credential $auth -AllowUnencryptedAuthentication `
        -Headers @{ 'If-Match' = [string]$base.Headers.ETag[0] } `
        -ContentType 'application/merge-patch+json' -Body $body -SkipHttpErrorCheck
}
$before = Read-ClockConfig
$live = Update-ClockConfig $before '{"display":{"brightness":{"curve":[{"lux":0,"brightnessPercent":2},{"lux":500,"brightnessPercent":40}]}}}'
$body = '{"display":{"sequence":[{"id":"date","durationMs":3000},{"id":"time","durationMs":3000},{"id":"indoor","durationMs":3000},{"id":"time","durationMs":2000},{"id":"outdoor","durationMs":3000}],"views":{"scrolling":{"mode":"manual"},"time":{"appearance":{"foregroundColor":"#12345678"}}},"overlays":{"brightness":{"appearance":{"scrollEndDelayMs":200}}}},"device":{"location":{"postalCode":"8134"}},"services":{"dateTime":{"timezone":"UTC0"},"weather":{"requestTimeoutMs":12000}}}'
$edited = Update-ClockConfig $live $body
$live.StatusCode, $edited.StatusCode
$edited.Headers
$edited.Content | ConvertFrom-Json | ConvertTo-Json -Depth 15
$noOp = Update-ClockConfig $edited $body
$noOp.StatusCode, $noOp.Headers.ETag
(Update-ClockConfig $before '{}').StatusCode
$current = Read-ClockConfig
(Update-ClockConfig $current '{"display":{"temperatureUnit":"fahrenheit"},"services":{"wifi":{"enabled":false}}}').StatusCode
(Update-ClockConfig $current '{"display":{"sequence":[{"id":"time","durationMs":0}]}}').StatusCode
(Update-ClockConfig $current '{"display":{"brightness":{"curve":[{"lux":10,"brightnessPercent":3},{"lux":10,"brightnessPercent":8}]}}}').StatusCode
```

- Expect 200 for both effective edits, an ETag change per accepted edit and
  pending persistence. Curve-only editing leaves restart-required false on
  a fresh boot. With automatic brightness and a steady valid lux reading,
  compare the effective output after settling. After the combined edit,
  restart-required is true and the returned array order, RGBW value and
  overlay delay match the request.
- An identical edit keeps the ETag. The old ETag returns 412 and the three
  invalid requests return 422. After an asynchronous location revision,
  refresh the base before repeating the checks. Verify the rejected mixed
  request leaves the temperature unit unchanged.
- Poll until persistence is saved. Verify resolution for the new postal
  input if geocoding is available. Reboot using the existing controlled
  restart flow. Require a changed boot identifier in the ETag before treating the GET as
  post-restart evidence. Check restart-required false and the saved
  sequence, view color, overlay delay and clock/weather settings. Observe
  the running sequence after restart. Use fresh disposable flash to return
  to defaults.
- If POST is absent after restart, retain the serial trace through the last
  LED initialization checkpoint. Record the run separately from PATCH
  acceptance.

### Step 34.4.2 manual Wokwi Basic acceptance

Groups A-I passed (193/193 reported checks). See the [acceptance and resource record](PROJECT_STATUS.md#manual-acceptance-and-restart-evidence).

Use disposable simulator flash, a fresh Wokwi Basic tab, and the checked-in
localhost forward. Open the authenticated shell at `http://localhost:8180/`.
Use browser network inspection for request bodies, ETags and headers. Keep
the existing REST acceptance results and target changes introduced by the editor.

| Group | Targeted checks |
| --- | --- |
| A. Shell | Open all six navigation pages at desktop, tablet and mobile widths. Check keyboard focus, labels, compact form layouts, collapsed advanced controls and live readings. Confirm Network remains read-only. |
| B. Transactions | Change one setting, navigate away and return, then Discard. Confirm zero PATCH requests and the original value. Change it again and Apply. Confirm one request with the original If-Match, merge-patch media type and only the edited field. Verify accepted values and the new ETag. |
| C. Brightness | Edit manual brightness and mode. Edit, add and remove curve points, including 0 lux and 0%. Check the log-spaced lux preview and reject duplicate lux or decreasing percentages. Apply a valid curve and observe effective brightness in automatic mode. Automatic correction is read-only. |
| D. Sequence | Add a second entry for an existing view with a distinct duration. Reorder and remove rows. Check the configured duration sum, complete-array PATCH, AUTO eligibility feedback and restart-required status. |
| E. Views and overlays | Edit a view-specific option and duration policy. Enter `#12345678`, change only RGB with the picker, and confirm the white byte survives. Set an overlay delay to zero and verify untouched colors are absent from the request. |
| F. Sensors | Apply a false enable flag and presence policy settings. Use 30 seconds or more for presence inactivity (for example, 45 seconds). Keep the live status visible and confirm the runtime reports the configured sensor change. |
| G. Clock and weather | Set POSIX timezone and NTP slots, change the postal code and an allowed weather interval. Check the read-only resolved data clears and later refreshes. At the Step 34.4.2 baseline, date/time and weather service settings show restart required. For live DateTime verification, use the Step 34.4.3.2 groups below. |
| H. Conflicts and recovery | With a dirty page, make an external edit and check the preserved draft and reload confirmation. To exercise 412, submit before the external revision is polled. Try an invalid value and check feedback and draft retention. Interrupt a request or connectivity and verify recovery reads, no automatic PATCH replay, and explicit reload after an unknown outcome. |
| I. Durability | Observe pending then saved. Use the existing controlled restart procedure for restart-only edits and verify the new boot ETag, retained settings, runtime behavior and cleared restart flag. Record diagnostics for heap, largest free block, task stack headroom and LittleFS used/total. Capture serial checkpoints if a restart stalls before POST. |

The focused editor host tests use only Node built-ins and run with
`node --test test/web-configuration.test.cjs` from the checkout root.

### Step 34.4.2.1 focused manual Wokwi Basic acceptance

Start a fresh Basic simulator tab with disposable flash and a matching
LittleFS image. Use browser network inspection for PATCH bodies and ETags.
Keep the firmware's existing five-second trailing save.

| Group | Targeted checks |
| --- | --- |
| A. Display navigation and mobile bar | At about 360, 768 and 1,280 px, switch between all five Display sections and individual view and overlay editors. Reach the last field by keyboard and scroll. Check that the bottom bar remains reachable, leaves room for the last field, and is absent from read-only pages. |
| B. Shared draft | Edit General, a curve point, a sequence row, one view and one overlay. Navigate away and back. Confirm one minimal Display PATCH uses the original ETag and includes all changes. Repeat with Discard and check that all sections return to the confirmed values without PATCH. |
| C. Acceptance and persistence | Apply an edit, then apply another using the returned ETag while persistence remains pending. Discard a new invalid draft while pending or after a persistence failure if one is available. Confirm persistence and restart indicators remain independent. |
| D. Seconds, ranges and validation | Try 0.5 seconds and an allowed zero, then excess precision. Use a presence value below 30 seconds and a valid value such as 30.001 seconds. Verify focus-loss messages, correction, navigation with invalid drafts, and blocked Apply for invalid curve, sequence, duration bounds or weather intervals. |
| E. Timezone and regional preferences | Compare fixed and DST presets sharing an offset, a fractional offset and Custom POSIX. Confirm an unmatched expression is preserved. Apply regional preferences from General and inspect the original three PATCH paths. |
| F. Recovery | Preserve a dirty draft during an external change or restart. Verify 412 and an ambiguous request preserve the draft and require explicit reload. Check that polling, transport recovery and restart-required handling remain intact. |

#### UI quality retest

The user reported functional passes for Groups A-C. Group D identified a
missing Custom POSIX editor. After the correction, Group R passed 24/24
checks, including Custom POSIX editing and responsive regression. The user accepted the final horizontal layout
and reported Group F passed 21/21. See the [final acceptance record](PROJECT_STATUS.md#final-manual-acceptance-and-runtime-diagnostics).

- At 360, 768 and 1,280 px, inspect the five Display buttons, the three
  regional selects, and the advanced RGBW editor. Check that selects and
  text or numeric inputs stay the same height, including beside color
  fieldsets and input errors.
- On Presence, enter 15 seconds as an invalid value and confirm the inline
  message says the minimum is 30 seconds. Verify adjacent controls stay
  aligned and correct the value to 30 seconds or more.
- Select a timezone preset, then Custom POSIX timezone. Verify that the
  expression starts with the current draft preset. Enter `TST-3:30`,
  Apply, reload and verify it remains selected and editable. Check Discard
  against the confirmed value and retain the restart-required indication.
- Scroll and tab to the last field with the bottom action bar visible.
  Confirm the field and its message remain reachable, including on mobile.

### Step 34.4.3.1 focused Wokwi Basic acceptance

Manual acceptance passed 130/130 checks, including the UX-21 retest.
See the [final acceptance evidence](PROJECT_STATUS.md#final-manual-acceptance).

Use a fresh Basic tab and disposable flash. Inspect PATCH response
persistence and restart headers. Perform these checks before saving or
restarting where practical.

| Group | Targeted checks |
| --- | --- |
| A. General and brightness | Change unit, time/date format and manual view timeout. Verify matrix and web readings use the chosen unit. Change brightness mode, percentage and curve. Confirm display-only PATCH reports restart-required false and applies while persistence is pending. |
| B. Sequence and views | Reorder two occurrences of the same view with distinct durations, then remove the active occurrence. Check the selected view and elapsed time where a valid match remains. Repeat with manual navigation. Edit active RGBW appearance, scroll behavior and duration policy, and an inactive view's icon or text. Check the active frame and subsequent activation. |
| C. Overlays and menu | Edit color, scroll behavior and duration while the brightness overlay is active. Edit settings overlay appearance, editing color and timeout with the physical menu open. Confirm input, presence wake-up, priority and menu state. |
| D. Ordering and durability | Apply consecutive Display edits and verify that the newest remains active. Change a service setting alone and with Display settings, checking restart-required true. Confirm saves, physical menu edits and display FPS. Capture display stack and heap headroom. |

See [Wokwi runtime checks](#wokwi-runtime-checks).

#### UX-21 targeted retest

In View Appearance and Brightness Overlay Appearance, expand the card,
scroll into it, change an appearance setting, and Apply. Verify the same
view or overlay stays selected, the card remains expanded, and Apply and
pending-to-saved status updates preserve scroll. Change a value and
Discard, then verify the confirmed value and expansion state. Explicitly
collapse the card, Apply an unrelated setting, and confirm it stays closed.


### Step 34.4.3.2 manual acceptance

Final acceptance passed 208/208. This checklist remains available for
regression testing. See the [final acceptance record](PROJECT_STATUS.md#step-34432-final-acceptance)
for the checks and evidence captured on Wokwi.

Start from standard Wokwi firmware with REST enabled and an image containing
the matching web assets. See [Wokwi runtime checks](#wokwi-runtime-checks).
Record the original settings and restore them after testing.

| Group | Procedure and expected results |
| --- | --- |
| A. Live DateTime | Record current UTC from diagnostics, enable both Time and Date views, then change the POSIX timezone across a local date boundary. Confirm both views update on the next DateTime publication and no SNTP restart is logged. Change the server list and shorten a long interval to 15 s. Confirm one native reconfiguration per observed set of NTP changes and the latest server and interval in use. Repeat an identical edit and make an unrelated Display edit. Confirm no NTP restart. |
| B. NTP diagnostics | From a cold start with the network delayed, verify waiting, zero successes and null last-sync timestamp and age. Enable connectivity. Verify a real callback advances the count and records UTC and a small monotonic age. Check the count advances again with the 15 s interval. Disconnect long enough to exceed twice the interval. Verify overdue status and continuing Time and Date rendering. Observe recovery after reconnect and record timing. |
| C. Browser timestamps | Use browser locales with 12-hour and 24-hour defaults and a browser timezone different from the clock's configured timezone. Compare status footers and the last NTP sync on System. Change matrix time format and timezone and confirm those browser timestamps still follow browser preferences. |
| D. Persistence and integration | Observe the DateTime change taking effect while persistence is pending. Check the ETag changes for the edit and stays stable for a no-op. Mix DateTime and Weather edits and confirm DateTime applies while restart-required remains true. Change DateTime while disconnected through a test path with access to the configuration owner, where available. Check that the latest desired server and interval are applied on reconnect. After persistence is saved, restart and check revision reset, settings restored and diagnostic history cleared. |
| E. Resources | Record heap, minimum heap, largest free block, LittleFS usage, and task stack headroom after acceptance. Run a representative normal UI session and capture peak resource usage under RES-01. Keep Step 32 cold-start, restart and physical drift checks open. |

For the focused browser regression, run `node test/web-datetime.browser.cjs` with
Playwright available to Node. Set `MATRIX_CLOCK_BROWSER` if using a locally
installed Chromium browser. The test serves mocked REST responses and checks the
real page in en-US, en-GB and de-CH with the Europe/Berlin browser timezone.

Run python test/run-date-time-host.py from a Visual Studio Developer Command
Prompt after building Wokwi Basic. The fixture runs the DateTime task with
deterministic substitutes for Wi-Fi, system time, FreeRTOS and native SNTP.
Device network recovery timing remains in manual group B.

Follow the [validation policy](#validation-policy) for any requested build.
Step 34.6.2 supersedes the temporary 81,920 B source cap with a 32,768 B
packaged gzip cap. Use `pio run -e esp32dev_wokwi -t buildfs` to explicitly
regenerate the normal Wokwi image. Packaging verifies the exact file set
and bytes after unpacking and compares decompressed web assets with
`web/`. Run `python test/web-asset-budget.test.py` for the budget
and failure-path checks. The LittleFS partition remains 131,072 B.

For groups D and E, record mounted used and total bytes from System or
`GET /api/v1/diagnostics` before editing, after successive representative
saves and after restart. Confirm persistence reaches saved and the latest
configuration returns after restart, with no storage errors. Repeat with a
representative large valid configuration and check recovery using a
backed-up test image. Restore
the original configuration after acceptance. The raw web total and
non-erased blocks in the packaged image are separate from mounted
allocation and transient save/recovery requirements.

#### Focused UX-23, DIAG-01 and UX-22 retest

- Check the Dashboard at desktop and mobile widths. Verify card order,
  desktop columns, narrow stacking, readable icons and text, operational
  NTP and Weather information, and existing Display, Network and
  Configuration status. Open Services from navigation and from the old
  #clock-weather fragment. Check DateTime, location and weather controls,
  and confirm location status appears on Dashboard. Check System device
  diagnostics and confirm NTP counters remain in the diagnostics REST
  response. Apply and discard a Services draft and check persistence.
- Observe the initial NTP status and one trace for each transition while
  switching to invalid servers and restoring the working list. Confirm
  repeated polls do not duplicate transition lines and the clock continues
  running. Finish Group B8 and B26-B31.
- Check browser day/month order, hour cycle and local timezone on Dashboard
  and System. For a mismatch, compare the browser's effective locale and
  hour cycle with its configured languages. Change matrix timezone and
  time format and confirm the web timestamp format stays browser-local.
- Complete Groups D and E, including mounted LittleFS use and representative
  save, restart and recovery checks under Group E.

#### CFG-02 focused Group D retest

1. Start with Services timezone CET-1CEST,M3.5.0,M10.5.0/3, NTP interval
   60 s, weather update interval 600 s, and Display Time sequence duration
   15 s. Record the current ETag and wait for Saved on device.
2. Select UTC in Services, then edit the Time duration to 20 s in Display
   Sequence. Navigate directly back to Services from the focused input and
   Apply. Check one PATCH contains UTC0 and the complete sequence array,
   with 20,000 ms for the edited row. Verify the returned ETag is used and
   Display reads 20 s without an external change message.
3. Reverse the edit order, edit a second Display section, and change the
   Weather update interval. Apply from a third editor. Confirm one PATCH
   includes all changed fields, the restart-required indicator reflects
   Weather, and unrelated settings are preserved.
4. Apply another edit while persistence is pending. Check the PATCH uses the
   latest ETag and wait for Saved on device. With an unsaved draft, change
   the revision through another authorized session. Verify Apply blocks the
   stale draft, then use Discard and Reload to reconcile the affected page.
5. Restore original settings and complete Group E mounted capacity,
   persistence and recovery checks.

Run `node --test test/web-configuration.test.cjs` and
`node test/web-shared-draft.browser.cjs` with Playwright available to Node.
The browser fixture verifies requests and responses against a mocked
configuration endpoint. The manual retest covers the running firmware.

### Step 34.4.3.3 manual acceptance

Step 34.4.3.3 is complete. The [final acceptance record](PROJECT_STATUS.md#step-34433-final-acceptance) records the Group E REST restrictions and the U2 geocoding deferral. This checklist remains available for regression testing.

Use Wokwi Basic with REST enabled and the packaged schema 16 defaults.
Record the original configuration and ETag, confirm Wi-Fi and NTP are
ready, and capture an initial Diagnostics sample. Restore original values
through normal Apply, wait for Saved, then verify them after restart.

| Group | Initial conditions and checks |
| --- | --- |
| A. Live Weather | With a valid outdoor observation, turn Weather off. Confirm Dashboard shows Disabled and the outdoor view becomes unavailable. Change update from 900 to 300 s and back while waiting. Compare the next retrieval to the previous request completion. Reenable and verify a fresh observation without reconnection. Shorten and lengthen retry between 30 and 60 s during controlled failure. Try request timeouts of 1 and 12 s against a delayed request, and shorten stale timeout to just above the update interval once the sample is old enough. |
| B. Location and weather recovery | Switch between two known postal codes and confirm resolved location clears and then settles on the latest. Repeat while Weather is disabled or Wi-Fi is offline. Reenable or reconnect and confirm weather for the latest postal code. Use a controlled delayed or failed HTTP request to validate obsolete geocoding and weather rejection; the deterministic host fixture covers the timing paths without depending on public endpoints. |
| C. Ambient and indoor | In Wokwi, use the modeled light and thermocouple inputs. Disable each sensor, verify its Dashboard state and indoor unavailable indication, then reenable and check for fresh data including a valid zero reading. Repeat in manual and automatic brightness modes and verify automatic fallback and recovery. Hardware is required for physical sensor fault and bus-recovery checks beyond the modeled inputs. |
| D. Presence and inactivity | With no motion and the display active, shorten inactivity from 30 to 10 s after at least 10 s of absence. Check DIMMED, change dim level from 10 to 25 percent, then switch between OFF and DIMMED. Disable presence from each inactive state and verify normal active output. Check reenable, physical button wake and overlays. Use hardware to verify radar field behaviour and unavailable-device fail-open if the Wokwi model cannot exercise it. |
| E. Combined configuration and web | Edit Services, Sensors and Display before one Apply. Check runtime results before persistence, one combined PATCH, the returned ETag and no restart-required for those changes. A startup-only Wi-Fi replacement requires the existing supported configuration path. Confirm it flags restart, then restore its boot value and confirm the flag clears. Verify Discard and accepted legacy Services navigation. |
| F. Persistence and resources | Save representative changes, restore originals, restart, and check the restored settings and initial readings. Record free and minimum heap, largest block, stack headroom and mounted LittleFS use before and after saves and restart. Repeat after representative weather and storage overlap under RES-01. Retain Step 32 physical cold-start, restart and RT-03 verification. |

Run the Windows deterministic service regression with
`python test/run-date-time-host.py` from a Visual Studio Developer Command Prompt.
It also runs the Weather task against controlled time, Wi-Fi and request timing.

#### UX-24 targeted retest

1. With Weather enabled and Zurich visible on Dashboard, submit a new
   postal code in Services. Return to Dashboard while resolution is pending.
   Keep Dashboard visible and avoid manual refresh or navigation until the
   new location appears. Verify the old name clears while the accepted
   configuration is unresolved.
2. Repeat with an invalid postal code, then restore a valid location. Check
   that unresolved and failed lookups leave the location unavailable.
   With Weather disabled, make a location edit and verify the old name
   clears. Reenable and check the latest accepted location appears.
3. Submit consecutive postal code edits, then leave Dashboard visible.
   Verify the label tracks the latest accepted configuration. Repeat while
   an editor has an unsaved draft and a separate session changes the ETag.
   Confirm the draft is preserved and stale Apply is blocked.
4. Restore CH 8001, wait for Zurich and Saved, and record heap and mounted
   LittleFS during Dashboard polling and weather retrieval overlap.

The mocked browser regression is in `test/web-datetime.browser.cjs`.
UX-24 is closed. Targeted acceptance passed 12/13, with the Berlin postcode check deferred under LOC-01.

### Step 34.4.3.4 integration acceptance closure

The [integration reconciliation](PROJECT_STATUS.md#step-34434-integrated-live-configuration-acceptance)
records 566 passed manual checks and the supporting automated evidence.
This documentation-only checkpoint reused the Step 34.4.3.1?34.4.3.3
records and kept the eight exclusions and deferrals visible. Follow the
[roadmap](ROADMAP.md) for the remaining Step 34.6 and Step 32 checks.

### Step 34.4.4 targeted manual acceptance

Final Wokwi Basic acceptance passed 87/87. Group A used a prepared,
strictly validated schema 16 fixture derived from the baseline commit.
It was never saved by a running schema 16 application. The existing
schema 17 Basic firmware migrated it in the isolated project.
See the [acceptance record](PROJECT_STATUS.md#step-3444-final-acceptance).

Use Wokwi Basic with REST enabled. Record the starting configuration and
ETag and keep an immutable export of any configuration used for migration.

| Group | Procedure and expected result |
| --- | --- |
| A. Persisted migration | Use an exported non-default schema 16 configuration or prepare a representative fixture from the checked-in schema 16 defaults, validate it with the baseline decoder and record its provenance. Use resolved coordinates plus non-default regional settings. Follow the isolated image procedure below. On the initial schema 17 boot, check the migration-persisted serial trace, compare all values with the export after applying the three documented key mappings, and confirm location stays resolved without geocoding solely for migration. |
| B. Location search | Apply CH / 8134, CH / Adliswil, DE / Berlin, PL / Gdynia and GB / London. Stay on Dashboard to observe invalidation and asynchronous resolution. Test an unmatched input and recover with a valid search. Check the latest accepted location, Weather recovery, persistence and no restart requirement. Record DE / 10115 as a provider-dependent observation. |
| C. Regional preferences | Under Display General, change 12/24-hour format, date order and temperature unit. Check Time and Date views and both temperature views. In the physical Settings menu, verify the existing Time Format and temperature unit controls and confirm web reads reflect the change. Apply a combined Display and Services draft and verify the new REST paths. Browser timestamps continue to follow the browser locale and timezone. |
| D. Persistence and final diagnostics | With non-default schema 17 settings saved and location resolution settled, capture the configuration response and ETag. Restart once, wait for REST, check the new boot revision, compare exact JSON content if no asynchronous update occurred, and restore normal values. Record final system, sensors, NTP, heap, stack and LittleFS diagnostics. |

**Isolated schema 16 image procedure**

1. Stop the simulator. Save a copy of the schema 16 input JSON and the
   regular schema 17 LittleFS image outside the flash paths used for the test.
2. In an isolated copy of the Wokwi project, copy `data_wokwi` to a separate
   staging directory and replace only its `config.json` with a copy of the
   validated migration input. Confirm it still declares schema 16 and contains the old
   paths. Keep the current web assets in staging.
3. Use PlatformIO's installed `mklittlefs.exe` to build a new image with
   `-c <staging-directory> -b 4096 -p 256 -s 131072 <migration-image.bin>`.
   Point only the isolated flash manifest's `0x3D0000` entry at this image.
   Use the final schema 17 Basic ELF and application binary. Start a fresh
   simulation in the isolated copy. A fresh boot using the normal schema 17
   default image does not exercise migration.
4. Complete Group A, stop that simulation, and use the original workspace
   and its normal schema 17 Basic image for the remaining groups. Retain
   the schema 16 input for reproducibility.

## Step 34.5 web administration manual acceptance

The completed Wokwi Basic results and deferred physical checks are recorded
in [Step 34.5.3 final acceptance](PROJECT_STATUS.md#step-3453-final-acceptance).

Run these groups in order on disposable Wokwi Basic flash with REST enabled
at `http://localhost:8180/`. Use the schema 17 image packaged with the current
web assets. Keep configuration captures outside tracked files and use a
throwaway custom administrator password.

| Group | Procedure and expected result |
| --- | --- |
| A. Administration UI and safeguards | Open System and review the diagnostics and three cards at desktop and narrow widths. Verify that uptime updates by itself over successive polls and after Refresh status. Open each dialog and cancel with Cancel, Close or Escape. Check that initial focus is on Cancel and verify no POST was sent. For the password, test equal input widths, shared visibility, empty input, a mismatch, a non-ASCII character and 65 ASCII characters. Leave edits on two configuration pages and open System. Password and Restart must ask for Apply or Discard. Factory Reset must ask for Discard. Discard on both pages and confirm the dialogs become available. With a request in flight, check that repeated confirmation cannot send another POST and that polling resumes after a rejected request. |
| B. Password change | Save the current raw configuration response. Change the password once, including leading or trailing spaces in the test value. Verify the success message, protected-page reload and native HTTP Basic sign-in. Use separate browser contexts or independent authenticated GETs to verify the old password returns 401 and the new one returns 200. Compare the raw configuration response with the saved copy. Verify credential persistence in Group C. |
| C. Restart | Save a distinctive non-default setting and wait for asynchronous location updates to settle. Capture the exact configuration body and its strong ETag. Confirm Restart on System. Check the progress message and verify recovery only after the boot portion of the ETag changes. Compare the exact raw configuration before and after restart and verify the custom password still works. Verify display, sensors, NTP, Weather, web polling and refreshed System diagnostics. |
| D. Factory reset and final integration | Perform this destructive check last and only as part of explicit manual acceptance. Confirm the warning and reset once. Record the recovery message, reset trace and new boot. If the old address fails, check the simulator or device network status and open its current address. Verify factory configuration and that the old custom password returns 401 while the documented default credentials work. Record final heap, stack, LittleFS and operational diagnostics. |

The browser test uses mocked HTTP responses, including a mock 401. In a real
browser, the Basic authentication cache and prompt behavior vary. If reload
does not show a prompt, close the private browsing session or open a fresh
private window and enter the expected credentials. Wokwi's localhost forwarding
may remain available after clearing Wi-Fi credentials because the simulation
profile can use its built-in network fallback. Hardware Wi-Fi recovery needs a
separate physical run.

### Step 34.5.2 targeted manual regression

Use the normal Wokwi Basic image with REST enabled. Start a fresh simulator
tab after packaging. Recheck these items without repeating Groups A–D.

1. **UX-26 and UX-29.** On System, open Change password at desktop and
   narrow widths. Check the shorter field group, equal input widths and
   initial focus on Cancel. Submit with both fields empty, a non-ASCII new
   password, and a 65-character new password. Each should focus New
   password. With a valid new password, try an empty confirmation and a
   mismatch. Each should focus Confirm password. Toggle Show passwords
   and cancel. Reopen and verify both fields are empty.
2. **UX-28.** The browser regression checks the exact accepted-reset
   notification. Confirm the copy in the UI if a factory reset is separately
   authorized. Expected text is “Factory reset accepted. Find the current
   address of the clock and reopen System with default administrator credentials.”
3. **UX-27, Step 32 physical check.** On a physical ESP32 running an
   authorized REST-enabled test build, record serial boot output, reset
   reason, the configuration ETag and raw `uptimeMs` before and promptly
   after an authorized software restart. Verify a new boot ID and a
   post-restart uptime consistent with the measured startup time. Leave
   C12 and D15 open until the timer behaviour is established. Repeat a
   factory reset only if separately authorized.

### Step 34.6.2 focused Wokwi Basic acceptance

All 62 checks passed. See the [final acceptance record](PROJECT_STATUS.md#step-3462-final-acceptance).

1. Stop Wokwi and close the simulator tab. Run `pio run -e esp32dev_wokwi`
   and `pio run -e esp32dev_wokwi -t buildfs`. Confirm the Wokwi budget report
   and verified normal image path. Launch a fresh Wokwi Basic tab.
2. From the repository root, run `python test/web-assets-http.py` and enter the
   simulator's administrator password when prompted. The script uses read-only
   requests to localhost. It checks authentication before negotiation, all three
   decoded assets against source bytes, HTTP response headers, 406 responses
   including explicit empty and identity exclusions, direct gzip URL rejection,
   and an uncompressed REST configuration response.
3. Sign into the normal browser UI. Review Dashboard and System, open and
   cancel the Administration dialogs, and verify polling and draft navigation.
   In DevTools confirm each web asset has the expected media type, gzip,
   `Vary: Accept-Encoding`, and `Cache-Control: no-store`. Use
   `curl.exe --compressed --user admin http://localhost:8180/` for a decoded
   command-line read. Curl prompts for the password.
4. Run the isolated negative-path checks in
   [Group C](#step-3462-group-c-isolated-negative-asset-acceptance). Keep the
   normal image in place. The C++ host fixture injects short reads and failed
   sends for the bounded streaming path.

Ordinary application OTA updates the selected app slot. A firmware release
using gzip paths requires a compatible LittleFS asset release. Flashing a full
filesystem image replaces the configuration in that partition. Step 32 retains
physical verification. Step 34.6.3 and Step 34.6.4 retain runtime resource
measurements, repeated persistence and interrupted-write recovery.

### Step 34.6.2 Group C isolated negative asset acceptance

Stop the normal Wokwi simulation and close its simulator tab. Create two
disposable projects outside the normal build directories, with exact copies
of the accepted bootloader, partition table, OTA initializer, firmware and
ELF. Use a raw LittleFS pack, bypassing verified packaging only in the
fixtures. Use the normal geometry (131,072 B, 4,096 B block and 256 B page).
Unpack each fixture and verify the change against the accepted image.

| Variant | Only change | Forward | Unauthenticated | Authenticated |
| --- | --- | --- | --- | --- |
| A | Omit `web/styles.css.gz` | 8191 | CSS GET 401 with Basic challenge | CSS GET 404, `not_found`, “Web asset unavailable” |
| B | Keep `web/app.js.gz` at zero bytes | 8192 | JavaScript GET 401 with Basic challenge | JavaScript GET 500, `unavailable`, “Web asset unreadable” |

The prepared Windows session fixtures and automated HTTP probe are in
`$env:TEMP\matrix-clock-step3462-group-c-qsi76lgt`. Open one fixture at
a time. Start the probe in a separate terminal and start the simulator
from the fixture's `diagram.json` or **Wokwi: Start Simulator** within
90 seconds. The serial option uses the fixture's RFC2217 forward and
requires PySerial (provided by the PlatformIO Python environment). Review
the fixture contents and Workspace Trust prompt if VS Code opens it in
Restricted Mode.

```powershell
$fixtures = Join-Path $env:TEMP 'matrix-clock-step3462-group-c-qsi76lgt'
$python = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\python.exe'
code --new-window (Join-Path $fixtures 'A-missing-css')
& $python (Join-Path $fixtures 'probe-group-c.py') A --serial
# Start A from its VS Code window while the probe waits.
# Stop A and close its simulator tab before opening B.
code --new-window (Join-Path $fixtures 'B-empty-js')
& $python (Join-Path $fixtures 'probe-group-c.py') B --serial
# Start B from its VS Code window while the probe waits.
```

The probe issues read-only GETs. Confirm the terminal shows POST complete,
Wi-Fi connected and the authenticated listener startup. If RFC2217 connects
after an early boot marker, use the fixture's Wokwi Terminal to confirm that
marker. Confirm both error responses have JSON content and no
`Content-Encoding`. In each variant, the unaffected shell must return 200
with gzip and decode to the accepted HTML. System and Diagnostics must
return 200 after the error requests, with connected Wi-Fi and increasing
uptime. Inspect the captured serial trace and Wokwi Terminal for a second
boot, watchdog, stack overflow or allocation failure during the test.
The probe writes `group-c-serial.log` into the fixture directory. Stop the
isolated simulation when done. No rebuild or replacement of the normal image
is needed.

### Step 34.6.3 paced Wokwi Basic resource verification

Use the accepted Basic firmware and gzip LittleFS package. Stop any previous
simulator, close its tab, and launch a fresh normal Wokwi simulation. Let its
listener become available at localhost:8180 and leave the simulator tab visible.
Use disposable simulated flash, factory-default Weather and NTP enabled, and
an administrator password for that session. Keep the web browser and other
REST clients idle while the workload runs. A fresh tab allows the run's
low-water mark to be attributed to this boot.

Run the consolidated workload from the repository root. It prompts for the
Wokwi administrator password.

```powershell
& "$env:USERPROFILE/.platformio/penv/Scripts/python.exe" test/runtime-resources.py
```

Allow approximately 15–20 minutes. No manual clicks are required during the
workload. Retain the printed evidence directory and its `results.json`, which
includes HTTP statuses and durations, boot and revision evidence, per-phase
resource summaries and restoration status. Output defaults to the ignored
`.pio/step3463-runtime` directory. If using a disposable project that already
forwards the simulator UART with RFC2217, add `--serial-port <forwarded-port>`.
This uses the existing PySerial dependency to capture timestamped
`serial.log` without changing normal Wokwi or firmware configuration.
The normal manifest has no UART forward.

For the targeted RES-01 follow-up, use only the Weather mode. Open the
disposable Wokwi project whose location is saved in
`.pio/step3463-weather-fixture-path.txt`. Its accepted firmware and
LittleFS copies are separate from the normal image and it forwards HTTP
and RFC2217 on ports 8183 and 4183. Stop the normal simulator first. Run
the command, then start the disposable diagram promptly so the capture
can include startup. Use the simulator's administrator password at the
prompt and leave the disposable simulator tab visible.

To recreate the disposable project, copy `diagram.json`, `wokwi.toml`,
`flasher_args.json`, the ELF and the binaries referenced by the flash
manifest into an ignored directory, preserving the manifest-relative
paths. In the copied `wokwi.toml` set `rfc2217ServerPort = 4183` under
`[wokwi]` and change the forwarding source to `localhost:8183`.
Open that copy as a separate VS Code folder and use a fresh simulation.

```powershell
& "$env:USERPROFILE/.platformio/penv/Scripts/python.exe" test/runtime-resources.py --weather-cycles 4 --port 8183 --serial-port 4183 --output .pio/step3463-weather
```

The focused report records the first observation and four further
refreshes. Three use only the required Weather control requests and
resource sampling. The third refresh also exercises a gzip request,
configuration read and persisted display edit. The serial window and
timed HTTP evidence determine whether these requests and saving overlap
the Weather retrieval. The lowest sample within the window and the
lowest sample while Weather was unavailable are reported separately.
Listener startup retries are logged separately from the workload phases.
Weather may also retry its upstream HTTPS request independently of the
local REST listener.

### Step 34.6.4 disposable persistence verification

Use the accepted Wokwi Basic artifacts and the same disposable project
layout. Unpack its copied LittleFS with the Group C geometry. For the
recovery case, copy the valid configuration to `config.backup.json`,
pad it with trailing JSON spaces to 16,384 B, and replace only the
primary with malformed JSON. Repack and unpack the disposable image
to check the fixture before launch. Confirm backup recovery in serial
output. Use ETag-checked PATCH requests and wait for saved after each
revision. Compare the entire configuration before and after restart,
and verify full saved equality after restoration. Read mounted allocation
from Diagnostics before and after the persistence cycles.

The deterministic host fault covers configuration promotion and recovery
logic. Step 32 retains native LittleFS and electrical power interruption
verification on disposable physical storage.

### Step 35.1 manual acceptance

1. Start a fresh Wokwi Basic simulation with the normal packaged filesystem.
   Check for provisioning and success in serial, followed by REST availability.
   Check that `GET /api/v1/config` has schema 18, retains the four Wi-Fi
   service settings and omits SSID, password and channel. The System page
   should still show connection status and IPv4.
2. Restart and verify the simulator connects through the stored credential.
   Interrupt and restore connectivity, where available, and check that the
   normal reconnect path runs without requesting provisioning.
3. In a disposable project, boot a valid schema 17 image with non-default
   Wi-Fi timings and a legacy SSID different from the existing NVS record.
   Confirm saved schema 18, identical unrelated configuration, and a
   connection using the NVS record. The isolated migration regression also
   covers a mismatching legacy SSID.
4. On disposable simulated storage only, confirm factory reset and verify
   that the next boot requests provisioning and then re-verifies the
   simulation guest network. For failure, cancellation and inactivity
   paths, use the host fixture until there is a portal entry point.

Run `python test/run-wifi-host.py` from a Visual Studio Developer PowerShell
to exercise the provisioning task against deterministic radio and time
substitutes.

### Steps 35.2 and 35.3 Wokwi smoke test

Use the standard builds, verified asset packaging and essential focused host
tests for each increment. In normal Wokwi Basic, boot with the normal image
and confirm Wi-Fi connects, REST responds through the usual forwarding and
the Dashboard loads and refreshes.

For Step 35.3, check that the matrix cycles normally, then navigate to
Settings → System → Wi-Fi Setup. Open the confirmation, keep No selected,
and press SET. Leave Settings and confirm the normal clock sequence,
Dashboard and REST are still operational. Use the physical checklist
for the confirmed activation and all provisioning interactions.

Actual Wi-Fi provisioning, portal interaction and active resource measurements
belong to the [Step 32 physical checklist](HARDWARE.md#wi-fi-provisioning).
The smoke test needs no simulator networking investigation, workarounds,
additional harnesses or portal automation.

### Step 35.4 Wokwi smoke test

1. Confirm normal clock, Dashboard refresh and authenticated REST.
2. Select System and switch among General, Network and Administration.
   Follow the Dashboard network link and load the old `#network` route.
3. Open Configure Wi-Fi, inspect its controls, and cancel. Leave scanning
   and connection submission for Step 32.
4. Check ordinary Apply and Discard and the administration dialog controls.
   With an unsaved edit, confirm Configure Wi-Fi is guarded. Physical
   scanning, switching, reconnection, mDNS and matrix feedback remain in
   the [Step 32 checklist](HARDWARE.md#wi-fi-provisioning).

### Step 35.5 Wokwi smoke test

Start normal Wokwi Basic with the verified Wokwi image. Confirm startup,
normal matrix cycling and guest Wi-Fi connectivity. Open the Dashboard
through localhost:8180 and verify administrator authentication, System
navigation, schema 18 configuration, REST diagnostics and a dialog that
can be opened and cancelled. Production runtime and actual networking
remain in the [Step 32 checklist](HARDWARE.md#wi-fi-provisioning).

| Phase | Workload |
| --- | --- |
| A | Wait for saved configuration, NTP synchronization and valid Weather. Take initial and settled snapshots. |
| B | Eight paced rounds of Configuration, System, Diagnostics, Sensors, Display and three gzip GETs. Four rounds overlap one configuration GET with the shell request. Assets must decode exactly to the source bytes. |
| C | Ten ETag-checked small or combined display PATCHes. Check one revision per mutation, saved persistence, active display and periodically sampled resources. Restore all touched fields and verify the entire saved configuration matches the original. |
| D | Disable and re-enable Weather through the normal writable controls to request one fresh observation. Pace REST and gzip requests alongside an ETag-checked display mutation and persistence sampling. Restore the original configuration again. |
| E | Run the existing deterministic Weather host fixture separately for Wi-Fi gating, retry and obsolete-result handling. Live transport interruption remains deferred if the disposable simulator cannot reproduce it safely. |
| F | Collect paced recovery samples for about five minutes and check saved configuration, Wi-Fi, display, Weather, NTP and boot continuity. |

The D report distinguishes scheduled activity from evidence that a request
ran inside a timestamped Weather retrieval window. A saved ETag observed
inside that window is evidence of completed persistence there. Without a
captured request window, overlap remains unproven even if a fresh Weather
observation and a successful save were sampled. The cumulative minimum
heap reflects this boot, and a decrease identifies an interval between
samples. It does not identify the allocation responsible. Largest-block
ratios describe the sampled distribution and do not diagnose fragmentation.

The harness restores its own fields after a recoverable failure using a
fresh ETag. An unexpected boot or an outside edit to a touched field
blocks automatic restoration and is reported. If the process is stopped
forcibly or the device remains unreachable, discard the disposable
simulation and start from the accepted image.

### Step 35.6 startup heap trace

The Wokwi-only startup heap trace is disabled by default. Standard
application startup runs with either flag setting. For an explicitly
authorized trace build, use an isolated directory.

```powershell
$env:PLATFORMIO_BUILD_DIR = '.pio/step356-startup-artifacts'
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D MATRIX_STARTUP_HEAP_TRACE=1'
pio run -s -e esp32dev_wokwi
Remove-Item Env:PLATFORMIO_BUILD_DIR, Env:PLATFORMIO_BUILD_SRC_FLAGS
```

Stop the normal simulation. From the repository root, open
`code --new-window .pio/step356-trace-project .pio/step356-trace-project/diagram.json`.
In the disposable project's `wokwi.toml`, set `from = "localhost:8181"`
and retain `to = "target:80"`. The normal project keeps port 8180.
Keep the browser closed and use the same
read-only requests after each run. Do not edit configuration or factory reset.

1. Start the simulator from stopped. Save serial output as `cold-1.log`
   from reset through `weather.first.valid` or the first reported Weather
   failure. If neither occurs within three minutes, save the available
   output and note the last checkpoint. Take the REST snapshots below.
2. With the same simulation still running, request a software restart
   using the command below. Expect HTTP 202. Capture serial and REST as
   `warm-1`. If the startup marker fails to reappear, save the output
   and note that restart was not demonstrated by serial.
3. Stop the disposable simulator and repeat the pair as `cold-2` and
   `warm-2` using the same image. A fresh simulator can start with empty
   NVS and unresolved location. Note any credential initialization or
   geocoding that differs between runs. Keep those intervals separate
   when comparing results.

Run the snapshots from the repository root, changing `$run` for each
capture. Save serial logs in the same ignored fixture directory. Curl
prompts for the administrator password.

```powershell
$run = '.pio/step356-trace-project/cold-1'
curl.exe --user admin --fail --silent --show-error --max-time 10 -o "$run-diagnostics.json" http://localhost:8181/api/v1/diagnostics
curl.exe --user admin --fail --silent --show-error --max-time 10 -o "$run-system.json" http://localhost:8181/api/v1/system
curl.exe --user admin --fail --silent --show-error --max-time 10 -D "$run-config-headers.txt" -o NUL http://localhost:8181/api/v1/config
```

To request each warm restart:

```powershell
curl.exe --user admin --include --max-time 10 -H 'Content-Type: application/json' --data-binary '@.pio/step356-trace-project/restart.json' http://localhost:8181/api/v1/system/restart
```

In `[HEAP-START]`, `us` is relative to setup entry and each tuple is
current free / cumulative minimum / largest contiguous block in bytes.
`rest` uses internal 8-bit memory, while `internal` uses the Arduino
internal-memory mask. Compare each mask separately. The cumulative
watermark sums minima from eligible regions, which can occur at different
times. The smallest current-free reading is the minimum observed at these
checkpoints and can miss short allocation peaks. The API calls also read
region counters in sequence while other tasks may be active. Timestamped
checkpoints bracket potential intervals and cannot attribute allocations
when work overlaps. Trace calls and serial output can themselves affect
timing. ESP-IDF initializes the allocator during framework startup,
before setup entry. A very low entry watermark therefore predates
application setup. Use reset-reason and setup-entry evidence alongside
uptime when interpreting software restart.

The current trace build is Wokwi-only. Reuse the checkpoints where
applicable in a dedicated physical diagnostic profile during Step 32.

### Step 35.7 manual startup sequencing acceptance

Use the refreshed isolated project and the [Step 35.6 capture commands](#step-356-startup-heap-trace)
on port 8181. Start from fresh disposable NVS and LittleFS for each cold
boot, stay in the same session for its software restart, and collect two
paired runs. Keep the normal simulator stopped. Do not edit the default
configuration between runs.

- For both cold boots, check the order of `geocode.first.cleaned`,
  `location.persistence.completed`, then `weather.first.before`. Check
  for a saved resolved location, valid Weather, and no location allocation
  failure. If a retry is observed, check that it runs after HTTPS cleanup.
  The first retrieval window is bracketed by `weather.first.before` and
  `weather.first.cleaned`. For these runs, replace `-o NUL` in the
  configuration snapshot command with `-o "$run-config.json"`. Check
  `device.location` and the reported configuration persistence state.
- For both software restarts, check that the stored location is reused and
  initial Weather starts without a location-persistence completion.
- Record the final REST diagnostics, display frame rate and stack headroom.
  Compare cold cumulative minimum heap with Step 35.6 (1,272 B and 1,108 B),
  along with recovered current free heap and largest block. Record any
  improvement without treating the warm reference readings (22,604 B and
  22,600 B) as thresholds.

### Step 35.8 Dashboard acceptance

Open the normal Wokwi project with the verified LittleFS image and refresh
the browser to load the updated assets.

- Check two-column order: Display / Sensors, Date & Time / Weather,
  Network / Configuration. Narrow the viewport and check the same order
  in one column. Tab through all six linked headings and confirm their
  destinations, including Weather in Services and Network under System.
- Check that Weather starts with its status, followed by temperature,
  resolved location and sample age. Check the Wi-Fi status and Persistence
  status labels, the Restart required row and the card footers.
- Check that icons appear after their text, align at the right and match
  the state. Check sensor sample-age alignment and hover descriptions.
  Verify a valid zero or no-presence reading is healthy, and inspect
  disabled, waiting, stale, invalid and unavailable readings where available.
- Compare the global browser connection indicator with device Wi-Fi.
  Press Refresh and check the progress label, then check the updated
  timestamps after successful responses. Repeat clicks during a slow
  response and check that progress clears after completion or failure.
  When a read fails, its previous timestamp should remain Last known.
- Leave a draft in a settings page, press Refresh and confirm the input
  and unsaved state remain intact. Discard the draft when finished.

### Step 36 TextView acceptance

Use Wokwi Basic with the matching verified LittleFS image. Keep a
disposable copy for migration and factory-reset checks.

1. Boot with a customized schema 18 configuration in the disposable
   LittleFS image. Include `display.views.scrolling` with custom text,
   appearance and scroll settings, plus at least one `scrolling` sequence
   entry. Verify REST reports schema 19 and saved `display.views.text`.
   Compare content, appearance, mode, sequence order and durations to the
   original. Restart and verify the same saved configuration.
2. In Display settings, edit Text and try static or clipped content and
   longer scrolling content. Confirm live rendering, Apply and Discard,
   and the Text entry in the sequence editor. When active, the Dashboard
   should show Text and `GET /api/v1/display` should report `viewId: "text"`.
3. In the physical Views menu, change Text availability and verify manual
   navigation and automatic sequencing. On the disposable copy, factory
   reset and confirm a saved schema 19 configuration with the default Text
   settings.

### Step 37.2 empty TextView acceptance

1. On Wokwi Basic, show long scrolling text, clear the Text field and
   apply. Check that REST returns an empty string and that the previous
   glyphs disappear. Refresh the editor, then restart and verify the
   field remains empty and the configuration is saved.
2. With the text empty, check a black background at zero brightness
   and a colored background at nonzero brightness. Verify manual
   navigation and confirm an automatic Text slot with Extended
   duration advances at its configured sequence duration.
3. Apply an appearance-only change and verify that the omitted text
   stays empty. Apply a non-empty string and verify that it renders and
   scrolls as configured.

### Step 37.3 appearance acceptance

1. Boot a disposable schema 19 configuration containing customized view
   colors, brightness and scrolling settings. Check schema 20 in REST
   and compare its solid rendering with the original. Verify the saved
   configuration after restart and defaults after a disposable factory reset.
2. In Display → Appearance, set distinct global foreground and background
   colors. Toggle each master independently, then toggle the corresponding
   Global control in a view editor. Confirm the effective values, disabled
   controls, and restoration of local values and inheritance flags across
   navigation, Apply, Discard and restart.
3. In the physical Display → Appearance menu, check the solid type, color
   and brightness controls. Check the individual Global selections under
   Views. Verify a master prevents editing the corresponding inheritance
   flag until the master is switched off.
4. Check a blinking colon, temperature icons, scrolling gaps, empty Text,
   transitions and overlay dismissal on colored backgrounds. Verify that
   brightness, presence blanking and navigation still work.

For UX35, confirm that inherited foreground shows Colour and Brightness
and inherited background shows Type, Colour and Brightness in aligned
rows. Check both status messages, named and custom RGBW colors, pending
global drafts and the Global Appearance settings button.

### Step 37.4 animation acceptance

1. On Wokwi Basic, set an empty Text view to Animated. Try all four
   effects with visibly distinct RGBW colors and at speeds 1 and 100.
   Check near-zero and zero brightness, then restore non-empty text and
   check gaps, clipping, blinking colon and temperature icons.
2. Give two views the global background and one a local background.
   Check automatic and manual navigation, a temporary brightness overlay,
   and dim/off and resume. The global phase follows elapsed time. A local
   phase restarts when its view activates. Toggle inheritance and the
   master independently, and check that foreground settings remain separate.
3. In the web editor, switch between Solid and Animated and verify that both
   sets of values survive. Check the effect dropdown, inherited rows and
   pending edits. Verify the same effect choices in the physical background
   menus and check that inherited local settings cannot be changed there.
4. Apply, reload and restart. Verify stored values and a fresh animation
   phase. On a disposable configuration, factory reset and verify Solid
   remains the default.

### Step 37.4.1 LED waveform capture

Open the prepared ignored project in a separate VS Code window from the
repository root.

```powershell
code --new-window .pio/step3741-led-diagnostics .pio/step3741-led-diagnostics/diagram.json
```

Stop the normal simulator first. In the disposable window, run
**Wokwi: Start Simulator** and use `http://localhost:8181` for web
administration. Keep the simulator and its serial view visible while using
the browser. The companion README in the disposable folder lists the capture
scenarios, export steps and timing limitations. On stopping the simulator,
Wokwi exports `led-capture.vcd` to the disposable project root.

The GPIO23 probe records signal transitions with the trigger disabled.
Use the exported VCD timescale and normal frames to calibrate pulse widths.
Use 5,832 bits per complete GRB frame and the installed NeoPixelBus timings
as the starting reference. Save the serial output and manual observations
alongside each VCD. Record time bases separately and report the uncertainty
of any correlation.

For the first recorded session, the ignored diagnostic workspace contains
`analyze.py`, `analysis.txt` and candidate GRB reconstructions. Re-run the
decoder there with `python -B analyze.py`. The serial measurements bracket
events only approximately. The two settings save messages are bracketed by
presence timestamps 46.122–51.150 s and 91.217–96.168 s. These are firmware
times, whereas the corresponding waveform anomalies start at VCD times
48.918 s and 91.019 s. Use a shared timestamp reference before attributing
an individual malformed frame to a particular flash operation.

### Step 37.5 manual integration acceptance

Use the normal Wokwi Basic project and its verified LittleFS image at
`http://localhost:8180`. Use a disposable configuration. Set up Time,
Date and Text in the automatic sequence, enable the global Waves background,
and give two views distinct foreground colours. Reuse that session through
INT-09 and INT-11, then do INT-10 and run INT-12 last.

| ID | Setup and action | Expected result |
| --- | --- | --- |
| INT-01 | Set Time and Date to inherit the global background. Let the automatic sequence advance. | Foregrounds remain distinct and the shared wave stays in phase across transitions. |
| INT-02 | Use the physical navigation buttons to change views, then wait for the manual timeout. | The selected view appears, then automatic navigation resumes with the same advancing global timeline. |
| INT-03 | Set Text to a local animated effect with visibly different colours and turn off its Global background flag. Visit it twice, then turn inheritance back on. | The local effect starts on each activation. Inheriting again shows the current global phase. |
| INT-04 | With a local background and foreground saved, toggle each global master independently. Turn both off again. | Each master affects only its own layer. The local values return unchanged. |
| INT-05 | Set Text to empty, keep an animated background, and visit Text manually and in the sequence. | Animation remains visible, with no glyphs or stale scroll content. The view remains navigable. |
| INT-06 | Enter long text and enable scrolling with nonzero start/end delays. Try Content with Loop and Extended with Bounce, allowing enough maximum duration to finish. | Loop includes the configured gap. Bounce returns and dwells at the start before sequence advance. Background movement does not determine the dwell. |
| INT-07 | Open the brightness overlay, dismiss it, then open and exit physical Settings. | Both use their own appearance. Normal presentation resumes with the global animation phase advanced. |
| INT-08 | Use the Wokwi presence switch with a short inactivity timeout. Exercise Dim, then Off, and restore presence. | Brightness dims or blanks as configured. Presentation recovers and the global animation resumes at its current phase. |
| INT-09 | Apply a global appearance edit in the browser and a local animated setting in the physical menu. Also Apply an unrelated settings edit during animation. | Appearance edits reach the correct layers. The unrelated edit leaves the current animation and view dwell intact. |
| INT-10 | Wait for Saved on device, record appearance values, restart once, and reload the web editor. | Schema 20 and saved values return. Animations start with a fresh timeline after boot. |
| INT-11 | Draft a global change and a local change, visit another configuration page, then return. Apply once. Make a second draft and Discard it. | Effective summaries reflect pending values. Apply persists the intended changes on the current revision. Discard restores the applied values. |
| INT-12 | Factory Reset last. Complete the normal Wokwi reconnect or provisioning flow if required, then check the display and configuration. | Schema 20 defaults return, with Solid backgrounds, default inheritance and disabled global masters. |

After INT-10 and before reset, collect one authenticated
`GET /api/v1/diagnostics` snapshot during normal operation. Include free
heap, cumulative minimum heap, largest free block, LittleFS used and total,
display/Weather/HTTP stack headroom and NTP status. Record what was running
when sampled. Use the snapshot as an observation for comparison.

### Step 38.2 Wi-Fi display acceptance

1. Start normal Wokwi Basic with disposable fresh storage and the existing
   guest provisioning path. Watch for setup and connection progress, then
   `CONNECTED` and the full address. The status can give way to success as
   soon as verification and credential persistence finish.
2. Follow success through its final characters and short end dwell. Confirm
   the normal display resumes once, and the success text does not repeat.
   Check that NTP, Weather and authenticated REST startup do not depend on
   completion of the matrix scroll.
3. Restart with retained credentials. Ordinary station startup and retry
   continue to use their existing service path. Check normal navigation,
   brightness feedback and the settings menu after dismissal. Use physical
   Step 32 acceptance for real link interruption, SoftAP and station changes.

### Step 38.3 release input acceptance

1. Start Wokwi Basic and confirm normal startup and display sequencing.
   Tap and hold AUX for at least three seconds on the normal display and
   in Settings. Expect button events in serial and no restart or menu
   action. Check that AUX still wakes a presence-blanked display through
   the shared button activity path.
2. Check SELECT navigation, PLUS and MINUS adjustment and repeat, and SET
   entry. Open **Settings → System → Restart**, verify the default NO and
   cancel with SELECT. Confirm that the clock stays running.
3. Change brightness with PLUS or MINUS and promptly confirm Restart
   before the deferred save. Verify from serial that the save was pending
   at confirmation and that the clock restarts with the new value. If the
   ordinary save won the race, retry the pending-save check.
4. Verify the supported web Restart dialog still cancels and, on a
   confirmed request, reports successful restart and recovers the page.
   REST remains the authenticated backend for this operation.

### Step 39.1 Wokwi animation acceptance

From the repository root, open the isolated Basic build and simulator project:

```powershell
code --new-window .pio/step391-build .pio/step391-build/diagram.json
```

Stop the normal simulation first. Start Wokwi from the isolated window and
open `http://localhost:8181`. The normal Step 38 candidate files stay in
`.pio/build`. Use visibly distinct primary and secondary colours and keep
the display visible while checking animation.

| ID | Check |
| --- | --- |
| ANIM-01 | Find all ten effects in the physical and web settings, for global and local backgrounds. Verify long gradient names remain readable. |
| ANIM-02 | Observe Breathing, both travel directions, centred Ripple, staggered Twinkle and Plasma. Check smooth wrapping and use an empty TextView for background-only inspection. |
| ANIM-03 | Change both colours, including an RGBW value. Verify both affect the result. Wokwi simulates the white channel through RGB. |
| ANIM-04 | Use animation brightness 0 and 255. Check black at zero and the brightest configured result at 255 subject to overall brightness and power limits. |
| ANIM-05 | Compare speed 1 and 100 using the documented periods. For Twinkle, compare the rate of individual fades. |
| ANIM-06 | Use a shared global effect across manual and automatic transitions. Toggle inheritance and master override and confirm shared phase continuity. |
| ANIM-07 | Activate a view with its own effect twice and check its local phase restarts on activation. |
| ANIM-08 | Check foreground readability, scrolling, brightness overlay and settings. Check DIMMED and OFF recovery without resetting the global timeline. |
| ANIM-09 | Apply and wait for save, then restart and verify the new ID and colour, speed and brightness values. Check that Discard restores the prior values. |
| ANIM-10 | Run Plasma and Twinkle under normal operation and record display FPS and runtime heap and stack diagnostics. |

### Step 39.2 temperature foreground acceptance

Use the main workspace and `http://localhost:8180` for standard Wokwi Basic.
To reproduce the deterministic fixture, run the following from the repository
root in a disposable PowerShell session with diagnostic overrides cleared:

```powershell
$env:PLATFORMIO_BUILD_DIR = '.pio/step392-fixture'
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-D MATRIX_TEMP_COLOUR_FIXTURE'
pio run -e esp32dev_wokwi
if ($LASTEXITCODE -eq 0) { python -B scripts/prepare_temperature_fixture.py }
```

Close the disposable shell. Open `.pio/step392-fixture` and its
`diagram.json` in a separate VS Code window and start Wokwi there. Fixture web
access is at `http://localhost:8181`.

The labelled fixture controls run left to right in three columns beside the
ESP32. Presence and radar fault remain below the ambient controls.

| Column | Potentiometer | Fault switch |
| --- | --- | --- |
| Ambient light | GPIO34 (ADC1), existing light range | GPIO35 |
| Indoor temperature | VP / GPIO36 (ADC1), 0–50 °C | GPIO27 |
| Outdoor temperature | VN / GPIO39 (ADC1), −20–50 °C | GPIO4 |

Fault switches are healthy at GND and fault at 3.3 V. The outdoor fixture
publishes the GPIO39 sample through the existing Weather task and event,
independently of live Weather retrieval and the indoor controls. Use normal
Basic to smoke-check live Weather delivery. Neither normal Basic profile
uses the fixture mapping.

Hold Outdoors near its midpoint and sweep Indoor between its endpoints, then
hold Indoor fixed and sweep Outdoor. Confirm the other reading stays steady.
Toggle each fault switch separately and check the corresponding placeholder
and recovery. Sweep both pots beyond their first and last default anchors to
check colour clamping. Ambient light and presence controls remain independent.

| ID | Check |
| --- | --- |
| TEMP-C01 | Verify both views use the configured fixed colour and brightness by default. |
| TEMP-C02 | Enable Indoor Temperature-dependent and compare displayed colours with the indoor anchors. |
| TEMP-C03 | Enable Outdoor Temperature-dependent and check the outdoor anchors using the fixture. |
| TEMP-C04 | Move the knob below, between and above anchors. Check endpoint colours while the text retains the actual temperature. |
| TEMP-C05 | Configure distinct colours and thresholds in each view and check independent results. |
| TEMP-C06 | Switch C/F at a fixed knob position. Check unchanged colour, converted anchor labels and preserved canonical thresholds after Apply. |
| TEMP-C07 | Toggle the fault switch or disable the indoor sensor. Check fixed foreground on the placeholder, then recovery and valid zero. |
| TEMP-C08 | Change foreground brightness over an animated background. Check the icon and value match and the background continues. |
| TEMP-C09 | Toggle global foreground master and per-view inheritance. Verify effective global fixed colour and brightness, then restoration of the previous local gradient. |
| TEMP-C10 | In physical Views → Indoor/Outdoor → Foreground → Gradient, edit an anchor temperature and colour. Verify adjacent thresholds bound the temperature editor. |
| TEMP-C11 | Reject duplicate or descending anchors and invalid colours, Discard a draft, then Apply a valid edit. Check schema 21 REST returns Celsius and atomically rejects an invalid five-anchor replacement. |
| TEMP-C12 | Restart after a saved change and verify both gradients. Factory Reset last and verify Fixed mode and the default anchors. |

### Adding a background effect

Add a source module under `src/display/effects/` implementing the registry's
`Render` signature. It receives the existing framebuffer, the complete
effective animation settings and elapsed monotonic milliseconds. Fill the
frame deterministically with no allocation, persistent pixel state or display
task dependency. Apply animation brightness through the existing RGBW scaling.
Declare the renderer and append its stable ID, display name and function to
`EffectRegistry.h`. Keep existing entries in order. The codec, REST metadata,
web selector and physical menu consume that registry. Add focused frame,
speed and edge-case tests in the rendering fixture.

## Step 39.3 weather acceptance

Use standard Wokwi Basic with live WeatherService. Use a disposable copy
for migration and recovery tests. Keep profile credentials out of evidence.

| ID | Check |
| --- | --- |
| WX-01 | Boot a customized schema 21 copy. Confirm schema 22, unchanged original rows and settings, then two Manual rows at zero duration. Reboot after save. |
| WX-02 | Before acquisition verify placeholders. After synchronization compare Dashboard with GET `/api/v1/sensors`. Check humidity, pressure, unit and forecast trend. |
| WX-03 | Step through both views manually. Confirm automatic cycling skips them. Give one a positive duration and set Auto, then restore Manual. |
| WX-04 | Change Pressure Unit from the physical menu and web editor. Confirm immediate matrix and Dashboard conversion on the same sample and persistence after reboot. |
| WX-05 | Check cyan droplet and yellow trend, centered static text, 27-column Bounce and Loop. Verify local and global foreground and animated background inheritance. |
| WX-06 | Disable and restore weather. Confirm unavailable placeholders and recovery. Check invalid PATCH rejection and saved state. Record free heap and Weather task headroom after HTTPS. |

### Step 39.3.2.5 functional acceptance

The reported browser acceptance passed startup, authentication, configuration,
restart, factory reset and conflict recovery. The focused weather location
change followed by a time zone change also passed. For a retest, capture both
PATCH admissions, their operation results and the authoritative configuration
reads. Keep application and persistence evidence separate. See the
[current acceptance scope](PROJECT_STATUS.md#step-39325-asynchronous-mutations-and-resource-serialization)
for resource and filesystem limits and deferred validation.

Operation heap tracing is opt-in via `MATRIX_OPERATION_HEAP_TRACE` and is
off in the normal profiles. Its minimum is system-wide within the measured
window. The weather response body cap is 4 KiB and geocoding retains 16 KiB.
