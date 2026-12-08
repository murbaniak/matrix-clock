# Embedded web interface design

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

Use the existing PlatformIO data directories and flash manifest. Asset-only
changes require explicit `pio run -e esp32dev_wokwi -t buildfs` in Step 34.2
because the current filesystem hook checks `config.json` freshness, partition
size and image existence. A firmware-only update does not update LittleFS.
Flashing a new full filesystem image replaces the partition, including saved
settings. Treat an image replacement as a separate development deployment action
and verify shell/API compatibility across releases. Factory reset stages and
replaces only the configuration paths, preserving `/web/`. Verify asset
availability after reset during Step 34 integration.
[Filesystem hook](../scripts/prepare_filesystem.py) ·
[Reset storage](../src/config/ConfigurationStorage.cpp#L1251) ·
[Development commands](DEVELOPMENT.md)

## Navigation and current API coverage

**Live** means the existing PATCH path accepts the value and hands it to
the running owner. **Restart** means PATCH accepts the value, but startup
applies it. **Read** means GET exposes the setting and the initial UI presents
it read-only. Show unavailable status explicitly and preserve all untouched
values. The firmware remains the authoritative validator.

| Page and section | Existing data and controls | Coverage limits or advanced fields |
| --- | --- | --- |
| Dashboard | System GET gives device name, firmware, profile, uptime, Wi-Fi connected and IPv4. Display GET gives normal view ID or null, sequence/manual/modal mode, brightness mode, effective output level, presence restriction and overlay flag. Sensors GET gives indoor and weather Celsius, lux, moving/stationary signals, status and sample age. Navigation POST requests next view. Config headers provide persistence and restart-required state. | No device clock, RSSI, runtime SSID, live configured brightness target, actual sequence entry index or LED preview. Show the effective level from Display GET and configured manual/automatic values from config. Handle navigation conflicts without changing configuration. |
| Display → Brightness and sequence | **Live** global brightness mode, manual 5–100% in steps of five, and positive manual view timeout. **Read** correction, limits, fallback, transition, filter, hysteresis, curve and sequence. | Curve and sequence editors are schema-compatible but their Apply actions need REST coverage. Advanced brightness policy fields remain read-only until supported. |
| Display → Views and overlays | **Live** five view modes. **Restart** scrolling text and its foreground color. **Read** all other appearance and per-view duration policies, date format, indoor/outdoor icon flags, overlay duration, settings inactivity timeout and editing color. | Most appearance and overlay settings have no REST write path. Place duration and content tuning in collapsed advanced sections. Keep the clock-specific controls on Clock & Weather. |
| Sensors | **Live** ambient and indoor temperature enable flags, plus presence enable, inactivity timeout, inactive mode and dim percentage. **Read** live values, validity and age via Sensors GET. | Sensor sampling, retry, staleness and failure tuning are configuration reads only. Preserve unavailable and disabled values as distinct states. |
| Clock & Weather | **Live** temperature unit, 12/24-hour format and colon blink. **Restart** timezone, NTP servers, sync interval and weather enable, provider and intervals. **Read** configured country/postal code, resolved name and optional coordinates. | NTP replacement takes one to three entries and the device returns three slots. Timezone uses the configured POSIX string. Weather provider is Open-Meteo. Retry is at least 30 s and no longer than update, request timeout is 1–30 s, update is 5 min–24 h, and stale timeout must exceed update up to 48 h. Keep intervals advanced. No REST time-setting, current device timestamp or location-edit operation. |
| Network | **Read** connection and IPv4 from System GET and configured Wi-Fi parameters from Config GET. | The API can PATCH Wi-Fi settings for restart, but this UI keeps them read-only. Label the SSID as configured. Passwords, provisioning and recovery stay in Step 35. |
| System | **Read** device configuration, identity and firmware, heap, largest free block, LittleFS usage and available task stack headroom. Use password, restart and factory-reset POSTs. | Device name has no REST write path. Use explicit confirmations for restart and reset, with reset explaining loss of settings, Wi-Fi credentials and administrator password. Diagnostics can report unavailable values. |

The PATCH allowlist is narrower than schema 16. Page editors must explicitly
choose writable leaves. Keep unsupported controls read-only until Step 34.4.1
extends and independently validates coverage. The approved scope covers
supported user-configurable fields in this inventory, including sequence,
brightness curve, foreground and background color and brightness, view
appearance and view-specific settings, overlays and user-entered location
inputs. Explicitly allowlist each writable leaf or replaceable array. Protect
derived, internal and read-only fields. Device name remains read-only in
this design. Network settings remain read-only in the UI.
[PATCH allowlist](../src/config/ConfigurationManager.cpp#L634) ·
[REST read model](../src/services/RestReadModel.cpp)

## Configuration transactions

Keep a server snapshot and its ETag, an editable browser draft and dirty
paths per page. Show explicit Apply and Discard. Navigation retains drafts.
Build an object-shaped merge patch containing only supported changed fields
owned by the current page. Leave unknown and unchanged properties out.
Replace an edited array as a whole only where its path is writable. Send
one PATCH with the original strong ETag and the exact
`application/merge-patch+json` content type. Keep drafts on failure.

After success take the returned snapshot and ETag and clear the applied
page's dirty state. Keep other drafts. Rebase their ETag only if their
edited paths still match their original values in the returned snapshot.
Otherwise flag those drafts as stale and require an explicit reload and
user reconciliation. On 412 flag external changes, preserve the draft,
and offer reload with an explicit decision about discarding it. Do not
automatically merge conflicting values or replay a mutation. If the
result is unknown or a mutation response is lost, read configuration or
reconnect and reconcile before allowing an explicit retry.

Show independent indicators for unsaved browser edits, request in progress,
pending/saved/failed persistence, restart required, external configuration
changes and device unavailable. An accepted PATCH may still be pending or
fail to save. Poll the persistence headers at the accepted revision while
the save or known retry is active. A different ETag during polling is an
external change when a local draft is present. Keep browser validation to
input types, documented constraints and clear feedback. Use the server's
structured error message without assuming per-field errors.
[Merge Patch and persistence](REST_API.md#configuration-updates)

## Appearance controls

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
scrolling or matrix graphics. Only scrolling foreground color and
scrolling text can be edited through the current appearance/content write
path. [RGBW codec](../src/config/ConfigurationColor.cpp) ·
[Appearance rules](CONFIGURATION.md#view-and-overlay-appearance)

## Sequence and curve editors

Keep sequence rows separate from the five registered view definitions
(`time`, `date`, `indoor`, `outdoor`, `scrolling`). Provide add, remove
and accessible up/down controls with per-row `id` and `durationMs`.
Schema 16 accepts 1–32 ordered rows and repeated IDs. Duration is an
unsigned 32-bit millisecond integer. There is no per-entry enable flag.
Zero duration leaves an eligible row selectable manually and skips it in
automatic sequencing. OFF suppresses selection. MANUAL skips automatic
selection and can appear through a fallback when unlisted. At least one
view must be available and each AUTO view needs a positive-duration slot.
Changing an absent view to AUTO may append a default row, subject to
capacity. Adding an entry never creates another view instance.

Show the sum of configured row durations and optionally the base sum for
eligible automatic rows. Label these as configured totals. Actual cycle
time depends on timed/content/extended view policies, scrolling
completion, and presence or modal pauses. The proposed time/date/time/
indoor/outdoor/time/scrolling example has seven rows and a configured
total of 49 seconds. The engine builds the editable
sequence at startup, apart from the existing live AUTO append path.
**Current blocker:** `PATCH display.sequence` is rejected. The smallest
proposed correction is whole-array replacement through the existing
allowlist, decoder and owner, with restart-required tracking against the
startup sequence. Preserve the live AUTO append case as live and ensure
mode changes remain safe with the sequence active before restart. Do not
promise live arbitrary reordering. [Sequence rules](CONFIGURATION.md#view-availability-and-display-sequence)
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
**Current blocker:** `PATCH display.brightness.curve` is rejected. The
smallest proposed correction is whole-array replacement through the
existing allowlist and validation, with explicit apply timing. Prefer
the existing display-owner brightness-policy handoff if its update
semantics are validated. Otherwise classify it as restart-required.
[Curve constraints and defaults](CONFIGURATION.md#global-brightness-and-feedback) ·
[Firmware interpolation](../src/display/AutomaticBrightness.cpp#L22)

For the remaining view and overlay editing gaps, approve only intended
schema-16 leaves and use startup application plus corresponding
restart-required tracking where no live handoff exists. Location input
changes need separate owner behavior: accept validated country/postal
inputs, invalidate derived name/coordinates and prevent stale resolver
results from publishing. Keep generated fields read-only. Step 34.4.1 must
preserve existing ownership, validation, revision, runtime handoff,
restart-required and persistence mechanisms. The approval covers targeted
PATCH coverage in the current endpoint and schema.
[Location owner](../src/config/ConfigurationManager.cpp#L556)

## Requests and administration

Use a single browser-side request scheduler for fetches and user actions.
Run one request at a time, give user actions the next slot, and coalesce
or drop obsolete polls as the active page changes. Measure intervals after
responses and suspend background polling when hidden. On return, refresh
visible data without replaying missed polls. Use bounded backoff after
failure and observe `Retry-After` on 429. Reconnection starts with System
and needed configuration reads. Preserve drafts and detect a changed boot
via the config ETag. Use no WebSockets or Server-Sent Events.

| Request | Initial schedule |
| --- | --- |
| System | Initial load and reconnect |
| Configuration | Initial load, explicit reload, when editing requires it |
| Display | Every 2 s on Dashboard |
| Sensors | Every 5 s on Dashboard or Sensors |
| Diagnostics | Every 10 s on System |
| Configuration persistence | Every 2 s while the displayed Dashboard snapshot is pending |

Step 34.3 uses one timer and one in-flight GET, coalesces requested refreshes
and discards a late page-specific reply once its endpoint is out of scope.
The header has an explicit Refresh status action. A config snapshot shows
when it was checked. Saved and failed states do not trigger continuing config
polls. Sensor numbers retain their REST validity semantics. The displayed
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
private browser session. Validate target browsers in Step 34.5. After
restart/reset 202, wait for reconnection and verify the new boot before
calling the operation complete. A lost response needs manual
reconciliation before retry. [HTTP authentication and cached credentials](https://www.rfc-editor.org/rfc/rfc9110.html#section-17.16.2)

## Resource targets and delivery

Step 33.5 observed 102,624 B settled free heap, a 47,092 B settled
largest block, a 6,684 B minimum and 2,732 B HTTP stack headroom.
LittleFS capacity is 131,072 B, with 24,576 B used in the settled sample.
These figures are observations. Start with approximately 40 KiB
uncompressed assets (8 KiB HTML, 10 KiB CSS, 22 KiB JS) and a roughly
1 KiB stream buffer. Allow for LittleFS block allocation, primary,
backup and temporary settings, and reset staging. Measure incremental
flash/filesystem use, heap, largest block and task high-water marks with
REST, asset streaming, persistence and weather overlap in Step 34.6.
Defer compression, minification and partition changes unless measurements
justify them. [Step 33.5 evidence](PROJECT_STATUS.md#step-335-final-acceptance)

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
| 34.4.1 | Extend the REST PATCH allowlist and independently validate the approved coverage |
| 34.4.2 | Build the web configuration editor after Step 34.4.1 validation |
| 34.5 | System administration and device operations |
| 34.6 | Integration, incremental resource validation and closure |
