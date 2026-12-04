# Step 27.4 physical menu engineering review

Review baseline is `main` at `78b51f9`, schema 9. The previous 42 manual Wokwi
checks remain the runtime evidence for Steps 27.3 and 27.3.1. The engineering
review, implemented corrections, host regression results and partial Wokwi Basic
baseline were accepted. Step 27.4 is complete for the current development stage.

## Assessment

The menu can remain the interaction layer for the current product. Configuration
and persistence still have one owner. Local button and reset safeguards were corrected.
The weather handoff remediation and host fault testing are recorded below.
The following checks are deferred to the physical hardware validation milestone
and have no passing hardware result.

- Native LittleFS and NVS interruption recovery on disposable storage.
- Native credential absence verification.
- Actual electrical power interruption testing.
- Investigation of peak allocations at the minimum free-heap point.
- Complete runtime heap and task stack measurements.
- Long-running stability and heap fragmentation assessment.

## Findings

| ID and severity | Evidence and impact | Disposition |
| --- | --- | --- |
| 274-01 High | [ButtonService.cpp](../src/services/ButtonService.cpp#L84), [InputGestures.h](../src/app/InputGestures.h#L17). The queue can drop Pressed. Previously, a later event could arrive without its initiating press. An unfinished earlier gesture could supply stale ownership, and AUX bypasses the ownership check. | Fixed at the producer. Dropping Pressed suppresses that gesture until the next debounced press. Delivered gestures retain their existing mapping. A saturated queue can still drop a complete input. |
| 274-02 Low | [ButtonState.h](../src/services/ButtonState.h#L44). Comparing absolute hold deadlines could emit a hold prematurely when the unsigned timer wrapped. The ESP32's 64-bit monotonic source makes this impractical in device operation, but the behavior is reproducible in a deterministic fixture. | Fixed with wrap-safe elapsed comparison. The host check covers timers on both sides of wrap. |
| 274-03 Medium | [ConfigurationStorage.cpp](../src/config/ConfigurationStorage.cpp#L1231). Reset previously checked whether staged and promoted files loaded successfully. A different valid configuration could pass validation without matching the compiled defaults. | Reset now uses normal staged read-back comparison and compares the promoted primary before proceeding to credential clearing. The isolated manager fixture compares the entire recovered configuration with the compiled profile defaults. |
| 274-04 High | [WeatherService.cpp](../src/services/WeatherService.cpp#L124), [ConfigurationManager.cpp](../src/config/ConfigurationManager.cpp#L428), [main.cpp](../src/main.cpp#L587). Geocoding sends the startup revision once and marks its service copy resolved. A menu or brightness commit can advance the global revision before delivery. A rejected or failed write has no acknowledgement or retry. Weather can work until reboot while the saved location remains unresolved. | Remediated. The owner uses a location-scoped generation and retries accepted results after write failures. The weather task receives replacements by value. Host checks exercise stale and duplicate results, changed-back location, unrelated patches, and persistence retry. Production WeatherService also passed queue fault injection with FreeRTOS doubles. Real FreeRTOS runtime fault testing is outstanding. |
| 274-05 High | [ConfigurationManager.cpp](../src/config/ConfigurationManager.cpp#L55), [ConfigurationManagerTest.cpp](../src/diagnostics/ConfigurationManagerTest.cpp#L369). The isolated fixture models a blocked staging write and recovery. No current runtime evidence covers power interruption across filesystem promotion and NVS clearing. An unreadable marker intentionally stops startup to protect state, so storage faults can require service recovery. | Host-modeled interruption and failure coverage added. Actual LittleFS and NVS interruption remains open. Keep fail-closed startup until a safe recovery procedure exists. |
| 274-06 Medium | [ConfigurationManager.cpp](../src/config/ConfigurationManager.cpp#L246), [main.cpp](../src/main.cpp#L598), [AppEvents.h](../src/app/AppEvents.h#L55). Snapshots and mutations depend on owner-task serialization. Request, system-operation and result plumbing currently share the menu mailbox and its request IDs. | Open for Step 31. Define an owner-task command and snapshot interface with caller correlation before adding asynchronous API clients. Reuse current validation, targeted patches and reset operations. |
| 274-07 Medium | [main.cpp](../src/main.cpp#L642), [EventQueue.cpp](../src/events/EventQueue.cpp#L65). Completion is retained by the loop and retried after saturation. The lower-level queue fixture tests full queues. There is no owner/display integration fixture covering a discarded first publication, ordered redelivery and dismissal while pending. | Open. Add a deterministic owner/display handoff test when the Step 31 command interface is extracted. A bounded Basic check can provide interim evidence. |
| 274-08 High | [CredentialStorage.cpp](../src/config/CredentialStorage.cpp#L215), [ConfigurationManager.cpp](../src/config/ConfigurationManager.cpp#L642). Preferences maps failed type queries to an invalid type. The previous clear precheck and follow-up read could therefore treat a lookup error as a missing credential record. | Fixed. Clear now checks native NVS erase and commit results, and accepts absence only on an explicit key-not-found result. The diagnostic fixture covers missing and existing credentials, an invalid typed key and preservation of unrelated data. |

## Ownership, transactions and presentation

- Setup wires subscriptions and gives services configuration copies before their tasks start. The display task owns dispatch, menu navigation, drafts, overlays, view lifecycle and rendering. Wi-Fi, NTP and weather work stay on service tasks. Their results travel by value or through atomic status. The read-only IPv4 screen uses the Wi-Fi task's atomic snapshot.
- The Arduino loop owns authoritative configuration, LittleFS and credentials after startup. Menu submission and completion use copied payloads. The settings mailbox uses a short critical section and a busy flag for system operations. FIFO settings results never coalesce. On QueueFull the loop holds and retries the same result before accepting another request. EventQueue releases its mutex before listener callbacks. EventDispatcher blocks nested dispatch and subscription mutation during a callback.
- Drafts preserve the original property value. Confirmation issues a targeted update and the owner validates the candidate before applying it. The view mode and an appended slot are applied together. Dismissal or expiry clears unconfirmed edits and UI state. It leaves submitted requests with the owner. A late FIFO result updates current values, while request ID matching protects the active editor from obsolete feedback. IDs skip zero and configuration revisions reject exhaustion.
- Menu edits and brightness each use five-second deferred saves on a monotonic clock. Due changes can share a write. The brightness generation prevents a completed write from clearing newer adjustments. Failure retains dirty state and schedules retry at the existing cadence. Serial status distinguishes application from persistence.
- Normal writes verify staging before rotation. A valid backup can recover missing, malformed or truncated primary data. Mount does not format, unsupported/newer files are protected, and ordinary saves refuse to clobber irrecoverable committed files. A first write interrupted before promotion may leave only staging, which is treated as uncommitted. LittleFS still needs space for staging and metadata. Permanent errors remain operator-recovery cases.
- The settings modal precedes overlays, which precede normal selection. Pending brightness saves remain independent of overlay visibility. Opening settings pauses the underlying view timer and scroll phase. Dismissal reconciles OFF selections. AUTO cycles through positive durations, MANUAL participates in SELECT, and OFF stays registered for background events. Manual-only configurations retain a view when their timeout expires. Configured ordering and repeated slots remain intact.
- Menu colors, alignment and overflow use shared presentation. The scroller keys its state to content and viewport, and uses unsigned monotonic elapsed time. Menu text buffers are bounded and rendering applies per-view colors, global brightness and the power limiter. Both clock formats retain the same numeric layout and blinking separator. No new per-frame allocation was introduced.
- Schema 9 remains current. The supported migration chain validates upgraded configuration and protects unsupported future versions. Factory Reset uses compiled defaults. Both deployable profiles use the same modes and ordering semantics with profile-specific values. Legacy repeated slots with mixed flags share the migrated view mode.

## Reset and restart review

Permanent Restart and Factory Reset are confirmed requests executed by the Arduino
loop. The mailbox serializes them with edits and the owner freezes brightness during the
operation. Restart failure preserves deferred state. The temporary AUX reboot remains a
display-task development shortcut and bypasses forced persistence.

The following boundary assessment is based on source review. The disposable on-device fixture is compile-only. Host interruption tests use
the real ConfigurationManager with storage and credential doubles. They do not exercise
filesystem, flash, native NVS calls or electrical power loss.

| Interruption boundary | Expected next boot |
| --- | --- |
| Before the marker commits | Previous settings and credentials remain authoritative. |
| After marker commit or during default staging | Boot retries reset before ordinary config loading or networking. |
| During primary/backup removal or promotion | The marker forces a fresh staging and promotion attempt. Stale backup is never loaded through the normal path during recovery. |
| After verified defaults and before or during credential removal | Boot verifies defaults again and removes the one application credential key with native NVS status checks. Missing credentials are an acceptable end state. |
| After credential removal and before marker removal | The same recovery is idempotent. Unrelated files and NVS keys are outside the reset path. |
| After marker removal and before software restart | Verified defaults and absence of application credentials are already committed. Normal boot can proceed. |

A persistent I/O failure leaves reset pending and ordinary mutations fenced.
Recovery does not automatically loop through software reboots. The user still needs
valid provisioned Wi-Fi credentials for physical network access after reset.

## Validation record

Both Basic targets built with `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi`,
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` and isolated
`PLATFORMIO_BUILD_DIR=.pio/step241-extended`. The default firmware artifacts
are Basic, and the temporary overrides are clear.

| Firmware | Static RAM | App Flash | Flash vs. 27.3.1 |
| --- | ---: | ---: | ---: |
| Production Basic | 64,340 B (19.6%) | 1,189,598 B (60.5%) | -48 B |
| Wokwi Basic | 64,340 B (19.6%) | 1,189,762 B (60.5%) | -48 B |
| Wokwi Extended | 52,296 B (16.0%) | 849,122 B (43.2%) | +844 B |

Static RAM is unchanged in all three profiles. A targeted native host execution
passed the cancelled-gesture and timer rollover assertions. Updated credential and
reset fixtures compiled for Extended. No simulator run, destructive reset, Extended
execution, Full build or regression-suite rerun was performed. Source review and
`git diff --check` passed. Schema 9 and both deployable JSON profiles are unchanged.

## Resource and architecture readiness

The event queue has 32 fixed entries with up to 64 payload bytes each. Menu
navigation uses four bounded levels. Display, Button, Wi-Fi and DateTime tasks
each request 4,096 bytes of stack. Weather and the configured Arduino loop
each have 8,192-byte allocations. Settings drafts
and rendering buffers are bounded. Serialization and file verification allocate
on the configuration owner. Canonical verification can temporarily allocate two
bounded print buffers, up to 16 KiB each. Actual peak heap and fragmentation
need measurement on the target.

| Metric | Historical measurement or capacity | Prior Step 27.4 review |
| --- | --- | --- |
| Free heap | 176,760 B, Step 24 Wokwi | Unavailable |
| Minimum free heap | 71,292 B, Step 24 Wokwi | Unavailable |
| Stack headroom | 1,848 B display and 2,880 B weather, Step 24 Wokwi | Unavailable for current tasks |
| LittleFS | 128 KiB partition, 12,288 B used in Step 24 disposable regression image | 128 KiB partition. Mounted utilisation unavailable. |
| Display cadence | 30.0?30.1 FPS in Step 24 Wokwi | Unavailable |

Ambient light sampling can use its own service ownership and publish bounded
samples. Automatic brightness can reuse the separate correction factor and
existing brightness pipeline. Presence will need explicit gesture consumption and
priority rules for settings, wake and overlays. The REST API can reuse validation,
transactions and system operations once the owner-task boundary is made callable
without the menu. Live device state and Wi-Fi provisioning remain later work.

## Focused follow-up validation

1. On disposable Wokwi flash, authorize a focused reset fault run covering the
   boundaries above and compare sentinel data and the marker after reboot.
   Use synthetic credentials only. Expected benefit is evidence for 274-05.
   Estimate 10?20 minutes with existing fixtures and boundary injection support.
2. On Basic with controlled queue saturation, drop SET or AUX Pressed, release
   or hold the input, then make a fresh gesture. Confirm the orphan action is
   silent and a fresh gesture works. Delay a settings completion with a full
   queue, dismiss and reopen the menu, and confirm the owner applies the request
   once. Estimate 5?10 minutes with a temporary test harness.
3. Record free and minimum heap, task high-water marks, LittleFS used bytes and
   display FPS on a physical ESP32 through a normal menu save, weather request and
   disposable reset. Estimate 10?15 minutes for a targeted sample. Reserve
   long-running stability and fragmentation measurements for physical commissioning.

No repeat of the previous 42 cases is needed for this review.


## Closure validation

The location generation changes when country, postal code, resolution status,
coordinates or lookup timeout change, and when reset takes ownership after the
marker. An unrelated edit preserves it. Weather gets the latest request through
a one-slot overwrite queue. It retries result publication until accepted.
The Arduino loop retains a result after a transient persistence failure and tries
again after five seconds. The manager checks the generation against current inputs
on each attempt and applies only the location to the latest configuration. A
successful result makes duplicate delivery obsolete. Runtime queues are cleared
by a reboot.

### Closure build and repository scope

Both Basic targets passed `pio run -e esp32dev -e esp32dev_wokwi`.
Wokwi Extended compiled with `pio run -e esp32dev_wokwi` and
`PLATFORMIO_BUILD_SRC_FLAGS=-D DIAGNOSTICS_LEVEL=1` in an isolated build
directory. Extended and Full were not executed and Full was not built.
Normal firmware remains Basic with overrides cleared.

| Firmware | Static RAM | App Flash | Change vs. previous Step 27.4 review |
| --- | ---: | ---: | --- |
| Production Basic | 64,732 B (19.8%) | 1,190,738 B (60.6%) | +392 B RAM, +1,140 B Flash |
| Wokwi Basic | 64,732 B (19.8%) | 1,190,914 B (60.6%) | +392 B RAM, +1,152 B Flash |
| Wokwi Extended | 52,536 B (16.0%) | 850,450 B (43.3%) | +240 B RAM, +1,328 B Flash |

The closure changes add `LocationResolutionRequest.h` and update
ConfigurationManager, WeatherService, the Arduino loop, the existing manager
regression fixture, and architecture, configuration and project status docs.
The working tree also retains the earlier Step 27.4 button, reset, credential
and documentation changes. Schema 9, the deployable JSON profiles and temporary
AUX reboot are unchanged. The finalisation uses the recorded build and runtime evidence.

### Executed native tests

A temporary MSVC host harness linked the production ConfigurationManager, validator,
default generator and settings transactions. Storage and credential methods were
in-memory doubles. The host test exited successfully.

| Simulated interruption | Host result |
| --- | --- |
| Before marker commit | Passed. Previous config and credentials survived, with zero restore or clear calls. |
| Immediately after marker commit | Passed. The next manager instance completed reset. |
| During default write | Passed. Marker survived and recovery restored defaults. |
| During promotion and after promotion during verification | Both passed. The next manager instance completed reset and discarded stale backup state. |
| Before and during credential clearing | Both passed. Recovery completed and left credentials absent. |
| During credential absence verification and before marker removal | Both passed. Marker remained and recovery completed. |
| After marker removal, before restart | Passed. Boot used stored defaults and no old credentials. |

Nine modeled failures passed. The harness injected marker persistence failure,
configuration write, promotion and verification failure, unavailable NVS,
credential removal failure before and during removal, credential absence
verification failure, and marker removal failure. Post-marker failures fenced
ordinary writes. An unavailable marker blocked boot before loading config or
credentials. Recovery left the modeled unrelated data untouched. The sentinel
assertions check preservation at the manager boundary. Real asset and NVS
namespace preservation still require the disposable runtime fixture.

The host weather check passed unrelated name, brightness and deferred view edits,
targeted persistence, failed-save retry, duplicate delivery, overlapping
generations, away-and-back location changes, timeout changes and reset invalidation.
It retried the manager call after the modeled write failure. A separate native
harness linked the production WeatherService against FreeRTOS, resolver, clock and
network doubles. It injected a failed request submission and a failed result
publication. The request retry succeeded, a newer queued request superseded the
older one, and the result was delivered on retry with one resolver call. The
Arduino loop's five-second timing was reviewed and compiled. Real FreeRTOS queue
failure was not injected. The prior gesture suppression and timer rollover host
assertions also passed.

Findings 274-03 and 274-08 have manager-level modeled failure evidence and compiled
device fixtures. The native LittleFS read-back comparison and native NVS key
verification require disposable runtime execution. Finding 274-05 remains open
for actual flash recovery evidence. Findings 274-06 and 274-07 remain Step 31
design and integration-test debt.

### Observed Wokwi Basic runtime baseline

A fresh Wokwi VS Code tab ran the final Basic image under the standard Wokwi
profile. The run reached normal automatic cycling, Wi-Fi and NTP synchronization,
a persisted location lookup and the first successful weather observation.

| Measurement | After initialization, 5 s uptime | During representative weather and cycling |
| --- | ---: | ---: |
| Free heap | 177,176 B | 170,128 B at first weather observation |
| Minimum free heap | 177,124 B | 61,948 B at first weather observation |
| Arduino loop stack headroom | 4,224 B | Unavailable |
| DisplayEngine stack headroom | Unavailable | 2,424 B during lookup, 2,004 B later |
| WeatherService stack headroom | 7,192 B | 3,464 B after location resolution, 2,856 B after first observation |
| Mounted LittleFS | 131,072 B total, 16,384 B used, 114,688 B available | Not sampled again |
| Display cadence | Unavailable | 30.0 to 30.1 FPS |

These are simulator measurements from existing serial diagnostics. Free heap
immediately after POST, largest contiguous free block, and ButtonService,
WiFiService and DateTimeService stack headroom were not instrumented. No
physical ESP32 metrics were collected. The automated SET input did not produce
a debounced gesture, so menu editing, brightness and deferred menu saves were
not included in this resource sample. No reset was run on the simulator image.

### Physical hardware validation procedure

Use a disposable Wokwi image or a spare ESP32 with synthetic credentials. Run one
normal Basic session through POST, startup, an automatic cycle, opening and
closing settings, one confirmed edit, a brightness change, the deferred save and
the first weather observation. Capture `[HEALTH]`, `[DISPLAY]`, `[WEATHER]`
and the save result. To observe metrics the standard logs do not expose, use a
temporary local diagnostic build. Log `ESP.getFreeHeap()`,
`ESP.getMinFreeHeap()` and
`heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)`
after POST, after initialization and after the representative workflow. Label
the largest block as internal 8-bit heap. Log
`uxTaskGetStackHighWaterMark(nullptr)` once from each app task body after it
has performed representative work. ESP-IDF reports stack allocations and high-water
marks in bytes. Capture mounted LittleFS total, used and available bytes through
the existing configuration storage health report. Record simulator or board,
build profile, and scenario. Remove instrumentation and rebuild Basic afterward.

For the seven reset boundaries, restore the disposable image between cases and stop
the process after the target operation using a debugger breakpoint or an isolated
fixture hook. On reboot, inspect the marker, primary and backup configuration,
synthetic credential key and sentinel assets. An actual power cut on a spare
board is the remaining check for electrical interruption resilience. The host
test cannot establish it.
