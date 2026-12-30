# Step 33.1 lightweight REST API contract

## Display runtime commands

`POST /api/v1/display/navigation` accepts exactly one of
`{"action":"next"}`, `{"enabled":true}` or `{"enabled":false}`.
Setting the current desired state is idempotent. Changes reuse the display
owner task, mailbox exchange and `toggleDisplay()`, with existing modal
rules. OFF terminates an active matrix test and ON resumes normal presentation.

`POST /api/v1/display/test` accepts `{"action":"start","pattern":"full"}`
or a start request with one individual pattern token: `red`, `green`,
`blue`, `white`, `checkerboard`, `inverseCheckerboard`, `horizontalBar`,
`verticalBar`, `serpentineChase`, `brightnessRamp` or `off`. Send
`{"action":"stop"}` to stop. An unavailable display command returns an
operation conflict.

The display runtime snapshot includes authoritative boolean `enabled` and
`test` with boolean `active` and nullable `selection` and `pattern` tokens.
Use the snapshot to recover from an uncertain command outcome before sending
another command. Runtime controls do not change configuration revision,
content, persistence or schema 25.

**Approved Step 33.1 design.** Baseline `f5874114e84dc7271d89469cf6bb438345059f44`.
The API version is v1 and its persistent configuration is schema 25.

### Step 39.5 diagnostic snapshots

| GET route | Diagnostic data |
| --- | --- |
| `/api/v1/system` | `matrixPower` reports current and average estimated watts and cumulative watt-hours from completed output. Values are null until output is accounted for, and the average needs a nonzero observation period. |
| `/api/v1/system/network` | `associationStatistics` reports Wi-Fi association activity alongside the station snapshot. |
| `/api/v1/diagnostics` | Internal heap, task stack headroom and LittleFS usage in bytes, plus the NTP object described below. The response body limit is 2,560 bytes. |

Diagnostics also reports these objects:

- `displayPerformance` separates rendering FPS and completed transmission FPS.
  Rate, interval and sample age are null before a valid window. Accepted,
  completed, failed and timed-out transmission counts are cumulative.
- `flashProtection` reports successful acquisitions, completed cycles and
  acquisition timeouts. Durations are milliseconds; average and maximum are
  null before a completed cycle.
- `configurationPersistence` reports status, pending state, attempts, successes
  and failures. Save durations require a completed attempt, and age requires
  a successful save.
- `weather` and `locationResolution` report status, attempts, successes,
  failures and discarded results separately. Optional duration, age and
  scheduling fields use milliseconds and are null when unavailable.
- `operationScheduler` reports the active operation (null when idle), pending
  count, completed leases, deferred and cancelled intents, and timing in ms.
- `http` reports total, REST and asset request counts, client and server error
  responses, scheduler-busy responses and authentication failures. Optional
  request timings use milliseconds.

Schema 25 adds writable `display.brightness.gammaTenths` (integer 10–30).
A changed value applies live using the existing deferred save and leaves
startup-only restart requirements untouched.

### Station Wi-Fi operations

All three endpoints use the existing administrator authentication.
`GET /api/v1/system/network` returns station SSID, MAC, RSSI, mDNS
hostname and availability, scan state and bounded results, and the
latest station operation ID and state. It never returns passwords.
`POST /api/v1/system/network/scan` accepts an empty body.
`POST /api/v1/system/network/connect` accepts `application/octet-stream`
with a nonzero big-endian 32-bit operation ID, one SSID length byte,
the SSID bytes and the remaining password bytes. SSID and password
limits are 32 and 64 bytes respectively. Mutations follow the existing
same-origin rules. Busy or conflicting operations return HTTP 409.

HTTP 202 acknowledges a request. Station disconnect becomes eligible
only after the HTTP send reports success. The later status for the same
ID is `connected`, `failed` or `save_failed`. Polling can be interrupted
by the network change. The previous network is retried on failure.
Successful verification requires the candidate SSID and an IPv4 address
before the existing owner commits credentials to NVS.
Step 32 is temporarily deferred. The `step-31-complete` tag remains the
pre-REST physical and runtime measurement baseline.

## Server and limits

Use native `esp_http_server` with existing ArduinoJson for the initial trusted
intranet release. The installed ESP32 Arduino 3.3.12 package uses ESP-IDF 5.5.5
and includes the HTTP server headers and static archive. Linking and resource
measurements belong to later increments. The installed package also includes
`esp_https_server`, which remains an optional future enhancement.
[HTTP server](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/protocols/esp_http_server.html)

- Use the native server's task for transport and parsing. Start with core 0,
  a priority that leaves room for acquisition and networking, and the native
  4 KiB HTTP stack default. Measure before tuning.
- Register nine method/path handlers and leave a small margin in the URI table
  (proposed 12). Start with at most two admitted clients and one active request
  buffer and one owner handoff. Validate the two-client limit at runtime. Account for the HTTP server's internal sockets,
  the installed lwIP limit of 16 sockets and other firmware clients.
- Keep the installed 1,024-byte request-header and 512-byte URI ceilings.
  Require Content-Length for requests with bodies. Cap PATCH at 4 KiB and
  command bodies at 128 B. During implementation, verify that 4 KiB accommodates
  every supported atomic update, including large mixed-field patches. Set a JSON nesting limit of 12, reject oversized
  input before allocation, and use a whole-body deadline of 5 s alongside
  bounded socket waits. Cap configuration JSON at its existing 16 KiB limit.
  Cap other JSON responses at 2 KiB. Serialize one owner-provided snapshot
  with a bounded output path. Avoid
  holding a full response string alongside the JSON document.
- Start the listener once network access and authentication are ready. Coordinate
  address loss and reconnect with lifecycle notifications through the owner loop.
  Stop or drain outside the HTTP handler. If OTA is added or active later, reject
  new mutations and quiesce the listener before handover. The baseline reserves
  dual OTA slots and has no application OTA handler to reuse.
- For Step 34, serve allowlisted LittleFS assets on the same origin using bounded
  chunks and filesystem coordination. Budget asset space against the 128 KiB
  partition and preserve room for primary, backup and staged configuration files.
  Keep configuration files and credentials outside the served asset set.

The Production Basic reference uses 67,660 B static RAM and 1,245,522 B of the
1,966,080 B app slot. Those are measured build sizes, not runtime headroom.
The native server stacks, a bounded PATCH buffer and one configuration candidate
are planning costs. Measure minimum heap and the largest contiguous free
block while HTTP requests, weather HTTPS and persistence overlap. If HTTPS
is added later, reassess session memory, handshake latency and Flash costs.
[Baseline](PROJECT_STATUS.md#step-3145-final-technical-review-and-milestone-closure)

## Step 33.3 implementation and acceptance

The five GET routes are implemented in the explicitly opted-in Wokwi Basic
image. Production and ordinary Wokwi builds leave the server disabled. The
development listener requires HTTP Basic authentication and has five read
routes. Keep it on the local development machine.

The listener uses core 0, priority 1, a 6 KiB stack, two client sessions, and
two-second send/receive waits. Native keepalive detects dead peers, and
least-recently-used eviction allows new connections when both slots are occupied. The config handler uses the 2 s bounded owner
wait, returns the approved ETag and persistence/restart headers, and keeps the
snapshot's internal runtime handoff status separate from HTTP headers. JSON
uses one bounded heap response buffer per request and sends a complete body.
The configuration limit is 16 KiB and other responses are capped at 2 KiB.
Manual Wokwi acceptance passed all five reads and verified structured 404
and 405 responses, ETag changes on confirmed settings, deferred persistence
without a revision change, and fourteen consecutive configuration reads.
The Wi-Fi reconnect lifecycle is deferred to Step 32.
[Acceptance and measurements](PROJECT_STATUS.md#step-333-manual-acceptance-and-runtime-measurements)
[Manual procedure](DEVELOPMENT.md#wokwi-read-only-http-manual-checks)

## Ownership and reuse

| Existing owner or path | Reuse and minimum extension |
| --- | --- |
| Arduino loop and ConfigurationManager | Keep configuration, revision, persistence and restart/reset on this owner. Copy config plus revision together in one owner turn. The startup getter is owner-only. GET copies the accepted snapshot under a short publication lock. |
| ConfigurationSerializer and ConfigurationValidator | Use canonical schema 20 parsing, serialization and complete candidate validation. Refactor the existing candidate/commit path only as needed for deferred whole-candidate changes. Whole-config replacement currently saves immediately. |
| SettingsMailbox and physical settings | Preserve targeted original-value conflict checks, deferred saving and authoritative results. Add one bounded REST request/result slot with an operation ID and an ownership handoff. Keep the menu mailbox and its existing behavior. |
| DisplayEngine and EventDispatcher | Keep navigation, display state and retained measurement reads on the display task. Use a bounded request/reply handoff for navigation and a small copied runtime snapshot for reads. Reuse the existing policy and settings handoffs for changed live values. |
| EventQueue and service tasks | Keep current event ordering and sensor acquisition. Use retained measurements after the display freshness pass. HTTP handlers never read sensor hardware or subscribe across task boundaries. |
| Restart, factory reset and CredentialStorage | Reuse the existing restart flush and reset journal. Extend reset to clear administrator credentials within the same recoverable operation. Keep secrets in NVS and separate from configuration JSON. |
| WiFiService and diagnostics | Reuse the atomic IPv4 snapshot and existing health metrics. Acquire additional network or task metrics from their owner or documented safe APIs. LittleFS usage comes from the storage owner. |

PATCH, restart and factory reset share one asynchronous mutation slot. Navigation
and password changes keep the synchronous mailbox with two- and five-second
owner waits respectively. For those requests a pre-claim timeout returns
`503 request_canceled`. A post-claim timeout returns `503 outcome_unknown`
with the exchange ID. See [asynchronous operation status](#asynchronous-operation-status)
for the separate boot-scoped IDs and terminal results.

The query string does not select an operation. Dispatch uses the exact path
before the query delimiter for both GET and mutations.

## Approved production endpoints

The OpenAPI document describes the approved authenticated contract. Its
profile notes enumerate the implemented operations. Step 35.5 enables
the authenticated listener in Production Basic and retains it in Wokwi
Basic. Physical runtime acceptance remains in Step 32.

All routes require HTTP Basic authentication as `admin` and return JSON. The
initial transport is HTTP on the trusted intranet.
All API responses use `Cache-Control: no-store`. [OpenAPI 3.1 contract](openapi.yaml)

| Method and path | Success and response |
| --- | --- |
| GET `/api/v1/system` | 200. Device name, firmware build identifier, hardware profile, uptime in ms, Wi-Fi connected flag and IPv4 address or null. |
| GET `/api/v1/config` | 200. Complete non-secret schema 25 JSON, strong ETag and configuration status headers. |
| PATCH `/api/v1/config` | 202. Queued operation ID. |
| GET `/api/v1/config/operations/{operationId}` | 200. Asynchronous mutation status. |
| POST `/api/v1/system/password` | 204 after the new administrator verifier is persisted and selected. |
| GET `/api/v1/display` | 200. Active normal view ID (`time`, `date`, `indoor`, `outdoor` or `text`) or null, mode, brightness mode, effective output brightness (0?255), presence restriction and brightness overlay flag. |
| GET `/api/v1/sensors` | 200. Indoor Celsius, weather Celsius, humidity, pressure, trend, lux and presence flags with effective status and monotonic sample age. |
| GET `/api/v1/diagnostics` | 200. Free/minimum internal heap, largest free block, LittleFS usage, available task stack headroom and NTP status. Unavailable metrics are null. No raw logs or credentials. |
| POST `/api/v1/display/navigation` | 200. Body `{"action":"next"}`, followed by the resulting display snapshot. 409 while settings or brightness feedback blocks navigation, when the display is blanked by presence policy, or when no different eligible view exists. No synthetic button or presence renewal. |
| POST `/api/v1/system/restart` | 202. Body `{"confirm":"restart"}`. Queue a restart that flushes pending settings and brightness before reboot. |
| POST `/api/v1/system/factory-reset` | 202. Body `{"confirm":"factory-reset"}`. Queue the journaled reset, including Wi-Fi and administrator credential clearing. |

### Asynchronous operation status

PATCH admission returns `{"operationId":"<boot>-<sequence>","status":"queued"}`.
Restart and factory reset add `kind` of `restart` or `factory-reset`. The ID
uses 32 lowercase hexadecimal boot digits and a positive decimal sequence.
PATCH publishes before the response send. System commands publish after a
successful send and cancel staging on a failed send. Admission and authenticated
status polling do not acquire a scheduler permit.

Known status requests return HTTP 200 with `operationId` and `status`. PATCH
supports `queued`, `executing`, `applied` and `rejected`. Applied includes a
strong `etag` matching the response's `ETag` header. Rejected includes top-level
`httpStatus` and `error.code` and `error.message`. System status also includes
`kind` and supports `queued`, `executing`, `rebooting` and `failed`. Factory reset
can additionally report `reset_pending`. System failures include
`error.httpStatus`, `error.code` and `error.message`.

Only the latest PATCH and latest system terminal result are retained per boot.
Unknown, expired or previous-boot IDs return `404 not_found`. Verify a new boot
from a fresh configuration ETag. Loss of an acknowledgment or status response
requires reconciliation before any new submission. Never replay the mutation
automatically. Occupied or sealed mutation admission returns `503 mutation_pending`.

Runtime POSTs accept one JSON member as shown above, with
`Content-Type: application/json`, a `Content-Length` of at most 256 bytes
and no If-Match requirement. Duplicate confirmation fields are rejected.
Use 422 for an unsupported action or missing or invalid confirmation in a
complete JSON object. A conflicting or blocked runtime command returns
409 `operation_conflict`. The single owner slot can return 503 while busy.

Navigation runs the normal next-view selection on the display task and
returns the view snapshot produced there. It leaves configuration and ETag
untouched. During execution, system commands reserve the settings operation
gate and suspend configuration mailbox admission. Restart must flush successfully
before reboot. The reset owner persists the recovery marker before destructive
work. A committed reset failure reports `reset_pending`, keeps mutations blocked
and leaves recovery to boot.

Each sensor reports `status` and `ageMs`; age is null when no measurement
timestamp exists. Status is `valid`, `invalid`, `stale`, `unavailable`
or `disabled`; weather has no separate invalid status. Invalid or expired
values are null. A valid weather sample can have independent null
`celsius`, `humidityPercent` or `pressureHpa` readings. The forecast field
`pressureTrend` is `rising`, `falling`, `stable` or `unknown`. A missing
forecast does not suppress current pressure. Age for weather is elapsed monotonic time since receipt,
and the status respects the provider's remaining lifetime. Snapshot timestamps
refer to one boot. Example excerpt:

```json
{"indoorTemperature":{"status":"valid","ageMs":120,"celsius":0},"weather":{"status":"stale","ageMs":3600100,"celsius":null,"humidityPercent":null,"pressureHpa":null,"pressureTrend":"unknown"}}
```

## Configuration updates

Send `application/merge-patch+json` and exactly one strong `If-Match` value
from GET. Use one global configuration revision, scoped to a boot with an
opaque random 128-bit boot identifier obtained from the platform RNG with
entropy available. Generate it before serving and fail closed if it is
unavailable. Never wrap or reuse a revision within a boot. Every effective
configuration mutation visible in GET, including menu changes and location
updates, advances the revision. Persistence progress alone does not. Use
deterministic JSON for a given token. Missing If-Match yields 428, a malformed
or unsupported precondition yields 400, and a nonmatching token yields a
terminal `rejected` result with `httpStatus: 412` and `revision_mismatch`.
Check the token, validate the candidate, and apply the transaction in one
serialized operation on the authoritative configuration owner.

Merge object members recursively and replace arrays wholesale wherever
writable. Reject non-object roots, unknown or read-only properties, and null
deletions of required fields. Schema version and generated location fields
are read-only. Validate the resulting full candidate, including ranges and
cross-field constraints, before changing anything. Reject the entire patch
on failure. Apply a changed candidate as one authoritative revision and send
the accepted settings to existing task owners at their scheduling boundaries.
A no-op preserves revision and pending save timing. Display and Overlay edits apply on the display task independently of persistence. DateTime edits apply on the DateTime task independently of persistence. Weather, location and supported sensor edits apply live. The restart-required header continues to represent startup-only Wi-Fi settings. [RFC 7396](https://www.rfc-editor.org/rfc/rfc7396) · [Schema 25 reference](CONFIGURATION.md)

### Configuration PATCH properties

Each row names the writable schema 25 leaves. Names in braces are alternatives.
All other paths are read-only. See [schema 25 constraints](CONFIGURATION.md)
for the full accepted values and relationships.

| JSON path | Access and apply timing | Constraints and update semantics |
| --- | --- | --- |
| `aux.{shortPress,longPress,doublePress}.{action,viewId}` | Writable, live | The merged assignment is validated as a pair. Send both fields together when editing a gesture. `selectView` requires a normal view ID, and all other actions require an empty target. Duplicate assignments are allowed. [Action tokens and targets](CONFIGURATION.md#aux-button) |
| `display.views.copyright.{mode,durationPolicy,minimumDurationMs,maximumDurationMs,appearance}` | Writable leaves, live | Common normal-view sequence, mode, duration and appearance rules apply. |
| `display.views.copyright.text` | Read-only | Returned by GET. PATCH rejects attempts to write or delete protected Copyright text. |
| `display.brightness.{mode,manualPercent}` | Writable, live | `manual` or `automatic`. Manual brightness is an integer 5–100%. |
| `display.brightness.gammaTenths` | Writable, live | Integer 10–30, default 10 (Off). |
| `display.brightness.curve` | Writable, live | Replace all 2–16 points. Each contains `lux` (finite, nonnegative, strictly increasing) and `brightnessPercent` (integer 0–100, non-decreasing). The display owner receives the new policy and retains the existing interpolation. |
| `display.{manualViewTimeoutMs,temperatureUnit}` | Writable, live | Positive uint32 milliseconds. Unit is `celsius` or `fahrenheit`. |
| `display.pressureUnit` | Writable, live | `hPa` or `inHg`. Sensor values stay in hPa. |
| `display.sequence` | Writable, live | Replace all 1–34 rows. Each contains a registered normal-view `id` and uint32 `durationMs`. Repeated IDs share the same view. Zero-duration rows skip automatic sequencing. Every AUTO view needs a positive-duration row. Supply all required rows when replacing the array. |
| `display.views.{time,date,indoor,outdoor,text,humidity,pressure}.mode` | Writable, live | `off`, `manual`, or `auto`. At least one view must remain available. A mode-only change to AUTO can append a default row for an absent view. |
| `display.use24HourFormat`, `display.views.time.blinkColon` | Writable, live | Boolean. |
| `display.views.{time,date,indoor,outdoor,text,humidity,pressure}.{durationPolicy,minimumDurationMs,maximumDurationMs}` | Writable, live | `timed`, `content`, or `extended`. Unsigned 32-bit bounds. Maximum is positive and at least the minimum. |
| `display.dateFormat`, `display.views.{indoor,outdoor}.showIcon`, `display.views.text.text` | Writable, live | `dayMonth` or `monthDay`, boolean, and bounded supported display text respectively. An explicit empty Text string clears the content. Omitting the leaf retains the current content. |
| `display.views.{indoor,outdoor}.{foregroundMode,temperatureGradient}` | Writable, live | `fixed` or `temperature`. Replace the entire array of five `{thresholdCelsius,color}` anchors in increasing Celsius order. Use −100 to 150 °C in 0.1 °C increments and existing RGBW colour syntax. |
| `display.appearance`, `display.views.{time,date,indoor,outdoor,text,humidity,pressure}.appearance` | Writable leaves, live | The global layers use `enabled`, and individual layers use `global`. Foreground has `color` and `brightness`. Background has `type` (`solid` or `animated`), `solid.{color,brightness}` and `animation.{effect,primaryColor,secondaryColor,brightness,speed}`. Speed is 1?100. Supported effects are available as read-only `backgroundEffects` entries with `id` and `name` in `GET /api/v1/system`. Colors accept palette names or `#RRGGBBWW`. Brightness is 0?255. |
| Normal view presentation and `display.overlays.{brightness,settings}.appearance` | Writable leaves, live | Presentation uses the [schema enums and bounds](CONFIGURATION.md#content-presentation). Overlays retain flat `foregroundColor`, `backgroundColor`, `foregroundBrightness` and `backgroundBrightness` leaves. |
| `display.overlays.brightness.durationMs`, `display.overlays.settings.{inactivityTimeoutMs,editingForegroundColor}` | Writable, live | Positive uint32 milliseconds and palette or RGBW color. |
| `sensors.{ambientLight,temperature,presence}.enabled`, `sensors.presence.{inactivityTimeoutMs,inactiveMode,dimBrightnessPercent}` | Writable, live | Boolean enable flags, 30,000–1,800,000 ms timeout, `dimmed` or `off`, and 5–100% dim brightness. |
| `services.dateTime.{timezone,ntpServers,syncIntervalMs}` | Writable, live | POSIX timezone, one to three server slots replaced together, and 15,000–4,294,967,295 ms. The first server is required. The response pads omitted trailing server slots with empty strings. |
| `services.weather.{enabled,provider,updateIntervalMs,retryIntervalMs,requestTimeoutMs,staleTimeoutMs}` | Writable, live | Boolean, `openMeteo`, update 5 min–24 h, retry 30 s through the update interval, request 1–30 s, stale greater than update and at most 48 h. |
| `device.location.{countryCode,searchTerm}` | Writable, live through the weather owner | Assigned uppercase ISO 3166-1 alpha-2 code and a nonblank city name or postal code up to 63 UTF-8 bytes without ASCII controls. An input change clears the resolved name and coordinates and supersedes the previous lookup. An unmatched search is accepted and remains unresolved. |
| `device.name`, `device.location.{name,latitude,longitude}`, `schemaVersion`, `services.wifi.*` | Read-only | Wi-Fi service settings retain their existing read-only contract. Use the station operations for credential changes. |
| Other brightness policy and sensor acquisition settings | Read-only | Includes automatic correction, brightness limits, fallback, filter, hysteresis and transition, and sensor sampling, retry, staleness and failure tuning. |

Send complete sequence and curve arrays when those paths change. Under compact
JSON, a previous test request containing 32 rows and
maximum duration plus 16 points with nine significant lux digits in scientific
notation was accepted by the host owner in a 2,164-byte PATCH body. Larger combined edits or verbose JSON can
exceed the limit. The body size limit is unchanged.

Use the existing five-second deferred save and retry. Configuration GET returns
`ETag`, `X-Config-Persistence: saved | pending | failed`, and
`X-Config-Restart-Required: true | false` as of the snapshot. A later write
failure keeps the accepted revision active, reports failed while retrying,
and never claims durable success until the owner saves it. Reuse the current
brightness and settings isolation rules for intervening writes. Restart must
flush confirmed changes. A client with pending restart-only settings can poll
GET for saved or use controlled restart to flush. GET can return
`503 scheduler_busy` with `Retry-After: 1` while the scheduler is occupied.

```http
PATCH /api/v1/config
If-Match: "c90d82b12a8c79ddde620724c1b00cda-16"
Content-Type: application/merge-patch+json

{"display":{"temperatureUnit":"fahrenheit"}}
```

After the operation reports `applied`, read configuration and compare the
returned ETag. If the unit was already Fahrenheit, the ETag is unchanged.

AUX and Copyright edits use the same asynchronous PATCH admission, operation
polling, strong ETag precondition and deferred persistence. Runtime AUX output,
cycling and background toggles do not edit the canonical snapshot.

## Error and authentication policy

Errors use `{"error":{"code":"validation_failed","message":"Configuration patch rejected"}}`.
The approved schema reserves optional field details for paths and codes.
The current Wokwi implementation does not emit them. A claimed timeout
can add `error.operationId`. Use 400 for malformed
requests, 401 with a Basic challenge for invalid or missing credentials,
403 for cross-origin mutation, 404/405 for unknown routes or methods,
409 for synchronous state conflicts, 413 for an oversized
body, 415 for an unsupported media type, 422 for an invalid command
(including missing confirmation within a parsed command body), 428 for a
missing If-Match, 429 with Retry-After for throttling, 500 for internal or
other internal failures, and 503 for unready, busy or timeout conditions. PATCH
validation and revision conflicts and restart flush failures are reported in
the operation record. The native server may reject malformed wire traffic
before the API handler runs.

Use HTTP Basic with one fixed username, `admin`, on every REST endpoint.
Store a salted password verifier in NVS, separate from application configuration.
Reuse `CredentialStorage` where practical, with a dedicated administrator
record containing the salt, verifier and its version. Use the platform
cryptographic library and constant-time verifier comparison. Bound header size,
password length and verification frequency. Use a small fixed failure budget
and backoff. Keep Authorization and password material out of logs.

Plain HTTP provides no confidentiality or integrity. Basic credentials are
Base64-encoded on each request. Anyone able to observe the traffic can recover
and replay them, and someone able to modify traffic can alter requests and
responses. Use only on a trusted intranet. Do not expose the device directly
to the internet, including through port forwarding. HTTPS remains a future
enhancement and is optional for the initial release.
[HTTP Basic](https://www.rfc-editor.org/rfc/rfc7617)

Use the same `admin:admin` default in both profiles when no custom record
exists. Malformed or unreadable selected records fail closed. The publicly
known default should be changed when password management becomes available.
Step 33.4.2 implements the password-change API. Manual Wokwi acceptance
passed password rotation, credential isolation, restart persistence and
factory reset. Detailed internal timing is deferred to Step 32.
Step 34 provides the password change interface. Step 35 covers Wi-Fi
provisioning. Factory reset restores the administrator default by clearing
the custom record through its recoverable flow. Keep CORS disabled.
For browser mutations, require a matching Origin when supplied and reject
cross-site requests. Use the specified JSON media types and explicit destructive
confirmation. The account model uses no sessions, authentication tokens,
roles, certificate management or custom cryptography.

Serve Step 34 assets and use relative `/api/v1/` URLs on the same HTTP origin.
Keep CORS disabled and leave GET side-effect free. The mutation handler
compares a supplied HTTP Origin with Host and rejects mismatches and opaque
origins. Native clients may omit Origin. Send browser mutations as a
serialized JSON body with the exact media type and no parameters. The
browser supplies Content-Length. Browser forms cannot submit the
required JSON media types, and cross-origin scripted JSON requests require
a preflight the API does not authorize. These checks address cross-origin
browser requests. They do not protect against scripts executing on the
device's own origin or provide general host validation. Keep the listener
restricted to a trusted LAN and avoid storing Basic credentials in web
storage, URLs or logs.

## Implementation sequence and open decisions

Step 33.2 supplies the owner-mediated snapshot and typed mutation paths. Its
mailbox reports authoritative acceptance and pending or dispatched live settings.
Runtime handoff status reflects publication to the component owners. The owner
reports persistence separately, including failures with retry pending.
HTTP projection and merge-patch validation, handler waits and read-only display
and sensor snapshots belong to the later endpoint increments.
Before production exposure, measure verification's resource cost, enforce
authentication on every route, and verify administrator credential clearing
across interrupted factory reset. Measure HTTP overhead before raising the
connection limits. This design increment changes only documentation.

## Step 33.4.1 authentication

A single gate checks Basic authentication before an application read or
structured 404/405 response. Unauthenticated requests receive a generic 401
with `WWW-Authenticate: Basic realm="Matrix Clock"`. All well-formed
incorrect usernames and passwords take the same verification path. Native
HTTP parsing may reject invalid wire requests before the gate. After three
consecutive failures a one-second global cooldown returns 429 with
`Retry-After: 1`. A successful authentication clears the failure count.
The header is bounded to 102 bytes and decoded passwords to 64 bytes.
Password and token scratch buffers are wiped after use.

An absent custom record selects the publicly known `admin` password.
Production and Wokwi use the same verifier and storage code.
Custom version 2 records contain a version byte, 16-byte random salt and
32-byte SHA-256 verifier derived from the salt followed by the password.
Version 1 and other unsupported versions fail closed. The owner stages
and reads back the inactive NVS slot before persisting its selection. Factory
reset clears both slots and the selector. Manual Wokwi acceptance passed all 12 default-credential test groups.
All Wokwi diagnostic levels build the REST listener. Basic starts it through
the normal application Wi-Fi lifecycle. Extended and Full keep their
regression-only startup without Wi-Fi. Production activation remains outside
this increment.

HTTP Basic over unencrypted HTTP exposes credentials to interception and
replay. Use only on a trusted local network. Never expose it directly to the
internet. [Wokwi authentication and measurement procedure](DEVELOPMENT.md#manual-wokwi-authentication-checks)


## Step 33.4.2 configuration and password mutations

This section records the original synchronous PATCH implementation. Step
39.3.2.5 supersedes its PATCH response and wait behavior with the
[asynchronous contract](#asynchronous-operation-status). Password handling
retains the synchronous contract.

The authenticated development image adds PATCH `/api/v1/config` and POST
`/api/v1/system/password`. GET routes keep their previous response contract.
Mutation requests require Content-Length and, for browser clients supplying
Origin, an HTTP origin matching Host. The server rejects misplaced media
types (415), oversized bodies (413), and malformed or incomplete JSON (400).
Body receipt has a five-second deadline. Nesting is capped at 12.

PATCH accepts an object of up to 4,096 bytes with Content-Type
`application/merge-patch+json` and one strong boot-scoped If-Match value.
Missing If-Match is 428, malformed preconditions are 400 and a nonmatching
revision is 412. The Arduino owner checks the revision, recursively merges
writable objects and replaces arrays wholesale, and decodes the resulting
canonical document through the schema 25 codec. See the
[writable-property mapping](#configuration-patch-properties). A replacement NTP array accepts one to three
entries. Missing optional server slots are represented as empty strings
in the canonical three-slot configuration response. Null deletion, unsupported or protected fields,
and schema or application validation failures produce 422. No-op patches
preserve revision and save timing. Effective edits increment once and
reuse runtime handoff and five-second trailing deferred persistence.
Header values describe the returned snapshot. Runtime handoff does not
confirm that consumers have applied the update.

Password POST accepts an object with exactly one `newPassword` member, a 1?64 byte
printable ASCII string (space through tilde), under a 256-byte request
limit with Content-Type `application/json`. Spaces and punctuation are
preserved. The owner persists a freshly salted SHA-256 verifier
using the existing staged NVS selector. Success is 204 with an empty body
and does not mutate application configuration, its revision or LittleFS. Password
persistence failure returns 500. Factory reset restores the publicly known
default.

Mailbox contention and timeouts return 503. A deadline before claiming
cancels the request, while a claimed timeout returns `outcome_unknown`
with an operation ID. Owner wait budgets are two seconds for PATCH and
runtime commands and five seconds for password change. Clients can
reconcile PATCH via GET.
For password changes with unknown outcome, allow the operation to finish
and then check authentication before attempting another update.

The HTTP stack increases from 6,144 to 8,192 bytes (+2,048 B per listener)
because the previous read-only high-water mark left 760 B and the new
handler nests bounded JSON parsing under the existing request and auth
frames. Actual stack, minimum free heap, verification latency and watchdog
margin needed manual measurement before Production enablement.
Fast salted hashing leaves copied NVS records inexpensive to guess offline.
Plain HTTP Basic permits interception and replay. Change the public default,
use a strong unique password and restrict deployment to a trusted local
network. Never expose the device directly to the internet.


Authenticated mutation header errors may discard a declared body up to
6,144 bytes through a 128-byte scratch buffer for at most 500 ms before
responding. This does not raise accepted body limits. Requests with
`Expect`, larger bodies, and incomplete uploads can close with unread data,
so complete delivery of a rejection in these cases is not guaranteed.


GET /api/v1/config copies the accepted configuration, ETag revision and
persistence/restart metadata without submitting a mailbox request.
LittleFS save and verification occur outside the snapshot critical section.
A GET during saving can still return pending. Subsequent GETs observe saved
or failed once the owner publishes that state. Resource-unavailable responses
remain possible if the request-local snapshot cannot be allocated or the
listener is stopping. PATCH and password changes retain the mailbox deadline.


### NTP diagnostics

`GET /api/v1/diagnostics` includes an `ntp` object in the existing response.

| Field | Meaning |
| --- | --- |
| `status` | `waiting` until the first successful callback, `synchronized` through twice the active interval, `overdue` beyond twice the interval, or `simulated` in explicit simulation mode. |
| `hasSynchronized` | Whether native SNTP reported a success this boot. Remains true through disconnects, reconfiguration and overdue status. |
| `lastSuccessfulSyncUtc` | UTC Unix epoch seconds from the last successful native callback, or null before the first success. |
| `syncAgeMs` | Monotonic milliseconds since that callback, or null before the first success. |
| `successfulSyncCount` | Successful native callbacks this boot, saturating at the maximum unsigned 32-bit value. |
| `activeSyncIntervalMs` | Interval applied to native polling, or null before polling has started or in simulated mode. An offline edit to the server list or interval becomes active after reconnection. |

An overdue reading is informational. Display time continues to use the ESP32 system clock.
The System page renders timestamps in the browser's default locale and local timezone.
