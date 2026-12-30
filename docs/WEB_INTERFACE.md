# Embedded web interface design

## Display runtime controls

**System → Administration → LED matrix test** provides Start and Stop with a
choice of the full sequence or an individual pattern. The full sequence runs
once and resumes the paused presentation automatically.

| Order | Pattern | Duration |
| ---: | --- | --- |
| 1–6 | Red, green, blue, white, checkerboard, inverse checkerboard | 2 s each |
| 7 | Horizontal moving bar | 200 ms per row, 1.8 s total |
| 8 | Vertical moving bar | 100 ms per column, 2.7 s total |
| 9 | Serpentine pixel chase | 50 ms per pixel, 12.15 s total |
| 10 | Brightness ramp | 5 s |
| 11 | All LEDs off | 2 s |

Individual selections repeat until stopped or until the 120-second safety
timeout. Fixed lit patterns use the existing power-on self-test (POST)
brightness, and the ramp independently requests 0 through 255. Test rendering
bypasses manual and automatic brightness, gamma and presence restrictions,
while retaining the existing current limiter and flash write protection.
The test requires an enabled display. A non-temperature modal blocks test
start and ends a running test when activated. A temporary temperature view
can pause and resume around the test.

Any supported AUX gesture (short, long or double press) can be assigned
**LED matrix test** to start the full sequence or stop an active test.
Test commands leave configuration drafts, revisions and persistence alone.
The AUX assignment uses existing schema 25 configuration.

**Display → General → Display behavior** places **Display enabled** on the
left, below its label, and **Manual view timeout** on the right, with aligned
helper text. The checkbox caption reads **Applies immediately**. The checkbox
operates independently of Apply and Discard. The Web UI follows the device
snapshot after AUX changes, and subsequent AUX toggles use the same device
state as Web commands. OFF ends an active LED matrix test and ON resumes
normal presentation. Existing non-temperature modal exceptions still apply.
[REST commands](REST_API.md#display-runtime-commands)

Routine polling previously set `activeRequest`, which rendering treated as
a command lock and repeatedly disabled the controls. Ordinary reads now
retain the authoritative snapshot and use separate command admission rules.
One runtime command can be reserved while a read is in flight. Its eligibility
is rechecked before transmission, preserving overlap protection. An uncertain
outcome triggers status recovery through existing reads without blind replay.
Controls retain their DOM identity and keyboard focus during ordinary reads,
and properties are updated only when their values change. The correction
uses the existing polling mechanism and timers.

## Shared status bar

Every page uses one bottom status bar with a consistent minimum height,
responsive expansion, status text on the left and contextual actions on
the right. A resize observer measures the rendered height to reserve
clearance for page content and scrolling.

A bounded collection uses keys from the known message sources. From highest
to lowest, the eight priorities are critical, error, validation, progress,
pending, information, runtime and normal. The most recently published
message wins ties. One expiry timer removes messages independently, even
while hidden. Transient errors expire after 10 seconds and transient
success or information after 5 seconds. Persistent messages remain until
their conditions resolve.

Operation feedback, progress, recovery, persistence and runtime status
are global. Editor validation, conflicts and unsaved edits are scoped to
their page. Failures use human-friendly guidance. LED test status appears
while active, with a “last reported” qualifier for stale snapshots outside
the existing display polling scopes. The bar uses existing polling and
backend responses.

Step 34.1 approved design. Baseline `552703a33997113ab63e5ca2bb2b274794ef3a07`
was clean on `main` and matched the tracking ref and live GitHub `main`.
The [REST contract](REST_API.md), [OpenAPI](openapi.yaml), and
[configuration reference](CONFIGURATION.md) remain authoritative. This design
does not change firmware, schema 16 or the REST contract.

## Application and asset delivery

Build one responsive SPA using HTML5, CSS and vanilla JavaScript. Use system
fonts, native controls and small inline SVG icons where needed. Desktop can use
side navigation, with a compact menu at tablet and phone widths. Use visible
focus, labeled inputs, keyboard-operable controls, readable contrast and
status text that does not rely on color. Advanced options start collapsed
within each section. Define dark-theme colors as semantic CSS custom properties
in a theme block separate from layout and component rules. Light theme and a
selector are deferred. Future theme preference can live in browser
`localStorage`, outside device configuration.

Start with the existing Wokwi filesystem source. No frontend build, CDN,
framework or package manager is needed.

```text
data_wokwi/
  config.json
  web/
    index.html
    styles.css
    app.js
```

Use explicit same-origin GET routes for the shell and two assets, with hash
navigation inside the SPA. Map these fixed URLs to files under `/web/`.
Do not expose arbitrary LittleFS paths or configuration staging files.
Authenticate before opening any asset, use the correct MIME type, and
stream one file through a reusable bounded request buffer with cleanup on
send failure. The existing server reserves ten URI handlers for ten REST
operations. Step 34.2 must allow the three specific static routes in that
same server. No additional task, service or configuration authority is
required. Keep production REST and web delivery disabled.
[Listener setup](../src/services/RestDevelopmentServer.cpp)

Use the existing PlatformIO data directories and flash manifest. Step 34.6.2
generates gzip-only Wokwi assets in build staging and detects stale images
on normal builds. Explicit `pio run -e esp32dev_wokwi -t buildfs` generates
and verifies a fresh package. Ordinary application OTA does not update LittleFS.
Flashing a new full filesystem image replaces the partition, including saved
settings. Treat an image replacement as a separate development deployment action
and verify shell/API compatibility across releases. Factory reset stages and
replaces only the configuration paths, preserving `/web/`. Verify asset
availability after reset during Step 34 integration.
[Filesystem hook](../scripts/prepare_filesystem.py) ·
[Reset storage](../src/config/ConfigurationStorage.cpp#L1251) ·
[Development commands](DEVELOPMENT.md)

## Navigation and current API coverage

System → Diagnostics groups resource and LittleFS usage, display and flash
statistics, power estimates, and service diagnostics. Its existing page-scoped
polling and manual Refresh use the relevant runtime routes. The Network page
shows association statistics alongside station information.

Display → Brightness puts the **Automatic brightness** checkbox on its own row.
Unchecked selects manual mode and checked selects automatic mode. A separator
precedes equal-width manual and gamma sliders, which stack on narrow screens.
The manual slider is disabled in automatic mode and retains its value. It uses
5–100% with five-point increments and preserves valid saved off-step integers
until interaction. Gamma is editable in both modes at 1.0–3.0 in 0.1 steps,
with 1.0 shown as Off. Both readouts follow the browser draft and Apply submits
it through the existing PATCH flow. Discard restores the device values.
The read-only Automatic correction and Effective output are below the sliders.
Effective output reads the existing scoped Display runtime snapshot, including
on manual Refresh, and updates in place independently of the configuration draft.

**Live** means the existing PATCH path accepts the value and hands it to
the running owner. **Restart** means PATCH accepts the value, but startup
applies it. **Read** means GET exposes the setting and the initial UI presents
it read-only. Show unavailable status explicitly and preserve all untouched
values. The firmware remains the authoritative validator.

| Page and section | Existing data and controls | Coverage limits or advanced fields |
| --- | --- | --- |
| Dashboard | System GET gives device name, firmware, profile, uptime, Wi-Fi connected and IPv4. Display GET gives normal view ID or null, sequence/manual/modal mode, brightness mode, effective output level, presence restriction and overlay flag. Sensors GET gives indoor and weather Celsius, humidity, mean sea-level pressure, three-hour pressure trend, lux, moving/stationary signals, status and sample age. Navigation POST requests next view. Config headers provide persistence and restart-required state. | No device clock, RSSI, runtime SSID, live configured brightness target, actual sequence entry index or LED preview. Show the effective level from Display GET and configured manual/automatic values from config. Handle navigation conflicts without changing configuration. |
| Display → Brightness and sequence | **Live** brightness mode, manual percentage, gamma, manual view timeout, curve and sequence array. | Advanced brightness policy fields are read-only. |
| Display → Views and overlays | **Live** view modes, appearance, duration policies, date format, icons, text content and overlay settings. | Place duration and content tuning in collapsed advanced sections. Regional presentation controls are in Display General. |
| Sensors | **Live** ambient and indoor temperature enable flags, plus presence enable, inactivity timeout, inactive mode and dim percentage. **Read** live values, validity and age via Sensors GET. | Sensor sampling, retry, staleness and failure tuning are configuration reads only. Preserve unavailable and disabled values as distinct states. |
| Services | **Live** temperature unit, 12/24-hour format, colon blink and country/postal inputs. **Live** timezone, NTP servers and sync interval. **Live** weather settings. | One to three NTP slots are accepted and three are returned. Resolution is asynchronous. |
| Network | **Read** connection and IPv4 from System GET and configured Wi-Fi parameters from Config GET. | Wi-Fi configuration stays read-only until Step 35. Label the SSID as configured. Passwords, provisioning and recovery stay in Step 35. |
| System | **Read** device configuration, identity and firmware, heap, largest free block, LittleFS usage and available task stack headroom. Use password, restart and factory-reset POSTs. | Device name has no REST write path. Use explicit confirmations for restart and reset, with reset explaining loss of settings, Wi-Fi credentials and administrator password. Diagnostics can report unavailable values. |

Use the [REST writable-property mapping](REST_API.md#configuration-patch-properties)
to select supported editor paths and show whether Apply takes effect live or at
restart. The server validates each leaf and the whole resulting configuration.

## Configuration transactions

Keep a server snapshot and its ETag, an editable browser draft and dirty
paths per page. Show explicit Apply and Discard. Navigation retains drafts.
Build an object-shaped merge patch containing only supported changed fields
owned by the current page. Leave unknown and unchanged properties out.
Replace an edited array as a whole only where its path is writable. Send
one PATCH with the original strong ETag and the exact
`application/merge-patch+json` content type. Keep drafts on failure.

Keep the mutation busy through admission, polling and reconciliation.
After `applied`, reconcile with the exact applied revision or a newer
authoritative revision. After five seconds of active reconciliation,
defer reconciliation to ordinary configuration polling. Preserve
outstanding drafts and keep Apply blocked until reconciliation resolves.
A stale baseline disables Apply with a refresh or reload reason. Revision
conflicts, boot changes and ambiguous results preserve drafts for review. A location-only resolution can safely
rebase a draft. If it invalidates an unsent queued mutation, the browser
preserves the edits and asks the user to Apply again. The browser never
automatically replays a mutation.

Show independent indicators for unsaved browser edits, request in progress,
pending/saved/failed persistence, restart required, external configuration
changes and device unavailable. An accepted PATCH may still be pending or
fail to save. Poll the persistence headers at the accepted revision while
the save or known retry is active. A different ETag during polling is an
external change when a local draft is present. Keep browser validation to
input types, documented constraints and clear feedback. Use the server's
structured error message without assuming per-field errors.
[Merge Patch and persistence](REST_API.md#configuration-updates)

### AUX and Copyright

**Display → General → AUX Button** shows independent Short press, Long
press and Double press selectors. Each offers all 13 actions. The target
selector appears only for Select view and lists Time, Date, Indoor
Temperature, Outdoor Temperature, Humidity, Pressure, Copyright and Text
in that order, regardless of view mode or sequence membership.

The editor reads the canonical configuration. Apply sends only changed
gesture assignments, each as one `{action, viewId}` pair. Select view
requires a target. Other actions clear the target. Reload and Discard
repopulate the draft, and the existing asynchronous PATCH, ETag, polling
and location-only revision handling apply. Older firmware without AUX
hides the section. Copyright text is read-only in the view editor.

## Appearance controls

Changing the temperature unit transforms editor presentation while
preserving canonical Celsius thresholds. Inactive gradients retain their
settings and use the effective fixed foreground colour.

Reuse a shared appearance form for normal views and overlays. Accept
palette names and eight-digit `#RRGGBBWW` input. Pair a native RGB picker
with an independent 0–255 white channel. Parse the four channels together
from hex input and preserve white when updating RGB. Show independent
foreground and background brightness controls (0–255), separate from
global brightness percentages. Include alignment, overflow, scroll mode,
speed (1–65,535 pixels/s), start/end delays (unsigned ms) and gap
(0–65,535 px), plus applicable per-view text/icon/format and duration
controls. Preserve unchanged palette names and values in the draft.
Render browser controls and swatches without reproducing firmware fonts,
scrolling or matrix graphics. Appearance and scrolling content apply live. [RGBW codec](../src/config/ConfigurationColor.cpp) ·
[Appearance rules](CONFIGURATION.md#view-and-overlay-appearance)

## Sequence and curve editors

Keep sequence rows separate from the eight registered view definitions
(`time`, `date`, `indoor`, `outdoor`, `text`, `humidity`, `pressure`, `copyright`). Provide add, remove
and accessible up/down controls with per-row `id` and `durationMs`.
Schema 24 accepts 1–34 ordered rows and repeated IDs. Duration is an
unsigned 32-bit millisecond integer. There is no per-entry enable flag.
Zero duration leaves an eligible row selectable manually and skips it in
automatic sequencing. OFF suppresses sequence navigation. AUX can
temporarily select an Off view. MANUAL skips automatic
selection and can appear through a fallback when unlisted. At least one
view must be available and each AUTO view needs a positive-duration slot.
Changing an absent view to AUTO may append a default row, subject to
capacity. Adding an entry never creates another view instance.

Show the sum of configured row durations and optionally the base sum for
eligible automatic rows. Label these as configured totals. Actual cycle
time depends on timed/content/extended view policies, scrolling
completion, and presence or modal pauses. The proposed time/date/time/
indoor/outdoor/time/scrolling example has seven rows and a configured
total of 49 seconds. Send the complete sequence in one PATCH. The display task replaces the active
sequence and preserves a matching occurrence and its dwell where possible.
[Sequence rules](CONFIGURATION.md#view-availability-and-display-sequence)
· [Startup sequence](../src/main.cpp#L335) · [Selection](../src/display/DisplaySequence.cpp#L48)
· [Duration policy](../src/config/ViewDurationConfig.h#L13)

The curve table uses 2–16 points with editable finite nonnegative lux,
strictly increasing lux and non-decreasing integer brightness 0–100%.
Rows can be added or removed within those limits. Use a small browser SVG
with a `log1p(lux)` horizontal axis labeled in lux and a percent vertical
axis. Join points in transformed space and clamp outside the endpoints,
matching the firmware base curve. Distinguish this curve from the
filtered, corrected, limited and power-constrained output. Restore the
ten documented factory points into the local draft and require Apply.
Send the complete curve in one PATCH. It is handed to the display owner live.
[Curve constraints and defaults](CONFIGURATION.md#global-brightness-and-feedback) ·
[Firmware interpolation](../src/display/AutomaticBrightness.cpp#L22)

Editing country or the city/postal search term clears the derived name and coordinates.
The weather owner receives the new inputs through the existing resolution
flow. Treat a subsequent resolution result as a separate revision.

## Requests and administration

Use a single browser-side request scheduler for fetches and user actions.
Run one request at a time, give user actions the next slot, and coalesce
or drop obsolete polls as the active page changes. Measure intervals after
responses and suspend background polling when hidden. On return, refresh
visible data without replaying missed polls. Use bounded backoff after
failure and observe `Retry-After` on 429 and configuration GET scheduler
contention. Reconnection starts with System
and needed configuration reads. Preserve drafts and detect a changed boot
via the config ETag. Use no WebSockets or Server-Sent Events.

| Request | Initial schedule |
| --- | --- |
| System | Initial load and reconnect |
| Configuration | Initial load, explicit reload, when editing requires it |
| Display | Every 2 s on Dashboard |
| Sensors | Every 5 s on Dashboard |
| Diagnostics | Every 10 s on Dashboard or System |
| Configuration | Every 2 s on Dashboard and editor pages, including after persistence is Saved on Dashboard so asynchronous location resolution can refresh |

Step 34.3 uses one timer and one in-flight GET, coalesces requested refreshes
and discards a late page-specific reply once its endpoint is out of scope.
The header has an explicit Refresh status action. A config snapshot shows
when it was checked. Pending and failed persistence keep configuration polling
active. Saved configuration is still polled on Dashboard and editor pages.
Sensor numbers retain their REST validity semantics. The displayed
temperature uses the unit from the last config read. The Network page
reuses System and Config samples. Next view, live SSID and RSSI are omitted.

Protect shell, assets and API with the existing Basic scheme and throttle.
Let top-level navigation receive the native 401 challenge. Use relative
same-origin Fetch with browser-managed credentials. Keep credentials
out of URLs, browser storage and logs. Preserve JSON media type and
Origin protections, keep CORS disabled, and keep GET side-effect free.
This remains a trusted-LAN HTTP design.
[Fetch credential behavior](https://developer.mozilla.org/en-US/docs/Web/API/Fetch_API/Using_Fetch#including_credentials)
· [REST browser policy](REST_API.md#error-and-authentication-policy)

Password rotation persists a new verifier, then returns 204. Clear
password inputs, pause polling and offer user-initiated top-level
reauthentication if the browser reuses old credentials. Restart preserves
credentials. Reset restores the default and can erase Wi-Fi credentials.
After reset, the browser may still send the old password. Do not promise a
portable logout or automatic prompt from a background fetch. If top-level
navigation keeps using stale credentials, explain how to use a fresh
private browser session. PATCH, restart and reset poll through the same
scheduler, using a 500 ms interval and a 45-second operation deadline.
On reboot or loss of status, reconcile against an authoritative configuration
GET. Use the admitted system operation's boot ID when available. Without
confirmed admission, reboot attribution remains unknown. A new boot alone
does not establish factory defaults. Unknown outcomes block mutations until
recovery; Refresh offers explicit same-boot reconciliation and warns that the
original operation could still execute. Confirmed `reset_pending` requires
a changed boot and fresh configuration before mutations are enabled.
[HTTP authentication and cached credentials](https://www.rfc-editor.org/rfc/rfc9110.html#section-17.16.2)

## Resource targets and delivery

Step 35.5 packages the shared `web/` sources as verified gzip in both
environments. Both profiles use the same 64 KiB compressed cap and
serve the administration application through the authenticated listener.
Each image carries its environment's default configuration.

Step 33.5 observed 102,624 B settled free heap, a 47,092 B settled
largest block, a 6,684 B minimum and 2,732 B HTTP stack headroom.
LittleFS capacity is 131,072 B, with 24,576 B used in the settled sample.
The initial target was 40 KiB of uncompressed assets. Step 34.4.3.2
adopts a single enforced budget of 73,728 B (72 KiB) for all files in
`data_wokwi/web`. The Wokwi pre-build script reports each file's size.
The former individual limits created artificial constraints when an
incremental change needed more space in one file. The combined guardrail
keeps total asset growth measurable. Step 34.5.1 temporarily raises the combined
budget to 81,920 B (80 KiB) pending the Step 34.6 storage evaluation.
Step 34.6.2 replaces that cap with 32,768 B for the three packaged gzip
assets. Source sizes are reported for visibility. Both Wokwi build paths
enforce the compressed cap. The stream buffer is 1 KiB.
LittleFS remains 131,072 B. Block allocation, metadata, primary, backup and
temporary configuration, and reset staging require separate capacity checks. Measure incremental
flash/filesystem use, heap, largest block and task high-water marks with
REST, asset streaming, persistence and weather overlap in Step 34.6.
The Step 34.6.1 evaluation selected gzip level 6 and kept the partition
layout. [Step 33.5 evidence](PROJECT_STATUS.md#step-335-final-acceptance)

The three authenticated public URLs still serve HTML, CSS and JavaScript.
Compressed responses add `Content-Encoding: gzip` and `Vary: Accept-Encoding`,
and retain `Cache-Control: no-store` and `X-Content-Type-Options: nosniff`.
An absent Accept-Encoding header allows gzip. An empty header or a list
that excludes gzip returns 406. A client that excludes identity receives
an empty 406 body. The gzipped files are private to the route allowlist.
Use `curl --compressed` for decoded command-line access.
Pair compatible application and filesystem releases. Flashing a full
LittleFS image replaces saved configuration in that partition, so plan
backup and restoration separately from application OTA.

Final Step 34.3 assets use 23,871 B, including 3,538 B of CSS after the
visually accepted Dashboard footer correction. This leaves 17,089 B of the
original 40 KiB budget. The resource acceptance run recorded LittleFS use of
61,440 B out of 131,072 B, leaving 69,632 B in that sample.
The filesystem figure includes allocation and other files. See the
[final resource samples and evidence limits](PROJECT_STATUS.md#step-343-final-acceptance).

| Step | Scope |
| --- | --- |
| 34.1 | Design and coverage inventory complete and approved |
| 34.2 | Static streaming, shared authentication and responsive dark shell |
| 34.3 | Dashboard and live polling |
| 34.4.1 | Complete. Extended PATCH coverage accepted in Wokwi Basic. |
| 34.4.2 | Complete. Browser configuration editors accepted in Wokwi Basic (193/193 checks). |
| 34.4.2.1 | Complete. UX-01 through UX-08 and final horizontal layout accepted. |
| 34.4.3 | Live Configuration Application |
| 34.4.4 | Location and Regional Configuration |
| 34.5 | System administration and device operations |
| 34.6 | Integration, incremental resource validation and closure |

### Step 34.4.2 field mapping and editing behavior

The three editor pages retain draft values and their baseline ETag across
navigation. Apply sends a single minimal merge PATCH for all pending edits
with If-Match, replacing arrays in full when edited. After an applied result,
the authoritative configuration read establishes the new baseline. Discard restores the page
baseline without a request. Reload requests current device values and asks
before discarding that page's edits. REST uses firmware units, and the
browser displays time controls in seconds.

| Page | Controls |
| --- | --- |
| Display | Temperature and pressure units, manual view timeout, brightness mode and manual percentage, curve, sequence, seven view modes and duration policies, time format and colon blink, date format, temperature icons, text content, and all appearance fields for views and overlays. Overlay-specific controls cover brightness duration, settings inactivity and editing foreground color. |
| Sensors | Ambient light and indoor temperature enable flags, plus presence enable, inactivity timeout, inactive mode and dim percentage. Live readings remain visible. |
| Services | POSIX timezone, three NTP slots and sync interval, country and city/postal search, weather enable, provider and update/retry/request/stale intervals. Open-Meteo is the sole provider. The Dashboard shows the resolved location. |
| Read-only and protected | Effective output is a live reading. Configured automatic correction is read-only. Remaining brightness and sensor acquisition tuning are omitted. Wi-Fi remains read-only. Schema metadata, derived fields, device name and credentials are outside PATCH. |

The [REST property mapping](REST_API.md#configuration-patch-properties)
defines field ranges and live versus restart application. The curve preview
uses the firmware's linear interpolation in log(1 + lux) coordinates and
clamps outside the endpoints. RGB picking and the independent white channel
write eight-digit RGBW values, and untouched color encodings stay out of PATCH.

Background reads update persistence, restart state and resolved location.
An incompatible external ETag change or terminal revision rejection retains
dirty values and blocks Apply until reconciliation. A lost or ambiguous mutation response triggers an
authoritative refresh without replaying the PATCH. The original draft stays
available for review until the user explicitly reloads. Validation failures
retain the draft for correction. The editor uses the shared scheduler for
reads, PATCH, visibility and reconnect behavior.

### Step 34.4.2.1 UX refinements

Display has wrapping navigation buttons for General, Brightness, Sequence, Views and Overlays.
Views and Overlays each show the selected editor. Hidden controls retain
their draft values and validation state. All five sections share one
Display draft and original ETag. General groups temperature and pressure units, time
format and date format under Regional preferences. Their PATCH paths
remain `display.temperatureUnit`, `display.pressureUnit`, `display.use24HourFormat`
and `display.dateFormat`.

The fixed action bar reserves space beneath the content and is available
on editable pages. Reconciliation establishes the new baseline and ETag.
Once reconciliation resolves, Apply is available for a valid new edit
during pending or failed persistence. Discard restores the confirmed page
baseline locally, including when the draft contains invalid input. External
conflicts and unknown outcomes can require explicit reload. After restart,
poll for the device to return and refresh the authoritative baseline while
preserving outstanding drafts for review. Persistence and restart-required
remain separate.

Duration, timeout, delay and interval controls show seconds with up to
three fractional digits. The editor converts directly to integer
milliseconds and rejects excess precision or out-of-range values.
Controls show numeric limits or text length limits where applicable.
Presence inactivity is 30 through 1,800 seconds. Curve, sequence, duration
bounds and weather interval relationships are checked locally, with
firmware validation authoritative. Inline errors appear after focus loss
and clear when corrected. Sample ages and uptime use seconds, minutes or
hours.

Timezone presets are ordered by standard UTC offset and store POSIX
expressions, including fractional offsets and distinct seasonal rules for
regions sharing a standard offset. Custom POSIX retains unmatched values.
The list models selected recurring rules and requires maintenance when
local laws change. The timezone selector is independent of weather
location. [POSIX timezone notation](https://data.iana.org/time-zones/code/theory.html)


#### UI layout and range guidance

Shared form rows align controls at the top and keep a common control height
as hints or errors grow. Sensor enable toggles sit beside their section headings, as does the Weather toggle.
Text, numeric and selection controls fill equal columns. On wider screens,
Presence and NTP use three columns. Date and Time uses paired timezone and
sync controls above the full-width custom expression. Weather has a full-width
provider and paired interval and timeout rows. The rows stack at mobile widths.
Regional settings use three selects. Custom POSIX timezone is the
first timezone choice and opens an editable expression below or beside the
selector. Switching from a preset copies its draft expression. Reloading an
unmatched expression preserves it exactly.

Range hints emphasize product limits. Large storage ceilings remain enforced
but are reported only when relevant to validation. The following narrower
ranges are proposals for a future product decision. Current firmware and
browser limits are unchanged.

| Setting | Current firmware range | Proposed UI/product range for review |
| --- | --- | --- |
| Manual view timeout | 0.001 to 4,294,967.295 s | 1 to 300 s |
| Sequence entry and view duration bounds | 0 to 4,294,967.295 s, with view maximum positive and at least the minimum | 0 to 3,600 s with the existing cross-field rules |
| Scroll delays | 0 to 4,294,967.295 s | 0 to 60 s |
| Brightness overlay duration | 0.001 to 4,294,967.295 s | 0.1 to 120 s |
| Settings overlay inactivity | 0.001 to 4,294,967.295 s | 1 to 600 s |
| NTP sync interval | 15 to 4,294,967.295 s | 15 to 86,400 s |
| Scroll speed and gap | 1 to 65,535 px/s and 0 to 65,535 px | 1 to 200 px/s and 0 to 256 px |
| Brightness curve illumination | Nonnegative finite float, strictly increasing | 0 to 100,000 lx, subject to sensor and installation review |

### Step 34.4.3.2 page layout and timestamps

The Dashboard shows Date & Time, Weather, Display, Sensors, Network and
Configuration in two columns on desktop and one column on narrow screens.
NTP status, last success, age and resolved weather location appear on Dashboard.
System shows technical device diagnostics. The full NTP diagnostics remain
available through REST. Services groups DateTime, location and weather controls.
Existing #clock-weather bookmarks still open Services.
Decorative outline icons use embedded SVG symbols and text identifies
each status.

Status timestamps share the browser-default date and time formatter. Edge
reported h12 for en-US and h23 for en-GB and de-CH in browser tests.
The reported browser confirmed en-US, Europe/Berlin and h12, producing
12/11/2026, 6:36:19 AM natively. Browser locale preferences can differ from
operating system regional settings. UX-22 is closed as expected browser behaviour. Compare the affected browser's
`navigator.language` and
`new Intl.DateTimeFormat(undefined, {timeStyle: 'medium'}).resolvedOptions()`
with the expected preferences. Matrix timezone and clock format are independent.

### Schema 17 location and regional preferences

Services includes a City or postal code field and keeps the country field.
Dashboard displays accepted resolved location and its existing serialized
polling follows asynchronous changes. Display groups temperature unit,
time format and date format under Regional preferences. The shared Apply,
page-scoped Discard and Reload, and browser-local status timestamps are unchanged.
