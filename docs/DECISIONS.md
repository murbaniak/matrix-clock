# Decisions

## D32-05 and Step 39.6 decisions

Close the minimum-heap application code investigation and retain diagnostics.
Reconsider library, framework and SDK investigation only after representative
native evidence warrants it. Keep resource acceptance deferred.

Apply gamma to global brightness after smoothing. Keep the manual range at
5–100% and leave immediate display OFF/ON as a distinct backlog command.
Include gamma in the future portable configuration backup and restore.

These entries describe the checked-in design unless marked as planned.

| Decision | Rationale and consequences |
| --- | --- |
| Standalone Arduino/PlatformIO firmware | The checkout owns rendering, timing and networking. WLED appears in the earlier conversation title. |
| Event queue between service producers and display | Service tasks can wait on network activity while display dispatch and drawing have one owner. |
| Framebuffer with a dedicated LED driver | Views share a drawing API. Physical output uses GRBW, while simulation uses the GRB model. Both use modern ESP-IDF RMT TX. |
| Estimated current limiting in firmware | Brightness and output are constrained in software against the matrix budget. Physical measurements are still required. |
| Versioned JSON plus compiled defaults | Settings are inspectable and validated, with a fallback path for missing or unusable configuration. Stage writes and retain a backup for recovery. |
| NVS for credential records | NVS owns the Wi-Fi SSID and password and stores the administrator credential record. The filesystem image stays shareable without embedded passwords. |
| Shared filesystem hook with separate inputs | Both profiles package shared gzip web assets with separate default configurations. The hook validates source fingerprints, partition geometry and verified image hashes. |
| Dual OTA with larger application slots | Both profiles use the framework's `min_spiffs.csv` for two 1,920 KiB slots and a 128 KiB configuration filesystem. NVS and core dump partitions retain their addresses and capacities. |
| Operational diagnostics | Step 39.4.5a.8 records the removal of Basic, Extended and Full diagnostic levels, `DiagnosticsConfig.h`, embedded regression tests and their hooks and startup paths. Standard application execution is unconditional. Keep PowerOnSelfTest, serial and REST health reporting, heap and task stack monitoring, configuration heap diagnostics and independent host tests. Both optional heap tracing flags default to disabled. |
| Weather and device location | Keep postcode resolution independent of provider selection. Pass one revision-tagged result to the Arduino configuration owner. Keep HTTPS and weather scheduling on the weather task. Require NTP and validate both endpoint chains with the ISRG root bundle. |
| Coordinate LED transmission around flash writes | Accept brief pauses in physical animation during persistence while logical rendering continues. Refresh physical output after the resume holdoff. See [LED transmission and flash coordination](ARCHITECTURE.md#led-transmission-and-flash-coordination). |

## Step 26 input decisions

InputController maps gestures on the display task through the existing dispatcher. Manual and
automatic advancement share a transition. The original placeholder used the exclusive modal lifecycle, with dismissal restarting
at the first automatic entry. Step 27.1 replaces that settings-specific behavior.

Step 26.1 keeps automatic and manual eligibility in one ordered sequence. Enabled entries
with zero duration were manual-only under schema 3. Any manual selection uses the display-level one-shot
timeout. Manual timeout expiry restarts automatic cycling at the first enabled entry
with a positive duration.

Step 26.2 composes RGBW appearance and two relative brightness levels into each view's
configuration. The display task owns the full-frame background clear. The existing global
brightness and power-limiting path applies to the rendered frame.

Step 26.3 shares glyph measurement, viewport clipping and a time-based horizontal scroller
across consumers. Legacy marquee speed and spacing map to generic loop configuration
during migration. All scrolling starts with the content's left edge visible and
applies only when content overflows. Schema 5 uses one presentation model for all views.

Step 26.4 keeps manual brightness and automatic correction independent. PLUS/MINUS
use short press and repeat, with five- and ten-percentage-point increments respectively.
The overlay freezes sequence timing without stopping event dispatch. The Arduino loop
debounces persistence for five seconds after the last value change and applies a
field-level patch through ConfigurationManager. A temporary AUX long press reboots
the device so persistence can be verified in the same Wokwi session. The shortcut
uses the normal save schedule and is slated for removal during final development.

## Physical settings menu and system operations

The physical menu uses static definitions, bounded navigation, and the existing display
modal and scrolling infrastructure. It resumes the suspended view and timing on exit.
Step 27.1 established navigation and Exit. Menu navigation, rendering and display
restoration passed manual Wokwi validation. Step 27.2 added ConfigurationManager
transactions for the initial editable leaves.

The physical menu focuses on essential operational settings. Advanced settings will
use an API-first design with application services and a versioned REST API. The embedded
HTML, CSS and vanilla JavaScript client will use the same API available to potential
mobile and home automation clients.

Step 27.3.1 replaces schema 8's two enablement flags with a schema 9 mode per view.
All 19 manual checks of these changes passed.
This gives the physical menu and future REST API one availability setting. A
targeted AUTO change appends a missing slot with its compiled default duration and
defers the slot and the mode together. Existing sequence order, durations, and
repetitions are preserved. Registered views continue receiving events in every mode.
A disabled legacy view becomes OFF. An enabled legacy view with no enabled positive
slot becomes MANUAL. Repeated legacy slots with mixed flags share the migrated mode.

Both clock formats use the same stationary numeric layout. 12-hour conversion is
presentation-only and retains the separator animation.

Restart and Factory Reset run on the configuration owner task for reuse by future
application interfaces. Restart flushes confirmed writes. Factory Reset confirms on
a fresh SET hold with YES selected, then uses a durable NVS marker so boot can
finish interrupted cleanup before stale configuration or credentials are used.
Compiled profile defaults remain authoritative. Reset preserves unrelated storage
and blocks normal writes until partial cleanup is complete.

## Step 27.2 editor decisions

Static bindings supply editor constraints and optional reversible display-task previews.
The production bindings use draft-only editing. Confirmation defaults to NO and
dispatches its action only after the configured SET gesture. Step 27.3 replaced
the temporary validation bindings with production menu items.

ConfigurationManager applies typed patches using a compare against the original
property value. Unrelated changes remain intact. The Arduino loop owns validation,
application and saving. The menu uses request IDs for asynchronous completion, and
an accepted transaction survives menu dismissal. The same owner API can serve a
future REST handler. The optional amber editing color is additive to schema 7. The
Step 27.2 implementation passed manual validation.

Agreed future behavior

- When presence has dimmed the display, restore brightness and execute the assigned action.
- When presence has switched off the display, wake it and consume the entire initial gesture.
- Settings mode overrides presence-based dimming and switch-off.

The available history establishes these choices and the planned levels. It leaves the full alternatives considered and the precise test-to-level mapping open.


## Step 27.5 named configuration colours

One immutable configuration palette maps names to exact RGBW values and defines
canonical names on save. `white` uses the dedicated channel and `rgbwhite` uses
the RGB channels. Parsing is case-insensitive and existing hexadecimal input
remains compatible. Canonical output uses `cyan` and `magenta` for their alias
pairs. Schema 9 stays current. Rendering receives the same typed RGBW data. All eight manual acceptance tests passed.


## Step 27.6 visible view duration

Timing stays in DisplayEngine. Schema 10 adds per-view timed, content and
extended policies and uses the existing automatic slot and global manual
timeout as bases. Only scrolling text defaults to extended. Completion is
an activation latch backed by the generic scroller and rendered frames.
An endpoint skipped by a delayed frame is drawn and held for the configured
visible end delay before completion. Loop completion requires full visible
coverage of the original content. Step 31.4.4 records that coverage cumulatively. Safety deadlines bound content
that changes continuously or whose rendering cannot keep up with its scroll speed.
All 17 manual acceptance tests and the separate settings inactivity check passed.


## Step 28 ambient measurement

A dedicated bounded sensor task owns BH1750 I?C traffic so a faulty bus cannot
stall rendering, buttons, networking or configuration saves. Availability and
reading validity remain separate. Every valid sample updates the retained event,
including equal values and zero. The first valid reading confirms recovery.
The Wokwi pin-driven provider is simulation-only. Brightness mapping remains
Step 29. Step 31.1 uses MAX6675 for indoor temperature.


## Step 29 automatic brightness

Keep calculation on the display task and independent of the sensor driver. Filter
by sample timestamps with separate rise and fall time constants. Map filtered lux
through the configurable logarithmic curve and compare quantized candidates to the
accepted target. Apply explicit changes and configured endpoints regardless of
hysteresis. Preserve a fresh target during temporary read failures, then use a
correction-independent fallback. Continue using the existing transition and power
limiter. Schema 12 preserves user controls and replaces the previous level-based
automatic policy with factory calibration and fallback defaults.

Step 29.1 aligns automatic correction to a ten-point button grid from 20% to
200%. Schema 12 still accepts every integer in range, preserving off-grid values
until a button adjustment. Boundary gestures keep feedback and leave persistence
unchanged.


## Step 30.1 presence acquisition

Use a bounded read-only parser for standard LD2410C reports. The service
leaves sensor sensitivity, gate configuration and detection settings in place.
Share recovery and event logic between the UART and the Wokwi switches.
Schema 13 keeps the sensor enabled setting and replaces the dormant presence
configuration with explicit acquisition settings and future display policy.


## Step 30.2 presence policy

Apply presence as a display restriction after the normal brightness transition
and before power limiting. Missing or stale reports keep the display active.
Use a separate OFF pause that hands off to the existing menu and overlay pause
accounting. Presence transitions do not write configuration.
Production defaults to 300000 ms and Wokwi to 30000 ms. Existing schema 13
configurations keep their saved timeout.


## Step 30.2.1 appearance consolidation

Use one nested appearance shape in schema 14. Decode legacy flat appearance
only during migration. Compose one typed appearance configuration and reuse
the existing presentation renderer and colour codec. Views and overlays keep
their individual lifecycle and sequencing responsibilities.


## Step 30.3 button wake and interaction overrides

Set a wake-only route for the initiating button when the display is blanked.
Keep that route for the whole gesture and replace it on the next press.
Route overlapping gestures independently so another button can act after wake.
Use a single interaction override for settings and brightness feedback.
Restart the inactivity period when their combined visibility ends during
fresh absence.


## Step 30.4 sensor configuration menus

Expose user-level presence policy and acquisition enablement through the
existing settings transaction flow. Keep advanced sensor and brightness tuning
in JSON. Show ambient illuminance from retained events using the existing
read-only menu presentation.
Reuse the existing sensor recovery and automatic brightness fallback paths
after confirmed enablement changes.

### Step 31.1 indoor temperature acquisition

Use the MAX6675's read-only serial protocol directly, with no additional driver
dependency or SPI bus allocation. Keep CS high between reads and allow at least
250 ms for conversion, above the data sheet's 220 ms maximum. Decode the
0.25 ?C data field, reject open-thermocouple and invalid fixed bits, and ignore
the final high-impedance bit. Keep simulation at the measurement boundary so
both profiles share the same event and recovery logic. Schema 15 adds an
independent temperature acquisition configuration. Migration from schema 14
adds defaults for that sensor and preserves existing settings.

### Step 31.3 temperature preferences

Store the global unit at `display.temperatureUnit` in schema 16. Migration
chooses the prior indoor preference when the two legacy preferences differ.
Keep the clock preference at its existing path. Both format changes use the
existing confirmed settings result and deferred save. Present temperature in
the selected unit at render time using the shared conversion, while keeping
acquisition and weather events in Celsius. The live settings view reports
OFF, UNAVAILABLE, INVALID or STALE and formats valid values with an explicit
unit. Freshness remains owned by the acquisition service.

### Step 31.4.2 coalesced presence transitions

Keep one retained, replaceable presence event. Record interval identity at the
producer, before pending replacement can discard an intermediate transition.
The generation wraps and is compared for equality, with the absence timestamp
also part of interval identity. Keep the counter across sensor restarts within
the acquisition task. The display owns button and interaction-override
renewals and compares their ages with the producer timestamp using unsigned
monotonic elapsed time. The 24-byte snapshot fits the existing 64-byte payload
capacity and requires no additional queue allocation. Configuration remains schema 16.

### Step 31.4.3 shared measurement expiry

Use the retained state already owned by the display dispatcher as the expiry
state. Process queued measurements first, then age retained values. A fresh
replacement takes priority over expiry of the previous value. Ignore stale
updates older than a retained valid measurement and repeat expiry of the same
snapshot.
A stale measurement establishes that the data expired. Task liveness diagnosis
and recovery remain separate work. No measurement state is persisted. Keep normal producer failure and recovery
logic, the 64-byte event payload capacity and configuration schema 16.

### Step 31.4.4 loop completion

Use a display-owned bitset to retain disjoint groups of presented content
columns. The previous contiguous prefix discarded displayed columns after
the first missing interval. Count both visible copies when wrapping and
exclude gap pixels. Retain the original activation latch, duration policies
and safety deadline. Allocate the tracker once in the display engine so
rendering needs no heap allocation.
The coverage bound is 255 glyphs at up to five columns plus 254 one-column
spaces. The configured text limit is in bytes, so multibyte glyphs cannot
exceed this bound. Existing composite paths are narrower, including the
four-run temporary overlay at up to 767 columns, the settings buffer up to
377 columns, and normal clock, date and temperature composites.

### Step 33.2 configuration ownership

Use one request/result slot with explicit ownership transfer. A pre-claim
timeout cancels the request. A claimed timeout leaves the request alive until
the owner finishes and is reported as outcome unknown. The owner suspends
the slot before restart/reset and prevents queued requests from mutating a
reset configuration. Preserve property-level menu conflicts and compare
global boot-scoped revisions for typed cross-task edits. An unchanged edit
keeps its revision and save deadline. Persistence alone does not advance it. Keep transport,
Merge Patch parsing and credentials out of the mailbox.

### Step 33.3 persistence memory

Measure the canonical JSON document before allocating output. Saving keeps
one pretty-printed byte buffer until the write completes, so validation and
serialization still finish before a destination can be truncated. Verification
keeps only the expected compact byte buffer and compares each byte as the
reloaded configuration is serialized, using the same codec. The 16 KiB
file limit applies to measured output and input. Staging, promotion, backup
recovery and factory-reset ordering retain the existing storage paths.

### Step 33.4.1 administrator verifier

Step 33.4.2 supersedes the provisional PBKDF2 verifier. Version 2 stores
the mbed TLS SHA-256 digest of the 16-byte random salt followed by the
password bytes. Each rotation generates a fresh salt. Verification compares
the 32-byte digest in constant time. The 49-byte blob remains separate from
the Wi-Fi record. Version 1, other unsupported versions, wrong sizes and
NVS errors fail closed. Factory reset clears obsolete records.

SHA-256 keeps per-request Basic authentication work small. A unique salt
prevents reuse of precomputed results across records, but fast hashing makes
offline guessing cheap if NVS is copied. The server-wide cooldown limits
online attempts only. Deploy on trusted local networks only and use a strong,
unique password. Plain HTTP Basic exposes credentials to interception and replay.

The administrator default is `admin` in both profiles and has no stored
verifier or startup cost. Custom updates use two private NVS blob slots and
a selector. This keeps the previous record active while the new record is
written and read back. Failed selector writes attempt to restore the previous
selection. Physical flash failures that also prevent recovery are outside the
host failure-injection guarantees.

### Step 33.4.2 REST mutations

Use the canonical schema 16 serializer as the merge target and existing
decoder and validator for the candidate. Maintain only a writable-path
allowlist. Release the patch, candidate document and decoder scratch
before the existing typed edit allocates its validation state. Route
password writes through the same owner mailbox and reset barrier while
preserving the independent NVS operation and empty success response.

### Step 34 web interface resource constraints

Reuse the existing HTTP server and REST routes. Stream static assets
from LittleFS through bounded buffers. Keep complete web assets out of
ESP32 heap. Render the UI and edit configuration in the browser.

Keep browser polling requests from overlapping. Use lightweight status
endpoints for periodic polling and fetch full configuration when needed
for editing or reconciliation. Measure the interface's incremental heap,
largest free block, task stack headroom and LittleFS use during Step 34.
The Step 33.5 measurements establish a baseline for those checks.

Use a responsive, same-origin SPA with vanilla HTML, CSS and JavaScript.
Keep the first release dark with semantic theme properties. Page drafts
stay in browser memory and use explicit Apply and Discard with the existing
If-Match workflow. Reuse native Basic authentication. Production REST and
web delivery remain disabled during development. See the
[approved Step 34.1 design](WEB_INTERFACE.md) for the static routes and
configuration coverage.

### Step 34.4 configuration write coverage

Extend the explicit owner-side PATCH allowlist for the agreed
user-configurable fields. Include display sequence and brightness curve,
foreground and background color and brightness, supported view and
overlay settings, user-entered location inputs, and other supported
editable fields in the design inventory. Preserve read-only, derived and
internal fields. Keep network configuration read-only in Step 34 and
defer Wi-Fi provisioning to Step 35.

Use the existing endpoint, schema 16 and configuration owner. Retain
validation, revisions, runtime handoff, restart-required tracking and
persistence. Step 34.4.1 implements and independently validates this
coverage before Step 34.4.2 builds the editor.

#### Step 34.4.1 application timing

Arbitrary sequence replacements apply at restart. Keep live AUTO appends
against the running sequence and check that an AUTO mode change is viable
with both the running and saved-to-be-applied configuration. View appearance,
duration policy and overlay changes apply through startup. The brightness
curve updates through the existing display-owner policy handoff. Location
inputs update through the existing weather owner and invalidate the previous
resolution generation.

### Step 34.4.3.1 display application

Reuse the SettingsUpdated event and the configuration owner's snapshot lock
to deliver Display changes. The display task reads the latest revision into
one static scratch configuration and mutates views and sequence outside the
lock. The existing brightness policy and manual adjustment paths remain
separate. Service restart metadata still compares against startup services.

### Step 34.4.3.2 DateTime and web capacity

The DateTime task consumes the latest accepted DateTime settings using the
existing configuration snapshot lock. Timezone edits leave native SNTP
running. Effective server and interval edits restart native polling once
when connected so an already queued poll cannot retain the previous delay.

The Wokwi pre-build check enforces a combined 72 KiB web asset budget and
reports each file's size. This replaces per-file caps and leaves the
128 KiB LittleFS partition and configuration storage safety checks in place.

### Step 34.4.3.3 live Weather and Sensor policy

Read Weather policy and location together from the configuration owner.
Use a Weather epoch to invalidate observations on location input or
enablement changes, while retaining the location generation for geocoding
persistence. Use existing completion timestamps for dynamic request
intervals. Reuse the sensor and display policy handoffs.

### Step 34.4.4 schema 17

Use a bounded 63-byte UTF-8 location search term and the first valid
country-matching result in Open-Meteo provider order. Migrate existing
postal code bytes and retain accepted coordinates. Store regional display
formatting on DisplayConfig and retain timezone on DateTimeConfig.

### Step 34.5 web administration

Administration remains within the System page (D1, finalized in Step 34.5.1). Its immediate
password, restart and factory reset actions share the existing authenticated
REST routes and browser request scheduler. Global browser drafts must be
resolved before password change or restart and discarded before factory reset.
The configuration owner still coordinates accepted configuration persistence
and prepares system actions.

Password change uses native HTTP Basic reauthentication through a protected
page reload. Restart recovery compares the configuration ETag boot portion
and refreshes runtime data after a new boot. Factory reset can require manual
reconnection at a different address and authentication with the default
credentials. The browser sends each confirmed action once and treats a missing
response as an uncertain outcome.

Step 34.5.1 temporarily raises the Wokwi combined web asset cap from 72 KiB
to 80 KiB so the refined System UI can ship in the normal LittleFS image
before the Step 34.6 storage evaluation. The LittleFS partition remains
131,072 B.

### Step 34.6.2 verified Wokwi gzip packaging

The Step 34.6.1 evaluation selected gzip level 6 for Wokwi static assets
and retained the 128 KiB LittleFS partition, OTA slots, NVS and core dump.
Package only gzip assets with the uncompressed schema 17 configuration.
Replace the temporary 80 KiB source cap with a 32 KiB compressed cap and
report source sizes. Production uses its existing filesystem workflow.

The packer stages the expected files in a disposable directory and verifies
the candidate size, packer diagnostics, exact extracted file set and bytes,
and decompressed source bytes before replacing the normal image. The verified
image fingerprint includes the packaging recipe, tool and geometry.
The HTTP task retains the authenticated allowlist and 1,024 B streamer.
The browser handles decompression.

## Step 35 Wi-Fi provisioning and recovery

The existing NVS Wi-Fi record is the sole SSID and password authority.
Schema 18 removes SSID and channel from configuration. The station
selects its channel automatically. Migration never imports an SSID
from LittleFS into NVS.

The existing Wi-Fi task owns normal reconnects and provisioning.
Missing credentials request provisioning. A network outage with stored
credentials keeps retrying normally. The portal will request activation,
submit one temporary candidate, observe status, or cancel. Verification
requires the candidate SSID and a station IPv4 address. The application
owner commits verified credentials through CredentialStorage, serialized
with factory reset. The prior record survives cancellation and failed
verification. Provisioning expires after ten minutes without activity.
Auto-submission of the open Wokwi guest credential is limited to the
simulator and uses the same verification and NVS commit path.

Step 35.2 adds the WPA2 `MatrixClock-XXXX` access point and captive
portal at `192.168.4.1`. The session uses a random password available
through an internal snapshot for Step 35.3. The companion page is
packaged as one gzip asset in both profiles. It counts toward the
existing 32 KiB compressed asset cap. Provisioning confirmation uses
an eight-second grace period to show the assigned station address.

Step 35.4 adds authenticated station changes alongside physical
provisioning. The station handler accepts one bounded request through
the existing system-operation gate. It separates HTTP acknowledgement
from candidate verification and persistence. The browser uses the
operation ID to confirm the result, and never retries credential
submission after losing connectivity. Production REST activation
is completed in Step 35.5.

Step 35.5 uses the same authenticated listener and verified gzip
asset set in both profiles. Each profile retains its own schema 18
configuration input. Production Basic serves web administration and
station configuration on the trusted network, and enters SoftAP
provisioning with empty Wi-Fi NVS. Only Wokwi supplies a synthetic
guest candidate. Step 39.4.5a.8 supersedes the regression-only startup behavior.

## Step 37.1 background and appearance design

Design closed with Step 37.3 acceptance.

The display task renders the active view's background directly into the
existing framebuffer before drawing foreground content. Overlays keep
their own appearance and output path. The final frame still goes through
the existing display brightness and power limiting.

Each normal view independently inherits the global foreground and
background when its corresponding Global flag is set. The corresponding
global Enabled flag overrides all local choices without changing their
stored settings. Empty TextView provides background-only display. Step
37.3 renders solid backgrounds and reserves animation configuration.
Step 37.4 owns animation algorithms, speed semantics and lifecycle.

## Step 39.4 AUX, Copyright and firmware identity

- Treat each gesture as an independent assignment and reject stale input
  by configuration generation. Keep weather refresh, brightness mode and
  restart on their existing scheduler or transaction paths.
- Keep temporary views and runtime display, cycling and background toggles
  outside persistent view policy. Preserve the underlying presentation
  state when showing a temporary view.
- Reuse TextView for Copyright and allow normal view editing around its
  protected text. Keep legacy migration defaults separate from current
  factory defaults. Defer a physical AUX configuration menu.
- Keep firmware identity in the root `VERSION` file and compile it into
  the existing reported version string. Retain POST, runtime diagnostics,
  optional heap tracing and host tests after removing embedded test levels.

## Step 39.3 weather forecast and migration

Use the observation timestamp plus three hours. Interpolate only when
two adjacent forecast hours bracket the target. This keeps the horizon
constant for quarter-hour readings. Discard the forecast array after parsing.
Current pressure remains usable when the forecast is absent or malformed.

Schema 22 expands sequence capacity from 32 to 34. A full schema 21
sequence can therefore retain all repeated IDs and durations and still
receive both zero-duration Manual rows. Earlier schemas retain the 32-row
input limit. The settings event still fits its original 64-byte payload.

### Step 39.3.2.5 asynchronous mutations and asset capacity

Serialize the measured allocation-heavy paths with one scheduler permit and
keep system persistence outside the HTTP admission deadline. Retain one
asynchronous mutation slot and separate PATCH and system terminal records.
Reboot requires successful persistence or reset, and recovery after a committed
reset failure remains with the boot journal.

Raise the compressed asset cap to 64 KiB within the existing 128 KiB LittleFS
partition, retaining the 16 KiB configuration limit. The current footprint
was accepted. Revisit a 256 KiB partition or further heap optimization when
measured needs justify either change.
