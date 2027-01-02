# Event Scheduler — Architecture Decision Register

**Project:** Matrix Clock ESP32 | **Baseline:** `688b967` (user-confirmed ZIP contents; not independently Git-verified) | **Register revision:** 2, 2026-12-30

**Status:** Transcript-reconciled register updated with subsequent explicit AR-07.22 approval; technical verification remains outstanding. No implementation authorized. Source: supplied `transcript.md` (7,743 physical lines). References below are physical line ranges in that file, not source-code line numbers. Later explicit approvals supersede earlier proposals. APPROVED means architectural agreement, not successful implementation; PENDING VERIFICATION means a technical condition remains; UNCONFIRMED means no sufficiently explicit approval was located; SUPERSEDED means no longer normative.

## 1. Core architecture

| Decision | Status | Normative decision | Transcript lines |
|---|---|---|---|
| AR-07.1 | APPROVED | Three logical types: Notification, Request, Response. Mandatory common header, optional type-specific header, optional payload. Topic distinct from type. Topic defines default priority, queue policy, retention, resource requirements; only priority may be overridden by publisher. Resolve effective priority at admission. | 1405–1546 |
| AR-07.2 | APPROVED | Notifications fan out to all subscribers; requests have exactly one execution owner; responses correlate to origin. Register task/core context. | 1548–1576 |
| AR-07.3 | APPROVED | High/Normal/Low; highest eligible first, FIFO within priority, blocked work does not obstruct unrelated work, no preemption, starvation protection. Logical response inherits request priority; physical response queue superseded by AR-07.20.10. | 1577–1614 |
| AR-07.4 | APPROVED | Separate HTTP validation, scheduler admission and owner semantic validation. Acceptance is not application success. Timeout rules refined by AR-07.20.13. | 1616–1738 |
| AR-07.5 | APPROVED | Selective resource exclusion, independent operations concurrent, flash protection retained, release on execution completion. See AR-07.21. | 1740–1806 |
| AR-07.6 | APPROVED | Inline/external payload; successful publication transfers ownership; failure leaves it with producer; executing payload survives requester timeout; no routine heap. Original dedicated raw PATCH buffer superseded. | 1807–1844 |
| AR-07.7 | APPROVED | Compile-time bounded capacities; explicit nonblocking admission failure; replace matching pending notifications; higher priority may evict lower-priority replaceable notifications only; never evict accepted requests or FIFO notifications; reserve completion capacity. Initial 32 entries superseded by 64. | 1845–1959 |
| AR-07.8 | APPROVED | Consumer-driven dispatch, no scheduler task; task notifications wake owners; execute outside locks. Shared immutable notification payload; scheduler retires after all deliveries complete/cancel; release execution resources per delivery. Never overwrite executing payload. | 1961–2017 |
| AR-07.9 | APPROVED / PENDING VERIFICATION | TelemetryService (not MeasurementsService or DiagnosticsService) owns latest measurements, validity, availability and timestamps; unified diagnostic access without duplicating owner counters. No dedicated task. Core 0 application loop proposed and approved subject to persistence-latency verification. DateTimeService separate. Presence and ambient also delivered directly to display. Direct thread-safe snapshots; freshness/validity changes published even if value unchanged. | 2093–2142, 2467–2500, 2502–2563 |
| AR-07.10 | APPROVED | Immutable compile-time topic registry: ID, type, default priority, queue/retention policy, resources, typed payload validation; later adds maximum response size and retention family. Fixed startup registrations. Complete source-derived catalogue must be reviewed and approved before implementation. | 2144–2256 |

The Event Scheduler replaces EventQueue, EventDispatcher, OperationScheduler, SettingsMailbox, ConfigurationMailbox and AsyncMutationSlot control, plus the separate weather resolution handoff queue. No mailbox abstraction survives. Keep necessary flash protection and component-specific synchronization. Do not force direct reads or same-context calls through the scheduler. (AR-05, AR-07.18, AR-07.19.)

## 2. Topic and execution decisions (AR-07.11)

### AR-07.11.1 — Approved notification catalogue

| Topic | Producer | Consumer | Priority | Queue | Retention |
|---|---|---|---|---|---|
| DateTimeChanged | DateTimeService | TimeView, DateView (display context) | Normal | ReplacePending | None (AR-07.22 approved) |
| WeatherChanged | WeatherService | TelemetryService | Low | ReplacePending | None |
| ButtonStateChanged | ButtonService | InputController | Normal | FIFO | None |
| AmbientLightChanged | AmbientLightService | TelemetryService, DisplayEngine | Low | ReplacePending | None |
| PresenceChanged | PresenceSensorService | TelemetryService, DisplayEngine | Normal | ReplacePending | None |
| IndoorTemperatureChanged | IndoorTemperatureService | TelemetryService | Low | ReplacePending | None |
| NetworkStateChanged | WiFiService | WeatherService, DateTimeService | Normal | ReplacePending | None proposed; confirm registry |
| ConfigurationChanged | ConfigurationManager | Interested services | Normal | ReplacePending | None proposed; confirm registry |

First six approved at lines 2502–2627; last two at 3880–3974 (AR-07.11.11). All six original notifications inline, no exclusive resource. ConfigurationChanged carries revision and affected-section bitmask; no separate LocationChanged. **ButtonInput is superseded by ButtonStateChanged**, explicitly approved at 2569–2625 and reaffirmed after AR-07.22 at 7462–7620. Preserve actual button gesture payload semantics; earlier Pressed/Released explanation is not an exhaustive source contract. Remove ModalActivationRequested and ModalDismissalRequested only after confirming no remaining dependencies. SettingsUpdated replaced by correlated configuration result and separate ConfigurationChanged notification.

### Request catalogue

| Request | Logical result | Owner | Priority | Status |
|---|---|---|---|---|
| ConfigurationChangeRequested | ConfigurationChangeResult | ConfigurationManager | Normal | APPROVED |
| RestartRequested | RestartResult | Application loop / lifecycle controller | High | APPROVED |
| FactoryResetRequested | FactoryResetResult | Application loop / lifecycle controller | High | APPROVED |
| DisplayNavigationRequested | DisplayNavigationResult | DisplayEngine | Normal | APPROVED |
| DisplayStateChangeRequested | DisplayStateChangeResult | DisplayEngine | Normal | APPROVED |
| DisplayTestRequested | DisplayTestResult | DisplayEngine | Normal | APPROVED |
| ConfigurationReplacementRequested | ConfigurationReplacementResult | Configuration owner | Normal | APPROVED (AR-07.22) |
| AdministratorPasswordChangeRequested | AdministratorPasswordChangeResult | Configuration owner | Normal | APPROVED (AR-07.22) |

Requests FIFO, correlated completion, no notification-style retention; async result retention separately defined. Naming: requests `...Requested`, responses `...Result`, notifications subject + past-tense verb. `ConfigurationChangeCompleted` and execution result `Accepted` superseded by `ConfigurationChangeResult` and `Applied`. Applied means executed, not necessarily persisted. Generic outcomes Applied, Rejected, Failed, TimedOut, OutcomeUnknown, Prepared (lifecycle), Cancelled (later approved). OutcomeUnknown is requester-side only. References: 2630–2933, 2934–2995, 3505–3626, 7199–7266.

AR-07.11.4 replacement/password proposals subsequently explicitly approved in AR-07.22. Display split explicitly approved in AR-07.11.7.

### AR-07.11.3 — Shutdown (APPROVED)

Running → Draining (restart) or Cancelling (factory reset) → Stopped. Restart closes ordinary admission, drains all accepted events/executions, flushes deferred persistence, then executes restart. Allow completions and internal work necessary to finish drain. Factory reset closes admission, cancels pending work, allows active operations to finish safely, discards deferred saves, performs reset persistence and restarts. Never interrupt flash write. Prepared means prerequisites committed, not device already restarted. HTTP bounded transmission grace; physical origin needs none. Bounded failed graceful drain rejects restart and resumes normal operation. Exclusive acquisition after barrier (AR-07.21.3). References 2790–2933, 7400–7462.

### AR-07.11.5–11 — Validation, typed data, local operations and service execution

| ID | Status | Decision | Lines |
|---|---|---|---|
| 07.11.5 | APPROVED | HTTP validates auth/route/method/media/size, JSON syntax and structural schema before publication (401/404/405/415/413/400); scheduler admission failure 503; owner validates semantics/state/revision (422/409/412). Null, wrong type, unknown property are structural 400. Async PATCH 202 only after admission; eventual owner result via existing status endpoint. Intentional change: malformed JSON no longer accepted then rejected asynchronously. | 2995–3299 |
| 07.11.6 | APPROVED | Typed payloads, no raw JSON in scheduler; preallocated storage, direct typed construction, transfer on successful publish, release on failure or final delivery. Physical layout decided later. | 3300–3499 |
| 07.11.7 | APPROVED | Separate display next, ON/OFF, test; same-context physical actions call same typed operation directly, cross-context requests use events. | 3505–3626 |
| 07.11.8 | APPROVED | No self-publication or artificial self-event interface. Local periodic weather, resolution and deferred persistence use direct calls and common resource reservations. Service owns deadlines/retry/backoff. | 3627–3687 |
| 07.11.9 | SUPERSEDED | Preliminary resource matrix replaced by AR-07.21. | 3688–3760 |
| 07.11.10 | APPROVED | Weather and background services interruptible deadline waiting, incoming events/resource availability wake task; eliminate 250 ms polling. | 3760–3880 |
| 07.11.11 | APPROVED | System-wide event-driven execution; network/configuration notifications; HTTP waits for incoming requests/results/deadlines, no mailbox polling. Display 30 FPS, button scanning and sensor acquisition retain required timed cadence. | 3880–3974 |

Background topics WeatherRetrievalRequested (Low), LocationResolutionRequested (Normal), ConfigurationPersistenceRequested (High), LocationPersistenceRequested (High) were proposed at 3627–3670, not approved as mandatory topics. Local operations need no event. Cross-context weather handoff subsequently approved as LocationPersistenceRequested, High, in AR-07.22; other background topics remain nonmandatory.

## 3. Scheduler mechanics (AR-07.12–18)

| ID | Status | Decision | Lines |
|---|---|---|---|
| 07.12 | APPROVED | Unified correlation/completion, unique ID on successful admission, reserve record, independent of queue, existing REST operation ID/status contract. Retention/wait refined in AR-07.20. | 3975–4000 |
| 07.13 | APPROVED | Atomic all-or-nothing resource acquisition; blocked pending; local same interface; release wakes affected contexts; RAII lease held only during protected work; timeout never releases active resource. | 4001–4027 |
| 07.14 | APPROVED | Three eligible competing bypasses grant temporary precedence until dispatch; resource-blocked events do not accumulate bypasses; compile-time threshold 3. | 4028–4054 |
| 07.15 | APPROVED | Direct diagnostic snapshots: queue capacity/current/peak; publish/reject/replace/evict; pending/executing/completed; applied/rejected/failed/timedout; completion capacity/current/peak; active/waiting resources; promotions/max wait; payload capacity/current/peak; shutdown state/drain duration. No routine trace, extra task or diagnostic events. | 4055–4107 |
| 07.16 | APPROVED | Reject invalid topic/type, missing owner, exhausted storage; duplicate completion/invalid release reject and count; overdue execution diagnostic only; no forced reclaim, no new watchdog task. Existing watchdog retained. Timeout refined later. | 4108–4162 |
| 07.17 | APPROVED | Initialize storage/registries, register owners/subscribers/contexts, validate, Running, enable producers. Fixed registration; invalid/duplicate mandatory owner startup failure; tasks wait until operational. | 4163–4189 |
| 07.18 | APPROVED | One short scheduler portMUX for metadata/ownership/resource state; immutable payload; no allocation, I/O, JSON or callbacks under lock; wake after unlock; large copies outside lock; component locks retained as necessary; no mailbox abstractions or mailbox locks. | 4190–4378 |

## 4. Physical layout and memory (AR-07.19)

| ID | Status | Decision | Lines |
|---|---|---|---|
| 07.19.1 | APPROVED | 64 entries × 64 B storage, compile-time capacity; no external measurement pools. | 5000–5150 |
| 07.19.2 | APPROVED | Two uint8 topic-local masks, pending/executing, up to eight contexts per topic; retire when both zero; immutable executing payload; same-context subscriber grouping. | 5151–5193 |
| 07.19.3 | APPROVED / PENDING VERIFICATION | 8 B common header: uint16 topic, uint16 size, flags byte, pending mask, executing mask, bypass byte. 64 B aligned area includes optional header. Request uint64 correlation + uint32 timeout (16 B aligned); logical response uint64 correlation + uint16 result (16 B aligned). Notification 64 B inline, request 48 B inline; 72 B stride, 4608 B queue. Physical response entry superseded by direct completion delivery. | 5194–5439 |
| 07.19.4 | APPROVED | Shared static reusable size-class pools, 32-bit handle (8-bit pool, 8-bit slot, 16-bit generation), typed access, final-consumer release, sensitive zeroization. Generation wrap safety to verify. | 5440–5728 |
| 07.19.5 | APPROVED | Smallest suitable available class, fallback larger subject to critical reservations; no evict allocated payload, no wait, explicit failure; per-pool occupancy/peak/failures. | 5729–5753 |
| 07.19.6 | APPROVED | Sparse typed atomic configuration transaction; owner constructs/validates candidate; no per-property events. | 5754–5802 |
| 07.19.7 | APPROVED | Direct revision-consistent configuration snapshot reads; no full snapshot event/pool; no spinlock during serialization or mutable borrowed config. Applies to telemetry/display/network snapshots. | 5803–5829 |
| 07.19.8 | APPROVED / PENDING VERIFICATION | Final pool proposal and schema-indexed streaming deserialization approved. Capacities are validation settings, not measured production guarantees. | 5830–6285 |

### Approved initial pool and transaction configuration

| Class | Slots | Bytes |
|---|---:|---:|
| 96 B | 4 | 384 |
| 384 B | 2 | 768 |
| 3712 B | 1 | 3712 |
| Total | 7 | 4864 |

All slots aligned to 8 B. Protect sole large slot against opportunistic smaller allocations. Compact weather success 88 B: generation 8, coordinates 16, name length 1 + 63 name bytes; owner generation/input check and reconstruct matching location; failures via service retry/status. Password ~76–80 B, zeroize including failed publication/cancellation. Two weather leases anticipated. Individual scalar request ~32–36 B. Detailed result estimate 156 B (28 + 16×8), not verified maximum.

PATCH: 4096 B JSON wire limit unchanged. 249 writable paths; 24 B header + 32 B presence bitmap; 237 scalar paths ×4 B =948; sequence 1225; curve 81; two gradients 60; NTP 763; text/timezone/location/country 451; AUX IDs 96; calculated full-schema bound 3680 B, slot 3712 B. Packed encoding, decode multibyte values into aligned locals; preserve textual IDs, NTP count/order, omitted values and aggregate replacement. Generate schema field table and assert coverage/width/nonoverlap/size. No new internal rejection threshold for otherwise valid PATCH. Earlier 96-field, 2048 B and provisional 4096 B slots superseded. Streaming HTTP chunks directly into reserved typed transaction, no permanent raw 4096 B buffer; complete syntax/shape before publish; release on failure. Preserve strict tokens, nesting 12, top-level object, trailing content rejection, duplicate/repeated object behavior, escapes, numeric conversion, null rejection, error precedence, If-Match and exact wire boundary (except approved validation timing change). Scratch estimate 640–896 B, not verified.

### Updated planning RAM (including AR-07.20.5)

| Component | Bytes |
|---|---:|
| Queue | 4608 |
| External pools | 4864 |
| Slot/class metadata | 80 |
| Completion metadata (8×32) | 256 |
| Completion inline results (8×64) | 512 |
| Routing/resources/sync/diagnostics allowance | 512 |
| Scheduler resident estimate | 10832 |
| Telemetry estimate | 176 |
| Resident combined | 11008 |
| Active parser scratch | 640–896 |
| Combined active estimate | 11648–11904 |

Existing partial baseline 8576 B (two 2240 B arrays +4096 B PATCH). Revised resident difference +2432 B including telemetry; active difference +3072–3328 B against partial baseline only. Existing subscription table, mailboxes, scheduler, sync, weather handoff and transient heap not fully accounted. No claim of net savings. Aim for improved minimum heap, largest block, peak transient allocation, stack headroom under equivalent workloads; minimum heap threshold 8192 B, previous 7708 B. Native measurement required; resource concurrency may increase transient overlap. References 6285–6495, 6867–6898.

## 5. Completion and request lifecycle (AR-07.20)

| ID | Status | Decision | Lines |
|---|---|---|---|
| .1 | APPROVED | Eight shared records; one reserved for restart/reset; pending/executing never evicted; later retention rules supersede initial expiry/oldest-terminal policy. | 6496–6587 |
| .2 | APPROVED / PENDING VERIFICATION | 32 B metadata layout below; ABI and result requirements verify. | 6587–6613 |
| .3 | APPROVED | Free→Pending→Executing→Terminal→Free; pending deadline/cancel releases request; executing survives requester timeout; sync consumption releases; async retains; reclaim external result. Later wait timeout distinction supersedes automatic cancellation. | 6613–6642 |
| .4 | APPROVED | Scheduler-wide monotonic uint64 correlation, zero invalid, unique per boot, assigned atomically at admission; REST `<bootId>-<correlationId>`, no persistence. | 6642–6867 |
| .5 | APPROVED | 32 B metadata +64 B inline result per record; larger typed results shared external pools; no separate response pool unless justified. | 6867–6898 |
| .6 | APPROVED | Topic declares maximum response size; reserve external response slot at request admission if >64 B; atomically reserve queue/record/payloads; reject if unavailable; release unused reservation on inline completion, otherwise transfer to record. | 6898–6981 |
| .7 | APPROVED | No time expiry for protected results. Latest terminal PATCH and latest terminal system operation retained until superseded; never evict protected results under pressure; reclaim eligible unprotected results; reject 503 if no capacity; unknown/superseded ID 404. | 6981–7006 |
| .8 | APPROVED | New record/result reserved while old protected result remains accessible; atomic replacement on terminal success or failure; old released after final reader; failed admission leaves old intact. | 7006–7033 |
| .9 | APPROVED | Atomic read lease on immutable terminal result, serialize outside lock, release before network transmission; deferred reclaim while leased; small reader count (candidate reserved byte). | 7033–7060 |
| .10 | APPROVED | Owner writes result directly into reserved completion storage, atomic terminal transition; no physical response event/queue; logical topic/correlation/code/payload preserved. | 7060–7139 |
| .11 | APPROVED | All publication asynchronous, returns admission and correlation; optional requester-side blocking wait, nonblocking getResult; no self-wait, no circular dependencies or holding required locks/resources. | 7139–7164 |
| .12 | APPROVED | Notify originating context on completion; retrieve by ID or completed-result iterator, batch wake; task notification signal only; no additional queue/mailbox; REST PATCH polling needs no wake. | 7164–7199 |
| .13 | APPROVED | Independent pending execution-start deadline and requester wait timeout; wait timeout alone does not cancel; pending deadline cancels TimedOut; executing safe finish; overdue diagnostic only. | 7199–7226 |
| .14 | APPROVED | Monotonic wrap-safe deadlines; earliest pending deadline per context included in wait; bounded scan 64 entries; recheck before claim; no timer task; busy context may detect late but never execute expired request. | 7226–7263 |
| .15 | APPROVED | Nonblocking authorized cancel(ID): pending cancelled, executing rejected, terminal already complete, unknown not found; atomically remove/release request and unused response reservation, terminal Cancelled via normal delivery/retention. Origin or lifecycle controller only. No new REST endpoint. | 7230–7266 |

Metadata candidate: correlation 8, requester context 4, deadline 4, completion timestamp 4, result data/handle 4, topic 2, result code 2, queue index 1, state 1, flags 1, reserved/reader count 1. Timestamp purpose must be revisited after expiry removal; exact layout provisional. Completion storage is authoritative; notifications are wake signals, not data. A detached blocking waiter must not accidentally discard a result intended for asynchronous consumption; explicit ownership policy to verify.

## 6. Resource compatibility (AR-07.21 CLOSED in design)

Four resources: NetworkClient (outbound memory-intensive connections), FlashRead, FlashWrite, SystemExclusive. Symmetric compile-time matrix. Initial conservative operational matrix below reflects final .3, not earlier permissive .2.

| Active/requested | NetworkClient | FlashRead | FlashWrite | SystemExclusive |
|---|---|---|---|---|
| NetworkClient | No | Yes | No | No |
| FlashRead | Yes | No initially | No | No |
| FlashWrite | No | No | No | No |
| SystemExclusive | No | No | No | No |

FlashRead/FlashRead may become compatible after filesystem thread-safety verification; NetworkClient/FlashWrite may become compatible after native validation. Retain LED flash protection. No separate memory-budget scheduler initially. All-or-nothing reservation, release immediately after protected work, wake affected contexts, no polling. SystemExclusive only after lifecycle barrier; resource-free work also obeys lifecycle gate. References 7267–7462. Status APPROVED / PENDING VERIFICATION for hardware relaxations.

## 7. Reconciliation findings and superseded decisions

- ButtonInput → ButtonStateChanged (explicit approval, not a new proposal). AR-07.22 reintroduced old name incorrectly.
- MeasurementsService → TelemetryService; scheduler-retained sensor values replaced by telemetry ownership. DateTime retention subsequently removed by AR-07.22.
- ConfigurationChangeCompleted → ConfigurationChangeResult; Accepted execution code → Applied; admission remains separate.
- LocationChanged → ConfigurationChanged revision/section mask.
- 32-entry initial queue → 64 entries; dedicated external pools → shared size classes; raw PATCH buffer → typed streaming; 96-field/2048 B cap → full schema bound; provisional 4096 B slot → 3712 B.
- Physical response events → direct completion record delivery; synchronous/asynchronous publication distinction → all publication asynchronous; automatic cancellation on wait timeout → independent pending deadline and optional wait timeout.
- Time-based async result expiry/pressure eviction → protected latest per designated family until superseded; old readers retain lease.
- Preliminary FlashRead concurrency and network/write TBD → conservative serialization until verification.
- AR-07.22 proposed LocationPersistenceRequested Normal, whereas earlier tentative entry High; subsequent AR-07.22 approval resolves this to High.
- AR-07.11.4 configuration replacement/password topics subsequently approved in AR-07.22.

## 8. Open verification and remaining design work

These are unresolved issues, not new approved decisions:

1. Final source-derived catalogue: Wi-Fi scan/connect, weather handoff, replacement/password, modal dependencies, exact button gesture enum, all producer/consumer contexts, payload types, priorities/resources/deadlines and logical result topics. Preserve actual existing behavior; no speculative topics. DateTime retention resolved; telemetry host latency remains open.
2. Coalescing and delivery: partially delivered multi-context notifications, immutable executing versions, section-mask union or revision recovery for ConfigurationChanged, dropped/evicted latest measurements and freshness recovery, button FIFO saturation/gesture correctness, lost wake race and same-context grouping semantics.
3. Capacity liveness: two medium slots may be occupied by protected/next detailed results, or other requests; verify reservations and protected result replacement cannot permanently block progress. Lifecycle record reservation must allow a new lifecycle request while previous protected system result remains readable. Reader-count bounds, generation wrap, correlation/clock wrap, response max size and record metadata ABI. One reserved queue entry and completion record for lifecycle; no forced reclaim.
4. Shutdown: drain/cancel accounting including local reservations and necessary internal work, no self-deadlock, bounded restart failure, active flash safety, response grace and lifecycle exclusivity. Confirm factory reset semantics and protected configuration handling.
5. Streaming compatibility and generated schema bound, packed scalar/aggregate correctness, exact ABI, pool alignment, parser state and stack, no new REST limitations, all accepted operation status behavior. Confirm snapshot consistency without large lock or hidden heap costs.
6. Whole-system memory baseline: calculate remaining existing component footprints and transient allocations; compile/link target sizes; compare equivalent workloads, min heap ≥8192 B and meaningful improvement goal, largest block, peak heap/stack, queue/pool occupancy, latency, flash/RMT safety. Prior stack targets display ≥1024 B, weather/HTTP ≥2048 B are project acceptance context, not newly approved by this transcript register.
7. Native verification of resource matrix, cache/flash protection, filesystem safety, actual task service gaps. Wokwi-only results cannot establish native hardware safety.
8. Remaining AR-07.23–26: coalescing, lifecycle integration, consolidated memory/performance criteria, migration and validation plan. No implementation until explicitly authorized.

## 9. Implementation guardrails

Architecture review only. Codex reads only explicitly authorized files; narrow filename lookup only when authorized; no broad discovery or prohibited `.pio/`, build, `.git/`, data, data_wokwi, docs access unless explicitly requested. Maximum 150 source lines per read command. No modifications/builds/tests/uploads/commits/pushes without explicit authorization. User runs local tests one at a time; no routine Extended builds; local build commands omit `-s`. No credentials in logs. Baseline source claims and calculated sizes are not independent source/ABI verification by this register.

## 10. Validation of this register

This is a consolidated interpretation of the transcript, not a verbatim reproduction. Explicit approval headings and adjacent user decisions were used to distinguish proposals from decisions. Some source references and ranges are broad because the discussion spans multiple turns. Subsequent explicit approvals are recorded below; unresolved technical details remain subject to verification. Keep the original transcript as evidence and update this register whenever a decision is superseded.

## 11. AR-07.22 — Catalogue decisions APPROVED

Evidence: subsequent conversation after the supplied transcript; user confirmed ZIP baseline 688b967 and explicitly approved all five proposed catalogue decisions, including the legacy modal removal clarification.

| Request | Logical result | Owner | Priority |
|---|---|---|---|
| LocationPersistenceRequested | LocationPersistenceResult | ConfigurationManager | High |
| WiFiScanRequested | WiFiScanResult | WiFiService | Normal |
| WiFiConnectionRequested | WiFiConnectionResult | WiFiService | Normal |
| WiFiProvisioningRequested | WiFiProvisioningResult | WiFiService | Normal |

All use existing request/completion rules. Location persistence replaces the weather resolution handoff with compact generation-checked 88 B payload; preserve generation validation, deferred persistence and retry behavior. Wi-Fi credential persistence remains with ConfigurationManager; preserve HTTP acknowledgment before disruptive network transition. Detailed credential handoff, completion semantics, exact payload/resource/deadline mapping remain to verify. ConfigurationReplacementRequested/Result and AdministratorPasswordChangeRequested/Result approved as listed above. DateTimeChanged has no scheduler retention; DateTimeService authoritative. ModalActivationRequested and ModalDismissalRequested are obsolete pre-overlay legacy events: do not migrate; remove unused factories, registrations and handlers after dependency verification, preserving overlays. ButtonStateChanged unchanged.

Catalogue design approval does not establish exhaustive source reconciliation or compiled/runtime validation. No implementation authorized. Next: AR-07.23 coalescing and delivery.
