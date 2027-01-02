# Architecture

Matrix Clock is standalone ESP32 Arduino firmware built with PlatformIO. [main.cpp](../src/main.cpp) assembles hardware, events, display, configuration and services.

## Startup and task ownership

1. Initialize hardware and run the power-on self-test synchronously.
2. Initialize the event queue and subscriptions, register views, establish LED transmission quiescence before initializing LittleFS and credentials.
3. Load and apply the configuration and register scheduler topic policies centrally before starting services. DateTimeService starts before the display task and waits for registration to freeze before publishing scheduler notifications. Once the display task exists, register and subscribe its scheduler consumers. Register TelemetryService on the existing application task and subscribe it to `AmbientLightChanged`, `PresenceChanged`, `IndoorTemperatureChanged` and `WeatherChanged` before freezing scheduler registration. Start ButtonService after the freeze and print the serial startup health report. Arduino's loop owns configuration transactions and accepts resolved-location messages.

Standard application execution is unconditional in both profiles.

| Owner | Core | Responsibility |
| --- | --- | --- |
| [DisplayEngine](../src/display/DisplayEngine.cpp) | 1 | Drain application events, dispatch to listeners, update display state and render |
| [WiFiService](../src/services/WiFiService.cpp) | 0 | Manage connectivity, provisioning and the published IPv4 snapshot |
| [DateTimeService](../src/services/DateTimeService.cpp) | 0 | Synchronize UTC with NTP and publish clock state |
| [WeatherService](../src/services/WeatherService.cpp) | 0 | Own the weather snapshot, run geocoding and HTTPS, schedule retry and expiry |
| [ButtonService](../src/services/ButtonService.cpp) | 0 | Poll and debounce buttons, classify gestures and publish input events |
| Arduino setup and loop | 1 | Own ConfigurationManager and commit validated resolution results |

[AppTopics](../src/app/AppTopics.h) defines scheduler topics and policies.
[EventScheduler](../src/events/EventScheduler.cpp) carries migrated notifications
from DateTimeService, ButtonService, AmbientLightService, PresenceSensorService,
IndoorTemperatureService and WeatherService. Display consumers run on the display
task. The approved topic names, IDs, priorities and replacement policies are
recorded in [ADR revision 9](EVENT_SCHEDULER_ADR_Rev9.md#2-topic-and-execution-decisions-ar-0711).
The current integration uses `PayloadManager` with
`ManagedHeapBackend` provisionally and the inline payload fast path disabled.
Legacy `AppEvents`, `EventQueue` and `EventDispatcher` temporarily coexist for
unmigrated paths, including `SettingsUpdated`. Migrated topics use a single
publication and delivery path.

TelemetryService runs in the existing application task with no dedicated task.
It provides canonical typed snapshots, single-writer/multiple-reader
synchronization, typed freshness evaluation and typed admission policies.
Views and REST read the canonical snapshots. DisplayEngine subscribes directly
to ambient light and presence notifications for display control.

The fields in `SettingsResult` were reordered to fit the legacy 64-byte event payload.

Scheduler dispatch returns from the non-inlined `prepareDelivery()` before
invoking application callbacks. The payload lease is released before delivery
activity ends. The display loop keeps its frame and reporting state on the
task stack and calls three non-inlined helpers: `applyPendingPolicies()`,
`reportDisplayState()` and `reportDisplayStatistics()`.

## LED transmission and flash coordination

Step 39.6 maps the smoothed global brightness scalar before presence restriction
and power limiting. Composition and individual RGBW channels use the existing
path, as do RMT transmission and power limiting. The display task owns the
256-byte LUT and consumes gamma via the existing brightness policy handoff.
Gamma 1.0 bypasses the LUT exactly. At other settings, zero maps to zero and
the nonzero mapping is `max(1, round(255 * pow(input / 255, gamma)))`.

Step 39.5 publishes diagnostics from existing service owners through REST.
The matrix power model accounts for completed transmissions, and display
performance separates rendering from completed transmissions. Flash protection,
configuration persistence, network, scheduler and HTTP counters feed the Web
diagnostics alongside resource, storage, NTP, weather and location snapshots.

The modern ESP-IDF RMT TX driver is standard in all build environments.
It replaces NeoPixelBus and legacy RMT and uses 512 RMT memory symbols.
DisplayEngine is the sole runtime LED submission authority. Transmission is
asynchronous, with fixed staged and active buffers, an immutable in-flight
payload, completion tracking and bounded fault handling.

FlashWriteCoordinator uses a generation-aware drain, protection and resume
handshake for LittleFS configuration transactions, NVS credential
mutations, restart and factory reset. Logical rendering continues while
physical transmission pauses. Resume applies a 100 ms post-flash holdoff
and forces a physical refresh. Brief animation pauses during persistence
are acceptable. Optional `MATRIX_FLASH_PROTECTION_TRACE` defaults to disabled.

## Buttons

ButtonService runs at priority 1 with a 4,096-byte initial stack. It samples active-low GPIO
inputs every 10 ms and debounces each input for 30 ms using monotonic time. It
publishes `ButtonStateChanged` with typed `ButtonStateData` at Normal priority
with FIFO delivery and no pending replacement or retention. The payload carries
the button ID, action, sample timestamp, press ID and AUX generation. Only
accepted publication succeeds. Failed initial `Pressed` admission cancels the
gesture for that physical press.

[InputController](../src/app/InputController.cpp) receives button events on the display
task. Outside settings, SELECT short press advances through available views in sequence order,
including manual-only entries, and restarts the manual timeout. SELECT long press or SET
short press opens settings. A SET press that dismisses a brightness overlay consumes that
gesture. PLUS and MINUS adjust brightness outside modals.

AUX has independently configured short, long and double press assignments.
Gesture admission checks the AUX configuration generation so stale input
cannot execute against a replacement assignment. When double press is
assigned, the first short press waits for the double-press window. A
recognized double press suppresses the constituent short presses. An
expired window releases the pending short press, while a long press consumes
its release. DisplayEngine captures the producer's publication watermark
before dispatch, refreshes retained legacy events and dispatches scheduler
notifications before running gesture expiration. The producer publishes the
sample time minus one millisecond as the watermark after all publication
attempts for that sample. Expiration requires a valid captured watermark and
no pending `ButtonStateChanged` for InputController. The point-in-time
`hasPendingNotification()` query includes committed notifications in handover
and partially delivered notifications whose consumer bit remains pending.

Settings and provisioning take precedence over AUX commands. Presence wake
participates in ordinary button activity, while explicit display disabling
persists across presence changes until the display is explicitly enabled.
Brightness-mode changes and restart use the existing transactional owner
paths. On-demand weather refresh goes through the operation scheduler and
the weather service owns the network work.
[AUX action tokens and assignments](CONFIGURATION.md#aux-button)

## Physical settings menu

[MenuNavigation](../src/menu/MenuNavigation.h) traverses static definitions using a four-level
stack and preserves each parent's selection. [SettingsView](../src/views/SettingsView.cpp)
uses the existing modal path outside the view registry. It renders one selected label with
independent appearance and scroll state. PLUS and MINUS select the previous and next item
on taps or repeats. SET enters a submenu or activates the selected item. SELECT backs out
one level or exits at the root, and SELECT long press exits from any level. The display
task associates each gesture with its original modal context so a held button cannot act
in the next context. The menu dismisses after 60 seconds by default, counting from entry
or the last navigation action.

| Submenu | Items |
| --- | --- |
| Display | Brightness Mode, Manual View Timeout |
| Views | Mode for each normal view, including Humidity, Pressure, Copyright and Text |
| Format | Time Format, Temperature Unit |
| Sensors | Presence, Ambient Light, Temperature |
| System | IP Address, Restart, Factory Reset, Exit |

Production bindings reuse enumeration and unsigned numeric editors, read-only
information providers, immediate actions, and short- or long-SET confirmations.
The reusable engine also supports Boolean editors. Editor state is separate from the navigation
stack. Input generations keep held actions from crossing into a new editor or confirmation.
PLUS and MINUS change the draft. SET submits it, and SELECT cancels it. SELECT long
press or inactivity exits the menu and discards any unconfirmed draft.

The menu has priority over the temporary overlay and sequence. Opening it dismisses
brightness feedback and pauses the active entry's duration, manual timeout and scrolling
state. Dismissal resumes the same entry without an exit and re-entry when it remains available. Events still reach
normal views, services continue, and the Arduino loop continues pending saves. Labels that
fit are centered by default and longer labels use the shared scroller. The power limiter
still sees the complete frame.

The menu submits a typed field patch with a request ID through a bounded mailbox. The
Arduino loop compares the original field value against the latest authoritative
configuration, validates a candidate, and applies it in memory. The existing event queue
delivers the result and the current editable values to the display task. An editor
ignores completion IDs that no longer match, while runtime consumers still receive the
applied settings. The pending state prevents duplicate submission. A rejected request
returns to the editor with feedback such as CONFLICT, INVALID VALUE or UPDATE FAILED.
To recover from a conflict, cancel and reopen the editor to read the latest value.
Leaving the menu cancels unconfirmed drafts and confirmations. Submitted requests
remain eligible for application after dismissal. Successful application is separate
from flash persistence.

The configuration owner schedules one five-second deadline for confirmed editor changes.
It writes the latest configuration and can include due brightness changes in the same
save. Independent immediate transactions keep deferred menu fields off flash unless
they explicitly change those fields. Failed writes retry on the owner task. The menu's
preview hook is optional and restores the latest authoritative value; the initial
production bindings use draft-only editing.

Display edits brightness mode and the manual view timeout. Views uses enumeration
editors for one availability mode per normal view. Time switches between stationary
numeric 24-hour and 12-hour presentation using the same layout and separator animation.
System displays the local IPv4 snapshot maintained by the Wi-Fi task.

The physical menu retains operational controls. Advanced appearance editors
were removed. REST and the Web UI provide advanced configuration, and a
physical AUX configuration menu is deferred.

The Wi-Fi task owns the station link and provisioning lifecycle. It retains
the active NVS credentials during verification and holds one temporary
candidate. Only a connection to that SSID with an IPv4 address qualifies
for commit. The configuration owner performs the existing NVS write
and serializes it with factory reset. The candidate address stays
unpublished during verification. Cancellation, failure and a 10-minute
inactivity timeout discard the candidate. Stored credentials remain
available for normal reconnection. With no stored credentials, timeout
leaves the service idle until an explicit request.

The Wi-Fi task starts and stops SoftAP, handles bounded captive DNS
requests and collects asynchronous scan results. The provisioning-only
ESP-IDF HTTP server uses its own transient task so socket receives and
sends cannot block radio polling. Its accepted sockets are bound to the
AP interface. Handlers also require the AP local address and an associated
client IP. Normal REST remains unavailable while the portal is open.
Scan results are copied into twelve bounded slots and driver results
are released. A verified and saved candidate keeps the portal open for
eight seconds to report the station address before teardown.

Settings → System → Wi-Fi Setup uses local confirmation and calls the
Wi-Fi service request mechanism. The display task presents setup as a
modal view using the existing presence override and sequence pause.
Button routing uses modal gesture generations so the activating SET
press cannot cancel setup. The view reads access details through the
private snapshot and clears its text buffers after rendering. Setup
does not change brightness or power-limit policy.

Authenticated station reconfiguration shares the Wi-Fi task, scan buffer
and candidate verification. It uses the existing system-operation gate.
The HTTP handler stages one candidate and releases it to the Wi-Fi task
only after the acknowledgement send succeeds. The owner commits credentials
after verification. The station result remains available after reconnect.
Station mode keeps SoftAP and captive DNS off. The REST listener manages
mDNS registration for its current station address.

The sequence stores order and duration and can repeat a view. AUTO participates in
automatic cycling through positive-duration slots and in SELECT navigation. MANUAL
participates in SELECT navigation. OFF is skipped in both and cannot be activated
explicitly. Registration and event delivery are unchanged by availability. Settings,
overlays and POST are outside the normal sequence.

The Arduino loop validates mode changes and appends a factory-duration slot when an
absent view becomes AUTO. The settings result carries the appended view ID index so
the display task can update its sequence alongside availability. A MANUAL view with
no configured slot appears after the sequence in stable view ID order. The display
keeps an available active view while automatic cycling is suspended and prefers an
automatic replacement if the underlying view becomes OFF. Settings and overlays
retain their priority during reconciliation.

Restart and Factory Reset use the same bounded mailbox as editor requests. The Arduino
loop serializes them with storage operations. Restart flushes confirmed settings and
queued brightness changes before rebooting. Factory Reset uses an NVS reset marker to
recover changes spanning LittleFS and NVS, discards pending saves and restores validated
compiled profile defaults. The display task only submits the confirmed requests and
shows pending or failure feedback. [Reset recovery](CONFIGURATION.md#factory-reset-and-restart)

The physical menu contains essential operational settings. Production Basic
includes embedded web administration over the authenticated, versioned REST
API on the station network. Both interfaces share ConfigurationManager and
application services. Deploy on trusted intranets. Mobile and home automation
clients remain future work.

## Display

[ViewRegistry](../src/display/ViewRegistry.cpp) resolves configured names. [DisplaySequence](../src/display/DisplaySequence.cpp) controls rotation while the display engine coordinates modal views. The eight normal views are Time, Date, Indoor Temperature, Outdoor Temperature, Humidity, Pressure, Copyright and Text.

Forward and backward navigation traverse eligible normal views. AUX
`selectView` temporarily presents any normal view, including one configured
as Off or absent from the sequence. A static temporary presentation lasts
five seconds. Scrolling completes at the end of a scroll cycle. The engine
preserves and restores the underlying view and scroll state.

Explicit display enablement, automatic cycling and background effects are
runtime controls. These toggles leave persistent configuration and sequence
membership intact. Copyright shares the TextView renderer and has its own
mode, appearance and presentation. Its configuration-defined text is
protected from REST and Web UI writes.

Views draw through [Graphics](../src/graphics/Graphics.cpp) into a [FrameBuffer](../src/graphics/FrameBuffer.cpp) using the 5 × 7 font. The display controller coordinates brightness and output. The brightness controller interpolates changes, and the power limiter estimates current before [LedMatrixDriver](../src/display/LedMatrixDriver.cpp) sends pixels through NeoPixelBus. POST uses the graphics path before handing ownership to the display task. The display task continues to report frame rate, stack headroom, brightness and power limiting from its own state. The Basic startup report reads system, storage and service status without reading driver state.

The display task resolves the active view after dispatch and sequence updates, then clears the
entire framebuffer through [BackgroundRenderer](../src/display/BackgroundRenderer.h) using that view's effective solid or animated background. Configurable views compose shared
appearance settings. The selected background type, paints, effect settings and timing
come from the same source. A shared global clock runs across view changes and
hidden intervals. Each normal view restarts its local clock on activation.
Effect selection can reset the corresponding clock. Inheritance and master
override changes select an existing clock, so hidden backgrounds need no frames
to keep time. Local brightness scales the foreground and background independently,
and drawing replaces foreground pixels directly. A hidden clock colon uses the background
color. Settings has its own configurable appearance. The driver combines global
brightness with the existing power limit using the complete frame. Global brightness zero
sends black pixels while rendering, event dispatch and services continue.

The effect registry drives the renderer, configuration codec and validator,
physical choice editor and REST discovery used by the web interface. The
added effects render into the same framebuffer. They use integer phase and
RGBW interpolation, with a compile-time radial lookup for Ripple and
stateless per-pixel lifecycle selection for Twinkle. The catalogue and speed
endpoints are in the [configuration guide](CONFIGURATION.md#view-and-overlay-appearance).

Temperature views resolve their optional local foreground gradient from the
latest valid retained Celsius reading. Global foreground selection retains
precedence. The same result paints the icon and value with local foreground
brightness once. The background timeline and view duration pipeline remain
independent of that colour choice.

Production Basic and standard Wokwi Basic receive outdoor temperature only
from WeatherService. The isolated temperature fixture uses WeatherService to
publish synthetic readings through the same event contract. Both Wokwi and the
fixture build flag are required to compile the synthetic acquisition path.

Graphics measures and renders the same sequence of glyphs for text and independently
colored symbols, with spacing only between glyphs. [HorizontalScroller](../src/graphics/HorizontalScroller.h) calculates a
horizontal position from monotonic elapsed time and presentation settings. Each consumer
owns its state, and the renderer clips to the consumer's viewport. Views reset their state
on entry. Changes to the glyph sequence, viewport width or presentation restart timing. A
blinking glyph keeps its place in the measured sequence. TextView uses the
same presentation path as other text views. Overlays can use the same graphics and
scroller APIs independently of the view registry.

Normal views expose presentation completion separately from animation and
duration. The scroller uses the measured viewport and rendered positions. Clip
and fitting content complete after the first rendered frame. Once waits for
a rendered forward endpoint and its visible end delay. Bounce waits for the
outbound and return legs, including initial, far-end and final starting-position
dwells. The final dwell is shared with the next cycle's initial dwell. Loop waits
for the measured text width plus the gap to travel once, after its initial
delay. Loop presents the starting position at completion even if a sparse
frame missed the wrap. Bounce uses the same continuous phase for rendering
and completion. Menus, brightness overlays and presence OFF
pause normal foreground scrolling. Animated background time is independent.

The tracker supports 1,529 columns and uses a 192-byte bitset plus a two-byte
uncovered count. Unsupported loop widths stay incomplete until the safety
deadline. An incompatible glyph, viewport or presentation change resets
unfinished coverage without restarting the activation safety deadline.
Completion stays latched for the activation. Blink
visibility does not change the content identity.

DisplayEngine combines completion with the per-view policy and the active
automatic entry duration or global manual timeout. The engine shifts both the
activation timer and scroller timestamps when a modal or overlay releases the
normal view. SELECT and availability reconciliation still take priority over
duration. Menus and overlays keep their existing duration logic.

The display task renders a modal first, then an active temporary overlay, then the
sequence view. The overlay owns copied content and its own scrolling state. Behind it,
automatic cycling and the manual timeout pause, while event dispatch continues. Dismissal
releases the pause without re-entering the underlying view. Brightness feedback uses its
own colors, relative brightness, alignment and scrolling, with the same global brightness
and power limiter as the rest of the display. Short content aligns statically. Oversized
content scrolls, and the timeout extends through the forward traversal and endpoint
delay. A new adjustment refreshes the timeout.

Brightness input publishes changed percentages through a small synchronized handoff.
The Arduino loop waits for five seconds of inactivity and asks ConfigurationManager to
patch the latest configuration. A generation check protects newer adjustments during
a save, and failures retry after five seconds. LittleFS remains on the configuration owner.

[OutdoorTemperatureView](../src/views/OutdoorTemperatureView.cpp) and
[IndoorTemperatureView](../src/views/IndoorTemperatureView.cpp) read the
weather and indoor temperature snapshots from TelemetryService.
The existing `indoor` and `outdoor` registry IDs still select the two views. Their shared
[TemperatureView](../src/views/TemperatureView.cpp) handles formatting, units, unavailable data
and drawing. It reserves one pixel at each edge and leaves at least one blank column between
the icon and right-aligned text. Wider values that need that space use centered text, as does
the icon-disabled layout.

## Weather and location

WeatherService keeps its existing task and waits for enablement, Wi-Fi and successful NTP synchronization.
The task shares idle priority on core 0 so certificate verification can run without starving the idle watchdog in Wokwi. It calls LocationResolver once a suitable unresolved lookup is due, then uses an
`IWeatherProvider` with a resolved location snapshot. OpenMeteoProvider translates the remote
response into a bounded, provider-independent WeatherData payload. WeatherService
publishes `WeatherChanged` at Low priority with ReplacePending. The display task
renders updates and performs no network work.

The single request includes current humidity and mean sea-level pressure
plus five hourly pressure values. The provider selects the three-hour target
by timestamp and publishes only the trend with the current values. Nonfinite
measurements are unavailable independently. [WeatherView](../src/views/WeatherView.cpp)
renders both views from the canonical weather snapshot on the display task.
Inline 5 by 7 masks share a layout key so changing a
trend does not restart horizontal movement. See [weather settings](CONFIGURATION.md#outdoor-humidity-and-atmospheric-pressure).

Dedicated one-slot FreeRTOS queues carry the latest location request and result
by value. The Arduino loop issues a location-specific generation and applies only
a matching result to the latest configuration. Relevant lookup changes and Factory
Reset invalidate outstanding work. Unrelated settings retain the generation.
The weather task retries result publication, and the loop retries transient
persistence failures without requesting another lookup. The weather task can
use its resolved fix while persistence is pending. Wall time validates certificate
dates and observation timestamps. Monotonic time drives scheduling and expiry.
A repeated observation cannot extend its previous expiry.

## Ambient light

AmbientLightService runs on core 0 at priority 1 with a 4,096-byte stack.
It owns sensor communication and scheduling. ConfigurationManager provides
a copied ambient policy through the Arduino loop; the task lock covers only
that copy. Production initializes Wire centrally in the sensor owner and
uses bounded BH1750 transactions. Wokwi reads only its simulated controls.

`AmbientLightChanged` carries lux, the monotonic timestamp of the last valid
sample, measurement validity and sensor availability. Every valid sample is
published, including unchanged lux. The Low-priority topic uses ReplacePending.
A rejected publish
leaves the latest state pending for retry. Stale and individual invalid samples
can coexist with an available sensor. Recovery is announced on a valid read.
DisplayEngine and TelemetryService subscribe to the notification.
AutomaticBrightness updates an asymmetric elapsed-time EMA for each fresh sample,
including in manual mode. It applies logarithmic interpolation, user correction,
limits and hysteresis against the accepted target. The existing BrightnessController
transitions to that target. View-relative brightness and PowerLimiter keep their
existing positions in the rendering pipeline.

Before a usable sample, automatic mode waits at fallback. An invalid sample can
hold the last accepted target while the sensor is available and the last valid sample
is fresh. Unavailability or expiry selects correction-independent fallback. A fresh
recovery sample reseeds the filter. The display task checks freshness even without
events. Authoritative automatic policy updates reach the display through a copied
latest-value handoff. Existing input and settings paths own manual level, mode and
correction changes.


## Presence acquisition

PresenceSensorService runs on core 0 at priority 1 with a 4,096-byte stack.
Production drains up to 320 bytes per poll from Arduino's UART2 and parses
Hi-Link basic and engineering reports with the in-tree read-only
`Ld2410Parser`. There is no added library dependency. Wokwi produces reports
every 100 ms while healthy. Both
paths share the acquisition monitor, config handoff and event publishing. Each
healthy report refreshes the monotonic timestamp. A 500 ms report gap invalidates
the sample. Consecutive missed report windows mark it unavailable and schedule
a retry. The configured stale timeout independently invalidates an aged sample.
Disabling stops acquisition and retries and publishes invalid, unavailable state.

`PresenceChanged` carries moving and stationary flags, validity, availability,
the last valid monotonic timestamp, a transition generation and the current
absence interval's start timestamp. The Normal-priority topic uses ReplacePending.
DisplayEngine and TelemetryService subscribe to the notification.
A valid absent report has both target flags
clear. The monitor advances the generation on a valid presence transition or
the first valid observation in a new epoch. Stale gaps, unavailability and
disablement end the epoch. Transient invalid reports within the freshness
window preserve the previous observation for hold behaviour.


## Presence-driven display inactivity

PresenceController runs on the display task and consumes scheduler-delivered presence
reports. The first fresh absence starts inactivity timing. Repeated absences
renew freshness and leave the original deadline intact. A fresh presence clears
the inactivity timer. Temporary invalid reports retain the last valid state
until its freshness limit. Startup, disabled, stale and unavailable states
fail open to ACTIVE. Recovery starts a new observation epoch. The controller
uses the generation and absence start to recognise a new interval even if an
intervening present report was replaced. It uses the later of the interval
start and any local button activity or interaction override dismissal.
Continuous absence preserves local renewals.

ACTIVE uses the normal global brightness. After expiry, the configured mode
selects DIMMED or OFF as alternative inactivity states. DIMMED scales the
current global brightness before power limiting, with an internal minimum of
one, and continues normal rendering. OFF clears the physical RGBW or RGB
output once and pauses normal view timing, scrolling and rendering while the
task still dispatches events and updates normal brightness. The existing pause
accounting shifts visible-time and scrolling timestamps on resumption.

Menus and overlays override the restriction while visible. They receive normal
brightness and continue to suspend the underlying presentation. The display
task observes their combined visibility and restarts inactivity when the last
override ends during fresh absence. A direct handoff between overrides keeps
the display active.

ButtonService still publishes debounced gestures with the same timing and
cancels recognition if the initial press cannot be queued. InputController
records routing per button at the first press. ACTIVE and DIMMED presses
reset inactivity and retain normal actions. An OFF press resumes the display
and suppresses its complete gesture, including repeats, long presses and
short presses emitted on release. Another button can act after wake while the
initiating button remains suppressed. The next press replaces that button's
route, including after a dropped terminal event. The existing modal and editor
context checks continue to apply.
Recognised hold and repeat activity refreshes inactivity while absence
reports continue renewing only sensor freshness. Before classifying a press
as wake-only, the display task applies the presence state from any snapshot
already dispatched in that batch.

## Shared view and overlay appearance

Schema 14 groups the brightness overlay and settings menu under
`DisplayOverlaysConfig`. Normal views and both overlay configs compose
`ViewAppearanceConfig`. It supplies shared foreground and background scaling,
overlay defaults and value equality. The same appearance codec and validator
serve all components. Settings, temporary overlays and normal views keep their
existing priority and independent scrolling state.


## Physical sensor settings

Format replaces Time in the root menu between Views and Sensors, with System after
Sensors. Sensors contains Presence, Ambient Light and Temperature. Visibility predicates read the latest
authoritative settings snapshot on the display task. When a selected item
becomes hidden, navigation selects the first available item. Hidden values
remain in configuration.

Sensor edits use the existing draft, confirmation, targeted transaction,
conflict detection and deferred save flow. The owner task reconciles sensor
and presence policy settings before returning an accepted edit. The menu
remains an interaction override. Closing it during fresh absence starts a new
inactivity interval under the current policy.

The settings view subscribes to retained ambient samples. The Light Level
screen formats raw lux or a status from the newest event and its age, without
starting a read. Identical formatted text keeps the existing scroll position.
The temperature screen consumes retained indoor samples and shows the live
value or a status using the same status terminology. Both temperature views
and the menu use a shared Celsius-to-display conversion. Confirmed settings
update all three consumers on the display task.
Sensor disablement invalidates retained measurements. Presence restores active
output and automatic brightness uses its configured fallback until fresh
measurements recover.

## Indoor temperature acquisition

IndoorTemperatureService is the sole producer of `IndoorTemperatureChanged`.
It runs on core 0 at priority 1 with a 4,096-byte task stack. Production reads
the MAX6675 using a bounded 16-bit GPIO transaction. Wokwi reads a local ADC
and fault switch. Both use the same conversion schedule, failure threshold,
staleness, retry and recovery logic.

The retained, replaceable event carries Celsius, the last successful
measurement's monotonic millisecond timestamp, validity and availability.
Each successful sample refreshes the timestamp and is published even if unchanged.
The first invalid or stale reading clears validity while retaining the last
successful timestamp. At the configured consecutive-failure threshold, availability
also clears and timed retries begin. A successful retry restores validity and
availability. IndoorTemperatureView consumes the event on the display task
and uses its existing unavailable presentation. The acquisition service owns
freshness. The view uses the published flags.

Step 31.1 satisfied the functional indoor view requirements. Step 31.2 added
framebuffer regression coverage for retained delivery, successive readings,
invalid states, recovery and scroll continuity across equivalent formatted
readings. Step 31.4.3 added shared expiry on the display task. Acquisition task
liveness diagnosis remains open.

## Measurement expiry on the display task

The acquisition services own measurement validity and availability. The display
task applies one freshness policy to retained indoor temperature, weather,
ambient light and presence events. The three sensor streams use the published
monotonic sample timestamp and current configured timeout. Weather carries the
remaining provider lifetime at monotonic receipt, including any age already
accumulated upstream. Unsigned elapsed time handles monotonic rollover.

The dispatcher checks incoming retained measurements before delivery, then
refreshes retained state after draining the queue on each display iteration.
Expiry replaces the retained snapshot and delivers one stale update to existing
listeners through the same event type. It does not enqueue another event.
A late subscription refreshes retained state before replay. The expiry pass runs
even during menus, overlays and presence blanking. The settings readouts and the
ambient and presence controllers retain their consumer safeguards. Expired indoor
and outdoor readings render as `--?`. The indoor settings readout shows STALE.
Ambient brightness falls back and presence fails open to ACTIVE. Expiry preserves
sensor availability, and a fresh sample restores normal consumption. This detects
stale data after publication stops and does not diagnose or restart a task.
Presence expiry fails open without renewing the sensor interval. On resume,
temperature rendering uses the latest delivered value or stale state, and the
existing presentation key determines whether unfinished coverage restarts.
This keeps measurement expiry independent of the view's pause and duration clocks.

## Owner-mediated configuration operations

The Arduino loop serializes the existing settings and background mutations
with the configuration mailbox. The mailbox owns one caller-allocated request
until its matching result is collected or an abandoned claim finishes. Only
slot state and pointer transfers occur under the critical section. Contending
callers receive a busy result and keep ownership of their unsubmitted storage. Snapshot
values and revision are copied together by the owner, with persistence and
runtime status. No NVS credential is included. Boot-scoped revisions combine
16 bytes of platform entropy with the existing revision counter.

For an edit, the owner projects the existing typed editable settings and
service groups onto the current configuration, then validates the full
candidate before accepting one revision. Live settings use existing sensor
handoffs and the FIFO settings event. Runtime status reports pending handoff or
handed off. It makes no claim that all consumers have applied the update.
Startup service settings retain their runtime values until restart.
Confirmed mailbox and menu edits share the existing deferred settings save and
retry. An intervening location or brightness save preserves pending settings
and startup service changes.

### OperationScheduler

One scheduler permit serializes the memory-intensive sections of configuration
GET, PATCH execution, settings and location persistence, restart, factory
reset, weather retrieval and geocoding across tasks. Configuration GET,
deferred saves and location persistence use normal priority. PATCH and system
operations use high priority, and weather and geocoding use low priority.
Priority and bounded bypass govern pending work. The active operation releases
its lease after its allocation-intensive work is cleaned up. The scheduler
does not cover every network, Wi-Fi or HTTP operation.

## Authenticated HTTP access

Production and Wokwi use the same authenticated native HTTP listener and
shared web assets.
The Wi-Fi service owns listener start and stop based on connectivity
and application permission. It can stop the listener without blocking the
Arduino configuration owner. Stop signals bounded synchronous exchanges to
abandon or cancel their wait. REST restart and reset seal mutation admission
before reboot or reset recovery while status remains available if the listener
and authentication are available.
The existing dual OTA partition layout is unchanged.

Configuration GET copies a coherent snapshot under the publication lock and
serializes it with the existing codec. PATCH and REST system commands use
one bounded asynchronous mutation slot. Password and navigation use the
synchronous mailbox. The
display task publishes a coherent copy of its runtime state and four retained
measurement events after the freshness pass. The handler rechecks expiry at
response time using the same freshness logic. The Arduino loop samples
LittleFS usage on startup and after successful writes, and the server reads
that cached copy. HTTP handlers never touch the sensor hardware, dispatch
events or read mutable configuration directly.

The development listener and persistence logs use the same internal
byte-addressable heap scope as REST diagnostics. The weather service uses
Arduino's broader internal heap scope. See the
[heap sampling notes](DEVELOPMENT.md#heap-diagnostic-semantics).

### Step 33.4.1 administrator authentication

The HTTP task authenticates registered endpoints and route-error callbacks
through one dispatch gate. The request checks the NVS selector under a short lock. An absent custom
record uses the default password. A selected version 2 record is copied under
the lock and verified with salted SHA-256 after releasing it. The owner
stages the inactive slot before writing the selector. The Arduino owner is the only NVS writer for this
record, including during factory reset. The handler checks
permission again after verification. The server retains no authenticated
session. The credential record stays outside configuration snapshots.

### Step 33.4.2 mutation handoff

The HTTP task receives PATCH into the shared mutation slot and publishes it
before sending the acknowledgment. The Arduino owner parses the payload, checks
the patch revision and merges against the canonical JSON of its current
configuration. It releases the parsed patch before candidate validation and
the canonical JSON document before applying the typed candidate. Password
operations share the reset barrier and wipe their password exchange on
completion, cancellation or abandonment. The response for a password
change contains no configuration snapshot.

Manual brightness changes use the existing display settings event and
supersede an earlier pending manual brightness save. The configuration
owner keeps saved values for deferred-write isolation. Step 34.4.3.1
applies text content and appearance on the display task.

### Step 33.4.2 configuration snapshot publication

GET /config copies the accepted configuration and metadata from the
configuration manager under the same short critical section used for
owner publication. The owner prepares candidates and performs LittleFS
and NVS work outside that section. GET can report an accepted revision with
pending persistence once its scheduler permit is available. Save completion
publishes its new persistence state with the accepted revision. GET
reuses a request-local snapshot, which is released before sending the
encoded response. The HTTP task holds the permit through encoding, transmission
and response-buffer cleanup.

### Step 33.4.3 runtime command ownership

Navigation uses the synchronous REST request mailbox.
Only the display task can claim navigation. It uses the same manual
view selection as physical input, rejects modal, overlay or blanked
states, and returns its own resulting display snapshot. It does not
renew presence or mutate configuration.

HTTP stages restart and reset and publishes them only after a successful
202 send. The Arduino owner reserves the settings system-operation gate
and claims the command once its permit is available. It suspends mailbox
admission and freezes brightness changes during execution. Restart flushes
pending settings and brightness before reboot. Factory reset uses the existing
durable marker and boot recovery. Physical system operations share the mutation
slot's exclusion and retain their existing menu path.

## Step 34 embedded web interface design

The proposed Wokwi interface adds bounded LittleFS asset streaming to the
existing authenticated HTTP task. The browser renders the application,
owns page drafts and serializes its requests. REST mutations keep the
existing owner and ETag boundaries. Step 34.4.1 adds explicit schema 16
editor paths. Step 34.4.3.1 makes sequence and appearance changes live.
The loop submits curve and location changes using the existing display
and weather handoffs. See the [approved web interface design](WEB_INTERFACE.md).

Step 34.2 registers three exact GET routes on the existing Wokwi listener.
The shared authentication gate runs before the file is opened. The HTTP
task streams the selected LittleFS file through a request-local 1,024-byte
heap buffer with chunked HTTP sends. File handles and the buffer are
scope-bound. No application lock is held across socket writes. The
configuration owner still writes only its own persistence paths.

Step 34.6.2 maps the same routes to precompressed files on Wokwi.
Representation selection runs after authentication and before LittleFS is
opened. The HTTP task sends the compressed bytes through the same bounded
streamer, and the browser decompresses them. Configuration files stay
uncompressed and retain the existing owner and persistence paths.

### Live Display and Overlay handoff

The Arduino loop commits the validated candidate and publishes the existing
SettingsUpdated event. The display task reads the newest accepted Display
configuration under the existing snapshot lock, copies it only when the
revision changes, and releases the lock before touching views, overlays or the
sequence. One display-task scratch configuration keeps the copy off the
render stack. No additional task or queue is used. The existing brightness
mode, manual brightness and automatic policy paths remain in use.

A sequence replacement resolves configured IDs through the existing
registry. Matching prefers the same view and duration occurrence, then
the same view occurrence. If no eligible match remains, selection proceeds
from the old position with wraparound. Appearance and duration updates
preserve unrelated dwell and presentation state. Settings overlay changes
preserve the menu session. The active brightness overlay recalculates
its duration and scroll endpoint. Color-only edits preserve scrolling.


### Live DateTime configuration

The DateTime task reads the latest accepted revision from the configuration
owner's existing snapshot lock on its one-second publication cadence. Timezone
changes update the process POSIX timezone and are reflected in the next
`DateTimeChanged` notification, including local date rollover. DateTimeService
publishes typed `DateTimeData` at Normal priority with pending replacement and
no scheduler retention. TimeView and DateView consume it on the display task.
The service uses the ESP32 UTC clock in NTP mode and remains the authoritative
date/time owner. Persistence proceeds independently on its existing schedule.

Native SNTP uses immediate system time correction. The ESP-IDF interval setter
only updates the delay used when lwIP schedules its next successful poll.
An active server or interval change stops native polling before replacing the
server buffers and restarts it once with both latest settings. Reconfiguration
waits for connectivity. Network interruptions without a configuration change
leave native polling and its existing retry timers in place. Neither a timezone
change nor an overdue diagnostic triggers an SNTP restart.

The native callback captures UTC seconds, monotonic time and a success count
under a short critical section. Readers take a coherent snapshot of those values
and the active interval. Overdue status leaves valid clock and date rendering
active, including subsequent forward and backward corrections.
See [ESP-IDF SNTP](https://github.com/espressif/esp-idf/blob/v5.5.5/components/lwip/apps/sntp/sntp.c#L27-L119)
and [lwIP poll and retry scheduling](https://github.com/espressif/esp-lwip/blob/fd432e4ee2cfb7f7f1c7eb7227e0173412e7b84e/src/apps/sntp/sntp.c#L478-L553).

The DateTime task also logs its initial synchronization status and subsequent
transitions from the same snapshot used by diagnostics. The callback, existing
retry schedule and overdue threshold are unchanged.

The Dashboard reads operational weather from Sensors and NTP state from
Diagnostics through the existing serialized, page-scoped poller. System
uses that response for technical device diagnostics. The NTP fields remain
available through REST. Services exposes DateTime, location and weather
configuration, and Dashboard displays the resolved weather location.

### Live Weather, Location and Sensor configuration

The Weather task reads the accepted weather policy and location request
together under the existing configuration snapshot lock. It checks this
snapshot before work and again after blocking network calls. An epoch
changes when location inputs or Weather enablement change, so an older
response cannot publish a valid observation for the new settings. The
display freshness policy invalidates retained observations from older
epochs. The configuration owner still validates asynchronous geocoding
results by location generation and persists accepted coordinates.

Update and retry deadlines use elapsed time from the last request
completion and the latest interval. Retry-After remains a minimum delay.
Request timeout applies to the next request. Sample age at reception plus
monotonic time determines how live stale-timeout changes affect freshness.
Disabled weather suspends retrieval and geocoding until enabled.

The application owner submits accepted sensor policies to the existing
service tasks and display task. Disabled sensor streams publish unavailable
measurements and begin fresh sampling when enabled. The display task retains
the existing automatic brightness fallback and PresenceController. Timeout,
inactive mode and dim level changes are applied against current inactivity
history. Disabling presence uses the existing active fail-open path.

Schema 17 stores location search input in `device.location.searchTerm`.
The existing Weather task sends it to Open-Meteo and applies the existing
configuration epoch and location generation rules. The display task reads
the top-level time format, date format and temperature unit from the same
accepted Display snapshot used for view settings. The physical Time Format
menu uses the relocated boolean through the existing editable settings.
