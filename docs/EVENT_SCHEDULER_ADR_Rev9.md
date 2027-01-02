# Event Scheduler — Architecture Decision Register

**Project:** Matrix Clock ESP32 | **Baseline:** `688b967` (user-confirmed ZIP contents; not independently Git-verified) | **Register revision:** 9, 2026-12-31

**Status:** Architecture approved for incremental implementation, 2026-12-31. Revision 9 consolidates subsequent user-approved decisions in §§19–23, which are authoritative over conflicting earlier material. §§1–18 retain the decision history, baseline evidence and still-compatible requirements; they are not a standalone implementation specification. Groups A–D design review closed; outstanding source, ABI and runtime checks move into the relevant implementation gates. Implementation is complete through AR-07.26.3.4 within the reported verification scope. AR-07.26.3.5 TelemetryService migration is next.

**Reading order for implementation:** §§19–23, then §§17–18 for compatible payload and admission details, §§11–16 for catalogue, baseline and acceptance evidence, and earlier sections for compatible requirements and historical rationale. Original transcript references in §§1–18 refer to supplied `transcript.md`; §§19–23 record later conversation approvals without inventing transcript line numbers.

## 1. Core architecture

| Decision | Status | Normative decision | Transcript lines |
|---|---|---|---|
| AR-07.1 | APPROVED | Three logical types: Notification, Request, Response. Mandatory common header, optional type-specific header, optional payload. Topic distinct from type. Topic defines default priority, queue policy, retention, resource requirements; only priority may be overridden by publisher. Resolve effective priority at admission. | 1405–1546 |
| AR-07.2 | APPROVED | Notifications fan out to all subscribers; requests have exactly one execution owner; responses correlate to origin. Register task/core context. | 1548–1576 |
| AR-07.3 | APPROVED | High/Normal/Low; highest eligible first, FIFO within priority, blocked work does not obstruct unrelated work, no preemption, starvation protection. Logical response inherits request priority; physical response queue superseded by AR-07.20.10. | 1577–1614 |
| AR-07.4 | APPROVED | Separate HTTP validation, scheduler admission and owner semantic validation. Acceptance is not application success. Timeout rules refined by AR-07.20.13. | 1616–1738 |
| AR-07.5 | SUPERSEDED EXECUTION POLICY — §19 | Selective resource exclusion, independent operations concurrent, flash protection retained, release on execution completion. See AR-07.21. | 1740–1806 |
| AR-07.6 | PARTIALLY SUPERSEDED — §17 | Inline/external payload; successful publication transfers ownership; failure leaves it with producer; executing payload survives requester timeout; no routine heap. Original dedicated raw PATCH buffer superseded. | 1807–1844 |
| AR-07.7 | APPROVED | Compile-time bounded capacities; explicit nonblocking admission failure; replace matching pending notifications; higher priority may evict lower-priority replaceable notifications only; never evict accepted requests or FIFO notifications; reserve completion capacity. Initial 32 entries superseded by 64. | 1845–1959 |
| AR-07.8 | APPROVED | Consumer-driven dispatch, no scheduler task; task notifications wake owners; execute outside locks. Shared immutable notification payload; scheduler retires after all deliveries complete/cancel; release execution resources per delivery. Never overwrite executing payload. | 1961–2017 |
| AR-07.9 | APPROVED / PENDING VERIFICATION | TelemetryService (not MeasurementsService or DiagnosticsService) owns latest measurements, validity, availability and timestamps; unified diagnostic access without duplicating owner counters. No dedicated task. Core 0 application loop proposed and approved subject to persistence-latency verification. DateTimeService separate. Presence and ambient also delivered directly to display. Direct thread-safe snapshots; freshness/validity changes published even if value unchanged. | 2093–2142, 2467–2500, 2502–2563 |
| AR-07.10 | APPROVED | Immutable compile-time topic registry: ID, type, default priority, queue/retention policy, resources, typed payload validation; later adds maximum response size and retention family. Fixed startup registrations. Complete source-derived catalogue must be reviewed and approved before implementation. | 2144–2256 |

Historical scope, superseded by §19: EventQueue and EventDispatcher are retained and adapted; OperationScheduler becomes internal execution scheduling. SettingsMailbox, ConfigurationMailbox, AsyncMutationSlot control and the separate weather resolution handoff queue are replaced. No mailbox abstraction survives. Keep necessary flash protection and component-specific synchronization. Do not force direct reads or same-context calls through the scheduler. (AR-05, AR-07.18, AR-07.19.)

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
| 07.19.1 | PARTIALLY SUPERSEDED — §17 | 64 entries × 64 B storage, compile-time capacity; no external measurement pools. | 5000–5150 |
| 07.19.2 | SUPERSEDED — §19 | Two uint8 topic-local masks, pending/executing, up to eight contexts per topic; retire when both zero; immutable executing payload; same-context subscriber grouping. | 5151–5193 |
| 07.19.3 | SUPERSEDED LAYOUT — §17 | 8 B common header: uint16 topic, uint16 size, flags byte, pending mask, executing mask, bypass byte. 64 B aligned area includes optional header. Request uint64 correlation + uint32 timeout (16 B aligned); logical response uint64 correlation + uint16 result (16 B aligned). Notification 64 B inline, request 48 B inline; 72 B stride, 4608 B queue. Physical response entry superseded by direct completion delivery. | 5194–5439 |
| 07.19.4 | SUPERSEDED — §17 | Shared static reusable size-class pools, 32-bit handle (8-bit pool, 8-bit slot, 16-bit generation), typed access, final-consumer release, sensitive zeroization. Generation wrap safety to verify. | 5440–5728 |
| 07.19.5 | REFERENCE BACKEND ONLY — §17 | Smallest suitable available class, fallback larger subject to critical reservations; no evict allocated payload, no wait, explicit failure; per-pool occupancy/peak/failures. | 5729–5753 |
| 07.19.6 | APPROVED | Sparse typed atomic configuration transaction; owner constructs/validates candidate; no per-property events. | 5754–5802 |
| 07.19.7 | APPROVED | Direct revision-consistent configuration snapshot reads; no full snapshot event/pool; no spinlock during serialization or mutable borrowed config. Applies to telemetry/display/network snapshots. | 5803–5829 |
| 07.19.8 | APPROVED / PENDING VERIFICATION | Final pool proposal and schema-indexed streaming deserialization approved. Capacities are validation settings, not measured production guarantees. | 5830–6285 |

### Historical reference pool and still-applicable transaction configuration

| Class | Slots | Bytes |
|---|---:|---:|
| 96 B | 4 | 384 |
| 384 B | 2 | 768 |
| 3712 B | 1 | 3712 |
| Total | 7 | 4864 |

All slots aligned to 8 B. Protect sole large slot against opportunistic smaller allocations. Compact weather success 88 B: generation 8, coordinates 16, name length 1 + 63 name bytes; owner generation/input check and reconstruct matching location; failures via service retry/status. Password ~76–80 B, zeroize including failed publication/cancellation. Two weather leases anticipated. Individual scalar request ~32–36 B. Detailed result estimate 156 B (28 + 16×8), not verified maximum.

PATCH: 4096 B JSON wire limit unchanged. 249 writable paths; 24 B header + 32 B presence bitmap; 237 scalar paths ×4 B =948; sequence 1225; curve 81; two gradients 60; NTP 763; text/timezone/location/country 451; AUX IDs 96; calculated full-schema bound 3680 B, slot 3712 B. Packed encoding, decode multibyte values into aligned locals; preserve textual IDs, NTP count/order, omitted values and aggregate replacement. Generate schema field table and assert coverage/width/nonoverlap/size. No new internal rejection threshold for otherwise valid PATCH. Earlier 96-field, 2048 B and provisional 4096 B slots superseded. Streaming HTTP chunks directly into reserved typed transaction, no permanent raw 4096 B buffer; complete syntax/shape before publish; release on failure. Preserve strict tokens, nesting 12, top-level object, trailing content rejection, duplicate/repeated object behavior, escapes, numeric conversion, null rejection, error precedence, If-Match and exact wire boundary (except approved validation timing change). Scratch estimate 640–896 B, not verified.

### Historical planning RAM (superseded by §17; not current estimate)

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
| .3 | HISTORICAL / REFINED — §18 | Free→Pending→Executing→Terminal→Free; pending deadline/cancel releases request; executing survives requester timeout; sync consumption releases; async retains; reclaim external result. Later wait timeout distinction supersedes automatic cancellation. | 6613–6642 |
| .4 | APPROVED | Scheduler-wide monotonic uint64 correlation, zero invalid, unique per boot, assigned atomically at admission; REST `<bootId>-<correlationId>`, no persistence. | 6642–6867 |
| .5 | SUPERSEDED — §17 | 32 B metadata +64 B inline result per record; larger typed results shared external pools; no separate response pool unless justified. | 6867–6898 |
| .6 | HISTORICAL / REFINED — §18 | Topic declares maximum response size; reserve external response slot at request admission if >64 B; atomically reserve queue/record/payloads; reject if unavailable; release unused reservation on inline completion, otherwise transfer to record. | 6898–6981 |
| .7 | HISTORICAL / REFINED — §18 | No time expiry for protected results. Latest terminal PATCH and latest terminal system operation retained until superseded; never evict protected results under pressure; reclaim eligible unprotected results; reject 503 if no capacity; unknown/superseded ID 404. | 6981–7006 |
| .8 | HISTORICAL / REFINED — §18 | New record/result reserved while old protected result remains accessible; atomic replacement on terminal success or failure; old released after final reader; failed admission leaves old intact. | 7006–7033 |
| .9 | HISTORICAL / REFINED — §18 | Atomic read lease on immutable terminal result, serialize outside lock, release before network transmission; deferred reclaim while leased; small reader count (candidate reserved byte). | 7033–7060 |
| .10 | HISTORICAL / REFINED — §18 | Owner writes result directly into reserved completion storage, atomic terminal transition; no physical response event/queue; logical topic/correlation/code/payload preserved. | 7060–7139 |
| .11 | HISTORICAL / REFINED — §18 | All publication asynchronous, returns admission and correlation; optional requester-side blocking wait, nonblocking getResult; no self-wait, no circular dependencies or holding required locks/resources. | 7139–7164 |
| .12 | HISTORICAL / REFINED — §18 | Notify originating context on completion; retrieve by ID or completed-result iterator, batch wake; task notification signal only; no additional queue/mailbox; REST PATCH polling needs no wake. | 7164–7199 |
| .13 | HISTORICAL / REFINED — §18 | Independent pending execution-start deadline and requester wait timeout; wait timeout alone does not cancel; pending deadline cancels TimedOut; executing safe finish; overdue diagnostic only. | 7199–7226 |
| .14 | APPROVED | Monotonic wrap-safe deadlines; earliest pending deadline per context included in wait; bounded scan 64 entries; recheck before claim; no timer task; busy context may detect late but never execute expired request. | 7226–7263 |
| .15 | HISTORICAL / REFINED — §18 | Nonblocking authorized cancel(ID): pending cancelled, executing rejected, terminal already complete, unknown not found; atomically remove/release request and unused response reservation, terminal Cancelled via normal delivery/retention. Origin or lifecycle controller only. No new REST endpoint. | 7230–7266 |

Metadata candidate: correlation 8, requester context 4, deadline 4, completion timestamp 4, result data/handle 4, topic 2, result code 2, queue index 1, state 1, flags 1, reserved/reader count 1. Timestamp purpose must be revisited after expiry removal; exact layout provisional. Completion storage is authoritative; notifications are wake signals, not data. Historical candidate only; automatic response dispatch replaces explicit collection and scheduler-owned retention (§18).

## 6. Historical resource compatibility (AR-07.21; superseded by §19)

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
2. Coalescing and delivery: design approved in AR-07.23 below; verify implementation of partial delivery tracking, configuration mask union, producer recovery (including eviction), button gesture correctness, lost wake races and same-context grouping semantics.
3. Capacity liveness: verify backend-independent reservations, automatic response dispatch, requester-owned payload bounds and lifecycle protection under saturation (§18). Reader-count bounds, generation wrap, correlation/clock wrap, response max size and record metadata ABI. One reserved queue entry and completion record for lifecycle; no forced reclaim.
4. Shutdown: drain/cancel accounting including local reservations and necessary internal work, no self-deadlock, bounded restart failure, active flash safety, response grace and lifecycle exclusivity. Factory reset timeout policy approved in AR-07.24; verify implementation and protected configuration handling.
5. Streaming compatibility and generated schema bound, packed scalar/aggregate correctness, exact ABI, pool alignment, parser state and stack, no new REST limitations, all accepted operation status behavior. Confirm snapshot consistency without large lock or hidden heap costs.
6. Whole-system memory baseline: calculate remaining existing component footprints and transient allocations; compile/link target sizes; compare equivalent workloads, min heap ≥8192 B and meaningful improvement goal, largest block, peak heap/stack, queue/pool occupancy, latency, flash/RMT safety. Prior stack targets display ≥1024 B, weather/HTTP ≥2048 B are project acceptance context, not newly approved by this transcript register.
7. Native verification of resource matrix, cache/flash protection, filesystem safety, actual task service gaps. Wokwi-only results cannot establish native hardware safety.
8. Remaining AR-07.26: migration and validation plan. AR-07.25 criteria approved below. No implementation until explicitly authorized.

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

Catalogue design approval does not establish exhaustive source reconciliation or compiled/runtime validation. No implementation authorized. AR-07.23 is approved below.

## 12. AR-07.23 — Coalescing and delivery APPROVED

Evidence: subsequent conversation; user explicitly approved after clarification of generic publication failure.

- Replace pending notifications only if no consumer has ever claimed the event. Preserve partially delivered or executing immutable events; enqueue newer versions separately, subject to admission.
- ConfigurationChanged coalescing merges affected-section masks and retains the latest revision.
- ButtonStateChanged remains strict FIFO; never replace or evict. Producer handles publication failure with gesture-state recovery.
- Priority eviction applies only to lower-priority, entirely unclaimed, replaceable notifications.
- Publication failure is generic: explicit failure, producer retains ownership, scheduler updates diagnostics. No topic-specific recovery or automatic retries inside the scheduler.
- Producers own application-specific recovery: measurements retain dirty state and retry latest value at next scheduled opportunity; configuration notifications retry latest revision and accumulated change mask; button producer recovers gesture state; HTTP admission failure returns 503; internal requests retry or report failure according to service policy.
- Task notifications signal available work; scheduler state is authoritative. Avoid lost wakeups and duplicate delivery. No additional tasks, queues, mailboxes or dynamic allocations.

Technical verification remains: track whether an event was ever claimed even after individual delivery completes; ensure producer recovery also covers accepted notifications subsequently evicted, without adding topic-specific scheduler logic. Exact recovery implementation is not yet approved.

AR-07.24 approved below. No implementation authorized.


## 13. AR-07.24 — Lifecycle integration APPROVED

Evidence: subsequent conversation; user explicitly approved the consolidated lifecycle rules and factory reset timeout policy.

| Behaviour | Graceful restart | Factory reset |
|---|---|---|
| Scheduler state | Draining | Cancelling |
| New ordinary events | Reject | Reject |
| Pending events | Process | Cancel |
| Executing operations | Allow completion | Allow safe completion |
| Deferred configuration persistence | Flush | Discard |
| Flash operations | Complete safely | Complete safely |
| SystemExclusive acquisition | After draining | After cancellation and active work completion |
| HTTP response | Bounded transmission grace | Bounded transmission grace |

- Reserved lifecycle admission and completion capacity; permit internal work necessary for shutdown. Lifecycle controller must not wait for its own completion. Resource-free events respect the lifecycle gate. Never forcibly terminate executing operations.
- Graceful restart exceeding its shutdown deadline fails and returns to Running. Factory reset also aborts and returns to Running if safe quiescence cannot be achieved before its deadline, provided destructive reset operations have not started.
- Exact shutdown deadlines and HTTP transmission grace periods remain open. Verify recovery after aborted factory reset, including deferred persistence handling, lifecycle capacity liveness and post-destructive failure handling; no additional policy approved here.

AR-07.25 approved below. No implementation authorized.


## 14. AR-07.25 — Memory and performance acceptance criteria APPROVED

Evidence: subsequent conversation; user approved after clarification of the queue layout. The table below is historical; §17 supersedes storage layout and routine heap restrictions, not system acceptance thresholds.

| Component | Planning RAM |
|---|---:|
| Queue: 64 × (8 B mandatory header + 64 B inline storage) | 4608 B |
| Small pool: 4 × 96 B | 384 B |
| Medium pool: 2 × 384 B | 768 B |
| Large pool: 1 × 3712 B | 3712 B |
| Completion records: 8 × 96 B | 768 B |
| Pool metadata | 80 B |
| Routing/resources/synchronization/diagnostics | 512 B |
| Scheduler total | 10832 B |
| TelemetryService | 176 B |
| Resident total | 11008 B |
| Streaming parser scratch | 640–896 B |
| Active total | 11648–11904 B |

The optional request header occupies 16 B of inline storage (48 B remaining for inline request payload); notification payload capacity is 64 B. No capacity change. All sizes remain planning estimates pending ABI and concurrency verification.

Acceptance: minimum free heap ≥8192 B; largest contiguous block no regression under equivalent workloads; display stack headroom ≥1024 B, weather and HTTP each ≥2048 B; maintain 30 FPS target; no button responsiveness regression; zero lost accepted requests, memory leaks, routine scheduler heap allocations or additional FreeRTOS tasks; eliminate idle polling where not functionally required; preserve approved REST contracts and flash/RMT protection. Static RAM reduction is not mandatory; meaningful improvement in minimum heap, allocation predictability and stability is the objective. Establish complete existing footprint and verify concurrent payload/completion lifetimes before implementation. Native validation mandatory for hardware-dependent behavior.

Next: AR-07.26 implementation and migration plan. No implementation authorized.

## 15. AR-07.26 — Original migration plan (revised by §23)

Incremental phases: 26.1 pre-implementation verification; 26.2 scheduler core; 26.3 notifications/buttons/TelemetryService; 26.4 settings/display commands; 26.5 configuration/typed PATCH/REST; 26.6 weather/Wi-Fi/persistence/event-driven services; 26.7 lifecycle; 26.8 remove superseded infrastructure; 26.9 integration/regression/performance; 26.10 native validation/documentation/closure. Keep application buildable, no duplicate delivery, remove migrated infrastructure promptly, no unrelated changes. Phase dependencies may be refined.

### 26.11 — Automated testing APPROVED

Version unit tests, integration scripts, fixtures and manual procedures in Git. Each migration phase includes corresponding automated tests before closure. Prefer native host unit tests where feasible, ESP32/Wokwi concurrency tests, automated REST/lifecycle/stress/resource regression and browser tests where practical. Repeatable setup/assertions/cleanup, explicit PASS/FAIL, configuration restoration, separate fast and longer suites. Manual tests only where necessary, especially physical hardware and visual checks. Codex implements tests; user runs them locally. No automatic Codex execution. Inspect existing test infrastructure before framework selection.

### 26.1 — Verification in progress

Groups A memory, B capacity, C integration, D testing. Source archive confirmed by user as 688b967. Subsequent authorization was limited to baseline instrumentation, test-runner changes and user-executed diagnostic builds/tests. No scheduler implementation authorized.


## 16. AR-07.26.1 — Group A: memory baseline CLOSED (2026-12-31)

Closure means evidence collection completed, **not** that the existing firmware meets all acceptance criteria. Baseline source identity is user-confirmed; build IDs are runner labels, not independently verified binary hashes. Wokwi Basic, `esp32dev_wokwi`. Native validation remains mandatory.

### A01 — ABI and footprint

Measured ESP32 sizes (bytes): Event 70; EventQueue 2444; EventDispatcher 2776; SettingsRequest 28; SettingsResult 52; SettingsMailbox 40; ConfigurationRequest 3992; ConfigurationSnapshot 3936; ApplicationConfig 3912; ConfigurationMailbox 4264 (includes AsyncMutationSlot 4232); OperationScheduler 128; WeatherService::Resolution 168. Weather queue backing/control/handle 264; settings/scheduler/weather loop state 87/17/176.

Non-overlapping selected resident footprint: 2444+2776+40+4264+128+264+87+17+176 = 10196 B. Excludes unrelated service state, stacks, allocator overhead and inter-object padding. Proposed 11008 B resident is +812 B (~8%); illustrative active existing 14188 B (one ConfigurationRequest) versus proposed 11648–11904 B. These are component-level comparisons, not measured whole-system peak savings. Large pool 3712 B is for compact typed data, not a full ApplicationConfig. Capacity and proposed ABI remain to verify in Groups B–D and implementation.

### A02 — Test method and evidence

Versioned `test/runtime-resources.py` supports independent scenarios, fresh reset, filtered UART/HTTP JSON, restoration, explicit functional verdicts and separate expected 503 deferrals. Boot build: `MATRIX_AR07261_MEMORY=1`; operation build additionally `MATRIX_OPERATION_HEAP_TRACE=1`; startup and HTTP traces enabled in both. Operation-local monitor changes the minimum scope; never treat its minima as boot-wide. Heap readings are system-wide, largest blocks are point samples, and HTTP dispatch trace is limited to first 32 dispatches. UI replay is not browser automation. Readiness corrections for display and PATCH tests separate readiness from workload; PATCH waits for valid weather, resolved location, saved configuration and two matching saved ETags. A02-08.1 waits for weather lease marker before HTTP and requires confirmed overlapping dispatch and successful weather. Preserve original runs as evidence.

#### Boot-wide results (bytes)

| Scenario | Evidence file | Runner verdict | HTTP success / expected 503 | Observed minimum heap | Heap threshold |
|---|---|---|---:|---:|---|
| A02-01 | `results(1).json` | PASS | 0 / 0 | 13536 | PASS (observed window) |
| A02-01 | `results.json` | FAIL | 0 / 0 | — | N/A |
| A02-02 | `results(2).json` | PASS | 3 / 5 | 10444 | PASS (observed window) |
| A02-03 | `results(3).json` | INCONCLUSIVE | 6 / 1 | 57080 | PASS (observed window) |
| A02-03 | `results(4).json` | PASS | 7 / 14 | 8140 | FAIL |
| A02-04 | `results(5).json` | PASS | 32 / 0 | 13524 | PASS (observed window) |
| A02-05 | `results(6).json` | FAIL | 1 / 0 | 84024 | PASS (observed window) |
| A02-05 | `results(7).json` | FAIL | 1 / 0 | 75768 | PASS (observed window) |
| A02-05 | `results(8).json` | PASS | 40 / 0 | 13516 | PASS (observed window) |
| A02-05A | `results(9).json` | PASS | 20 / 0 | 13604 | PASS (observed window) |
| A02-05B | `results(10).json` | PASS | 20 / 0 | 13524 | PASS (observed window) |
| A02-05C | `results(20261231-065249).json` | PASS | 20 / 0 | 13484 | PASS (observed window) |
| A02-06 | `results(20261231-065503).json` | FAIL | 6 / 19 | 6900 | FAIL |
| A02-06 | `results(20261231-070433).json` | PASS | 100 / 55 | 13312 | PASS (observed window) |
| A02-07 | `results(20261231-070832).json` | PASS | 0 / 0 | 13520 | PASS (observed window) |
| A02-08 | `results(20261231-071306).json` | INCONCLUSIVE | 75 / 75 | 7748 | FAIL |
| A02-08.1 | `results(20261231-074555).json` | PASS | 115 / 35 | 7376 | FAIL |
| A02-09 | `results(20261231-075415).json` | PASS | 102 / 55 | 13512 | PASS (observed window) |

Early A02-01 dependency failure, A02-03 incomplete route admission, A02-05 readiness failures and original A02-06 revision/persistence race are retained; corrected runs completed. Original A02-06 startup minimum 6900 B is genuine despite functional abort. A02-08 lacked confirmed weather overlap (trace budget exhausted); A02-08.1 resolves this. A02-02 ends before first weather completion. All listed runs report zero unexpected HTTP failures/timeouts; this does not override runner failures.

#### Operation-local results (bytes)

| Scenario / evidence | Operation | Count | Lowest local minimum | Monitor start/stop | Heap threshold |
|---|---|---:|---:|---|---|
| A02-06 / `results(20261231-081631).json` | location.resolve | 1 | 15988 | PASS | PASS |
| A02-06 / `results(20261231-081631).json` | weather.fetch | 1 | 13424 | PASS | PASS |
| A02-06 / `results(20261231-081631).json` | config.patch | 10 | 56900 | PASS | PASS |
| A02-06 / `results(20261231-081631).json` | config.save | 10 | 43104 | PASS | PASS |
| A02-07 / `results(20261231-080454).json` | location.resolve | 1 | 16440 | PASS | PASS |
| A02-07 / `results(20261231-080454).json` | weather.fetch | 1 | 13440 | PASS | PASS |
| A02-08.1 / `results(20261231-080948).json` | location.resolve | 1 | 15948 | PASS | PASS |
| A02-08.1 / `results(20261231-080948).json` | weather.fetch | 1 | 5420 | PASS | FAIL |
| A02-09 / `results(20261231-082653).json` | location.resolve | 1 | 16484 | PASS | PASS |
| A02-09 / `results(20261231-082653).json` | weather.fetch | 1 | 13480 | PASS | PASS |
| A02-09 / `results(20261231-082653).json` | config.patch | 10 | 56768 | PASS | PASS |
| A02-09 / `results(20261231-082653).json` | config.save | 10 | 43736 | PASS | PASS |

A02-07 operation runner FAIL due to user-confirmed manual reset while UART was not ready; second boot completed both operations, accepted as valid isolated evidence without rerun. Other operation runs functionally PASS. A02-08.1 confirms 32 traced overlapping dispatches; isolated versus contended weather minimum 13440 → 5420 B (−8020 B), both start at 80904 B. Contended minimum is 2772 B below acceptance. Largest block before/after isolated 69620/69620 B, contended 49140/49140 B: fragmentation already present before contended retrieval. Boot-wide overlap run minimum 7376 B, final largest 42996 B versus isolated 69620 B. Do not infer exact allocation ownership or persistent fragmentation from these samples.

#### Recovery and architectural findings

- A02-04: 32 successful steady GETs; configuration snapshot point delta 4100 B, entry-to-encoded about 21 KB, no progressive decline in eight rounds. This is not isolated allocation accounting.
- A02-05A/B/C: GET+GET stable; same-state and alternating POST+GET both accumulate ~260 B/cycle. B baseline/after/120s 80120/77516/80144 B; C 80096/77500/80120 B. Largest block 69620 B throughout comparison samples. Recovery between 60 and 120 s. POST-associated accumulation independent of display state change; TCP/lwIP lifecycle plausible but unproven. Source review of request ownership found no confirmed leak. Defer transport root-cause verification to native testing.
- A02-09 boot baseline/after/120s 80108/77536/80144 B; operation-local 80100/77532/80132 B. Largest block 69620 B throughout both recovery runs. No evidence of permanent leakage or persistent fragmentation under these workloads. Not a long-duration guarantee.
- Operation-local PATCH minimum 56768 B and save minimum 43104 B across the two transaction runs; persistence has larger observed transient footprint. Weather/TLS plus HTTP is the critical risk. Application-level deferral alone does not prevent concurrent transport/system allocations. Exact allocation ownership remains unverified.
- Stack margins are narrow: boot A02-09 display 1048 B, HTTP 2060 B (24/12 B above thresholds), weather 3080 B. Operation A02-09 display 1096, HTTP 2140, weather 2952 B. Monitor all during migration.

### Post-migration verification requirements

Retain AR-07.25 thresholds unchanged: minimum heap >=8192 B in equivalent boot-wide and operation-local stress windows; no largest-block regression under equivalent phases/workloads; display stack >=1024 B, weather/HTTP >=2048 B. Repeat the same fixtures, pacing, readiness gates, trace scopes and recovery periods. Preserve functional verdicts separately from memory acceptance; confirm weather overlap and successful retrieval, all accepted transactions complete and persist, restoration passes, no unexpected failures/timeouts. Verify temporary accumulation recovers and no progressive residual loss; preserve 30 FPS, responsiveness, REST/flash/RMT contracts, no extra tasks or routine scheduler heap allocation. Native validation remains required. Compare compiled resident ABI and actual system minima, not illustrative component totals.

Memory-aware admission and earlier transport pressure mitigation are candidates for evaluation, **not approved changes** to the resource matrix. Revisit if migration does not meet thresholds; do not assume the scheduler alone fixes TLS/HTTP contention. Keep temporary ABI instrumentation until equivalent measurements are complete or its removal is explicitly authorized. No further Group A baseline runtime tests planned.

### Verification status

Group A CLOSED (A01 ABI and A02 baseline complete; existing firmware memory acceptance failures retained). Group B CLOSED at design level; provisional capacities and runtime verification in §18. Group C OPEN: integration contracts and ownership. Group D OPEN: test infrastructure and coverage. No scheduler implementation authorized.


## 17. AR-07.27 — Unified Payload Management (APPROVED, 2026-12-31)

Evidence: subsequent conversation, explicit approvals through 27.6. 27.3 was reviewed and progression authorized; its detailed synchronization protocol remains to verify. This section is normative wherever earlier sections conflict. No implementation authorized.

### 27.1 — Contract and boundaries

Scheduler owns scheduling metadata, correlation, admission and dispatch; it references all stored payloads solely through opaque handles. PayloadManager exclusively owns typing, sizing, alignment, storage selection, allocation, reservation, ownership enforcement, object lifetime, read leases, sensitive zeroization and diagnostics. Inline/small versus extended storage is private to PayloadManager. No payload sizes or storage-class decisions in scheduler or application consumers. Backend contract provides allocation, deallocation and statistics, with necessary thread safety; no application semantics. Compile-time selection initially; only selected backend contributes code/storage. Runtime selection is a future option, no live switching requirement. No new task.

### 27.2 — Layout and ownership

32-bit handle: 24-bit generation, 8-bit descriptor index, zero invalid. Static descriptor table, 16 B target per descriptor, 80 provisional descriptors (1280 B); actual simultaneous ownership and ABI to verify. Single owner, explicit transfer, immutable published payloads, controlled read leases; copied handle does not confer ownership. FREE → RESERVED → OWNED → RETIRED → RECLAIMING → FREE; cancellation/construction failure also reclaim reserved storage. Destruction, zeroization and deallocation exactly once outside metadata locks. Generation wrap and reader bounds remain open.

64 queue entries retained provisionally; 12 B metadata-plus-handle target (768 B), request correlation placement unresolved. Eight completion records, 36 B target (288 B), subject to reconciliation with earlier 32 B metadata candidate already containing a result handle. Earlier 8-bit subscriber masks versus proposed 16-bit masks also require reconciliation; no expansion assumed approved. Combined scheduler queue/completion target 1056 B versus historical 5376 B, a relocation of 4320 B, NOT a net saving. Total resident and active RAM TBD including descriptors, backend storage, allocator metadata, synchronization, correlation and parser scratch. Historical 11008 B resident/11648–11904 B active estimates no longer normative. Compact typed PATCH and 4096 B wire limit remain; 3680 B encoded bound remains provisional, not a storage limit.

### 27.3 — Transactional admission

Reserve queue and completion resources, reserve typed request and maximum required result storage via PayloadManager, construct/validate request, recheck lifecycle and commit publication, wake outside locks. Before commit, rollback all acquired reservations on failure; HTTP 202 only after commit. Preserve terminal response storage guarantees; requester-owned retention and read leases follow §18. No nested scheduler/PayloadManager metadata locks; no allocation, construction, destruction, zeroization or blocking I/O under either lock. No indefinite waits or eviction of accepted work. Protected lifecycle entry/record and payload capacity; managed heap must physically secure required lifecycle storage in advance. Exact reservation deadlines, rollback races, lifecycle replacement and commit protocol remain open. Preserve earlier pending deadline, cancellation and resource rules subject to §18 automatic response delivery.

### 27.4 — Interchangeable backends

A: fixed pools, original 4×96 + 2×384 + 1×3712 B extended classes as historical reference only; small storage and final dimensions TBD. B: dedicated variable-size arena, alignment, adjacent free-block coalescing and largest-free-block reporting; evaluate existing lightweight allocator before custom implementation. C: managed system heap, aggregate/individual limits and minimum heap safety thresholds; admission checks alone cannot guarantee future heap availability. Optional common small-payload fast path independently configurable; frequent notifications should avoid routine heap allocation where practical. Earlier blanket prohibition on routine scheduler heap allocations is superseded by storage-agnostic scheduler and bounded backend allocation; no hidden scheduler allocation. Common metrics: reserved/active/allocated bytes, peaks, attempts/failures, latency, descriptor counts, reservations and largest allocatable block where applicable. Illustrative flags MATRIX_PAYLOAD_BACKEND (1/2/3), MATRIX_PAYLOAD_SMALL_FAST_PATH; names not finalized.

### 27.5 — Automated comparison

PM-01–14: allocation/alignment, typing, stale handles, ownership, read leases, exhaustion, rollback, result reservation, zeroization, concurrency, lifecycle saturation, randomized stress, object lifetime, injected failures. PB-01–09: frequent small notifications, mixed sizes, large transactions, concurrent retained results, fragmentation patterns, burst/recovery, long randomized workloads, repeated large/small cycles, lifecycle under load. Identical reproducible seeds/sequences; version-controlled common tests; machine-readable results with build/backend/environment identity. Host unit tests, Wokwi Basic target functional/concurrency tests, native hardware final performance. Reuse A02-01–09 including A02-05A/B/C and confirmed A02-08.1 overlap. Compare equal-budget and individually optimized rounds. Measure static RAM, idle/min heap, largest block, requested/allocated bytes, latency median/P95/P99/max, rejection reasons, recovery, FPS, HTTP latency, stack and flash. Framework, durations and exact tolerances TBD; user runs tests locally, no automatic Codex builds/tests.

### 27.6 — Selection

Mandatory gates: all applicable correctness tests pass; zero leaks, corruption, lost accepted requests, failed terminal publication or deadlocks; lifecycle admission under saturation; minimum heap 8192 B; largest block no regression on equivalent workload; display stack 1024 B, weather/HTTP 2048 B minimum; 30 FPS target, no button regression, no additional tasks. Preserve REST and flash/RMT safety. Compare qualifying backends using approved weights: runtime memory efficiency 25%, fragmentation resistance 20%, allocation predictability 15%, capacity utilization 15%, maintainability 15%, extensibility 10%. Normalization TBD. Prefer simpler backend on comparable results; if none qualifies, revisit architecture, not thresholds. Retain all three implementations with common correctness coverage; production includes only selected backend; full comparative regression on relevant changes or reconsideration. Native hardware final acceptance mandatory.

### Group B resumption

B01 closed provisionally: 64 entries retained; synthetic 200 ms service gap estimate 52 entries, not a measured hard bound; verify assumptions and native service gaps. B02.1/B02.2 preliminary payload size estimates retained as workload inputs, not slot assignments: location 88 B, password ~76–80 B, detailed result ~156 B, typed PATCH ~3680 B, Wi-Fi credentials at least 98 B, scan array estimated 528 B (owner-managed snapshot proposed), ApplicationConfig measured 3912 B (compact replacement proposed, unverified). Source contracts and exact ABI require verification. B02.3–B06 design verification closed provisionally in §18. Group A measured baseline unchanged; Groups C/D open. Integrate PayloadManager and backend tests into migration phases before dependent consumers; exact sequencing pending Group B–D closure. No firmware changes authorized.


## 18. AR-07.26.1 — Group B design verification CLOSED (provisional, 2026-12-31)

Evidence: subsequent conversation, explicit user approvals through B06.2. This section supersedes conflicting earlier response collection, retention and storage assumptions. Keep the original simple publish/subscribe mechanism; no new tasks, mailboxes or application-facing polling interfaces. Closure is design-level only, not measured capacity or runtime acceptance.

### B01–B02 — Capacity and payload ownership

64 queue entries (63 ordinary + 1 lifecycle), 8 internal response dispatch records (7 ordinary + 1 lifecycle), 80 payload descriptors (including 2 lifecycle-protected descriptors) remain provisional. Backend storage capacity is independent. Conservative descriptor accounting: 64 queue entries/reservations + 8 response reservations + 8 transient/requester-owned descriptors. Do not double-count producer reservations backed by queue entries or ownership transfers. Replacement staging, read leases, requester-owned results and reclamation must fit the transient budget or cause recoverable admission failure; no proven concurrency bound yet. Lifecycle capacity must remain protected throughout ownership transfer and release. 16 B descriptor and 12 B queue entry targets remain ABI estimates; retain original topic-local 8-bit masks unless separately approved. Correlation placement and response metadata layout remain open. B01 synthetic 200 ms gap estimate 52 entries, 12 spare; native interruption and actual occupancy require measurement. B02 payload estimates in §17 are workload inputs, not limits.

### B03 — Automatic response subscription and dispatch

Notification is one-way, Request has exactly one execution owner, Response is mandatory and correlated. Admission automatically establishes a one-shot response subscription for the originating service and reserves response tracking and payload storage. Every accepted Request produces exactly one terminal Response (success, failure, cancellation or pending deadline expiry). The scheduler dispatches it to the requester through the normal event mechanism, wakes its execution context and transfers ownership on delivery; remove the subscription and release the internal record. No explicit subscribe, poll, collect, acknowledge, separate response queue or scheduler-owned historical result table. Internal response records participate in normal arbitration independently of ordinary queue capacity; inherit Request priority and starvation protection; never evict. Request payload released when execution/cancellation ends. Requester processes or discards delivered response, including disconnected HTTP clients. HTTP operation status retention belongs to HttpService, preserving latest terminal PATCH/system status until superseded and existing operation IDs/status semantics; compact status or explicitly owned payload, not scheduler retention. Release payload when no longer needed, including serialization/send failure. Read leases remain PayloadManager responsibility. Delivery requires runnable registered context; verify actual HTTP execution integration in Group C.

### B04 — Saturation and starvation

Retain AR-07.23: only wholly unclaimed replaceable notifications coalesce or may be evicted by higher-priority events. FIFO button events, accepted requests and responses protected. ConfigurationChanged merges section masks/latest revision. Preserve queue position and bypass counter on coalescing; failed replacement preserves original. Release displaced payload via PayloadManager; account for temporary coexistence. Existing three eligible bypass rule, no accumulation while blocked, FIFO among protected eligible events, no preemption. Verify producer recovery including eviction, lost wakes, ordering and repeated saturation across backends.

### B05 — Lifecycle

One outstanding lifecycle operation; reject another explicitly. Protected queue/response/descriptor/storage capacity included in totals; managed heap physically secures required storage in advance. Restart drains accepted work and flushes persistence; factory reset cancels pending work, finishes executing work safely and discards deferred persistence as required. Dispatch terminal responses for accepted ordinary requests before destructive execution; resolve conflicting leases and persistence, acquire SystemExclusive after barrier, preserve bounded HTTP acknowledgement/grace. No requirement to free every unrelated payload. Abort to Running before destructive execution if deadline exceeded; previously cancelled work remains cancelled. Exact lifecycle acknowledgement ordering (no premature success or duplicate terminal response), deadlines, notification accounting and protected capacity recovery remain Group C/runtime verification items.

### B06 — Historical resource and memory admission (execution policy superseded by §19)

Retain AR-07.21 matrix and flash/RMT protection. Declare complete resource requirements; acquire atomically or remain pending; no incremental waits for scheduler resources, no self-wait. Scheduler, PayloadManager and backend metadata locks not nested; no allocation, destruction, callbacks, I/O or wake under scheduler/PayloadManager locks. Reserve terminal response storage before acceptance. Application working-memory failure must be handled by consumer. No additional memory-aware scheduler mechanism now: compare all backends against Group A, including isolated weather minimum 13440 B and confirmed concurrent weather/HTTP minimum 5420 B (below 8192 B gate). If failures remain, investigate before targeted safeguards; payload budgets, early HTTP rejection or existing resource serialization are candidates only.

### Historical closure and next work (superseded by §§19–23)

Group B closed provisionally at design level. All capacities, ABI, transient ownership bounds, dispatch progress, lifecycle acknowledgement and native timing/memory acceptance remain to verify. No firmware changes or builds authorized. Group C next: source-derived integration contracts, beginning with Wi-Fi scan/connect/provisioning ownership and HTTP acknowledgement; then typed PATCH compatibility and execution ownership/obsolete dependencies. Group D testing infrastructure remains open.


## 19. Revision 9 — Final unified event and execution architecture (APPROVED)

### 19.1 — Components and scope

EventScheduler is the sole public coordination authority for event communication and scheduled execution. Retain and adapt EventQueue (pending metadata, FIFO, replacement/eviction) and EventDispatcher (registration, routing, handover). Adapt existing OperationScheduler into an internal ExecutionScheduler (name illustrative): authorization, arbitration, active execution and lifecycle control. No independent public execution path, competing locks, additional task, mailbox or scheduling queue. PayloadManager remains independent and storage-agnostic from the scheduler's perspective. Remove SettingsMailbox, ConfigurationMailbox, AsyncMutationSlot control and weather resolution queue when replacements are verified. Preserve compact HTTP status records and existing owner state, not obsolete transport mechanisms.

Use C++ interfaces and common base classes for EventScheduler/service communication where genuinely shared; inspect existing EventListener and service declarations before choosing hierarchy. Shared registration, submission, subscription and wake helpers where applicable; no forced task model, duplicate buffers or unrelated refactoring. Use RAII for leases and execution authorization. Comprehensive C++ optimization review (inheritance, interfaces, templates, RAII, move semantics, duplication, memory/performance) is BoW after migration; not a prerequisite.

### 19.2 — Execution authorization (supersedes AR-07.5, AR-07.21 concurrency matrix and B06 policy)

Initially at most ONE scheduled resource-intensive operation system-wide. Serialize configuration mutations/replacement/password and persistence, weather retrieval/location resolution, Wi-Fi scan/provisioning/connection work requiring significant resources, memory-intensive HTTP processing (including configuration GET serialization and PATCH parsing), web asset read/transmission and flash access. Restart/reset require exclusive lifecycle execution after preparation barrier. This applies even when an operation does not originate in an event. No bypass through local calls, REST handlers, periodic work or service-specific queues. Acquire authorization BEFORE significant transient allocation; hold through protected work and release of its transient resources. Use RAII for all exit paths. Nested work within the same authorized operation uses its existing authorization, not recursive acquisition. No waiting on dependent work while holding authorization; split phases/release before waiting where needed, preserve atomic application semantics. No indefinite wait or forced reclaim of executing work. Use existing contexts and wake mechanism; no new scheduling queue. HTTP admission must fail cleanly when necessary rather than block progress of a dependent operation. Verify exact source paths during migration.

Lightweight notifications, periodic display rendering, button and sensor sampling remain independent; this is not a global single-threaded system. Lightweight callbacks must not start unauthorized resource-intensive work. Preserve flash/RMT coordination, existing timing and watchdog. 30 FPS framebuffer rendering; unchanged LED data not retransmitted unless forced. Resource compatibility alone is not sufficient to allow overlap; previous compatibility matrix is historical only. Selective concurrency may be reconsidered only after measurements show safe memory headroom and meaningful benefit, with explicit approval. No new dynamic memory-aware scheduling mechanism initially. Admission/reservation budgets remain enforced; serialization is not itself proof of minimum heap because independent work and retained payloads still consume memory.

### 19.3 — Independent lifecycles and handover (supersedes executing masks/counters)

Notification delivery ends at successful handover to every intended subscriber, not handler completion. One pending subscriber mask identifies which consumers remain; no executing subscriber mask, executing counter or separate pending count. Atomically claim delivery and establish valid read lease before clearing bit; failed handover must not lose delivery. Implement without nesting scheduler and PayloadManager locks (staged claim/lease/commit with rollback and protected entry identity as necessary). Release queue entry and scheduler ownership when final pending bit clears; leases keep immutable payload alive independently. A deliveryStarted flag protects partially delivered entries from replacement/eviction even when handlers finish. In-progress handover also protected. No callbacks under locks. Zero-subscriber notification completes without retained payload. Request delivery similarly frees queue entry after handover, but active execution authorization and terminal Response obligation remain tracked independently, preferably in reserved Response record; never release authorization merely on delivery. Request owner releases request payload when no longer needed; terminal Response exactly once; release execution authorization only after protected work and transient resources are resolved. Response delivery transfers ownership to requester; scheduler releases record/subscription after successful handover, subject to any still-required execution bookkeeping. No scheduler historical results or requester polling/collection/ack API. HTTP status polling remains external API only.

### 19.4 — Provisional metadata and capacities

64 queue entries (63 ordinary +1 lifecycle), 8 Response records (7+1), 80 descriptors (2 protected within total), compile-time configurable. Descriptor budget: 64 queue-associated +8 reserved/pending responses +8 independent/transient. Additional eight planning allowance: HTTP 2, other service ownership 2, replacement overlap 2, deferred reclamation/headroom 2; not per-service quotas or proven bound. Compact HTTP status extraction avoids long-lived payload retention; synchronous send may retain until serialization/send completes or fails/times out. TCP retransmission is transport-managed; disconnected client does not imply resend on new connection. Shared ordinary capacity, clean rejection under saturation; preserve accepted work and physically protected lifecycle storage. Validate peak simultaneous ownership and recovery. No double counting transfers/reservations.

Use one 16-bit pending subscriber mask (stable consumer indices, multiple topics do not consume extra indices, automatic correlated subscriptions reuse requester identity). Earlier reported baseline inventory of 10 consumers is not independently reverified in this revision; validate final migrated consumers including internal views and new owners. Reject overflow; no reuse while outstanding references exist. Same-context typed calls preferred where appropriate, no view refactor solely to reduce count.

Queue entry target 12 B (768 B total), provisional fields: topic 1 B, type/priority 1 B, pending mask 2 B, Response record index 1 B, bypass 1 B, flags 1 B, payload handle 4 B, remaining byte/padding as needed. No executing subscriber counter. Correlation ID stored in reserved Response record, compact index in Request entry; monotonic uint64 per boot, zero invalid. Response record target 36 B and descriptor target 16 B are estimates, not requirements; verify alignment, fields, index/handle validity and lifetime with target ABI. Prefer clarity over complicated packing to save 256 B. Actual topic width, record layout, deadlines and active operation metadata determined during implementation. No net RAM savings claim until whole-system measurement.

## 20. Group C — Integration and lifecycle (design closed)

Retain existing owner contexts, no new tasks. DisplayEngine core 1 with InputController, DateTime/Weather core 0; Wi-Fi/config/HTTP existing contexts. TelemetryService no task, owner snapshots. Replace polling solely for work detection with task notifications after publication/resource release; preserve connection, weather retry, persistence deadlines, periodic display/sensor/button cadence. Same-context typed calls allowed but scheduled work still requires authorization. No self-wait. HTTP Response handler executes in owning context, compact status extracted promptly, original payload released when no longer needed. Verify actual integration and lost-wake races.

WiFiScanRequested/Result, WiFiConnectionRequested/Result, WiFiProvisioningRequested/Result use standard Request/Response. Retain Wi-Fi owner state and scan snapshot, no duplicate scan storage. Preserve existing acknowledgement-before-disruptive-transition behavior (reserveStation/acknowledgeStation contract to verify); connection acceptance not successful connection, NetworkStateChanged reports actual state. Sensitive credential payloads generic zeroization; no credential semantics in PayloadManager.

Typed PATCH: 4096 B wire limit, sparse streaming typed representation; 3680 B reference estimate, not allocator-imposed limit. Structural/malformed JSON HTTP 400 before admission (approved change), semantic failure 422 and stale revision 412 via asynchronous terminal status, 503 admission failure, 202 only after commit. Owner validates/applies/persists; preserve existing migration, atomicity and REST contract otherwise. Replacement replaces rather than merges; use existing migration/validation/transactional persistence; full ApplicationConfig 3912 B reference, representation/peak verify. Step 40 portable Backup/Restore outside scope.

Lifecycle: reserve protected entry, record, descriptors and storage; commit Request BEFORE attempting HTTP 202. Once accepted, disconnect/send failure does not cancel. Enter Draining (restart) or Cancelling (factory reset), reject new ordinary Requests; drain or cancel pending with terminal Responses, safely finish active work, resolve persistence, dispatch outstanding terminal Responses, verify barrier. Do not acquire exclusive authorization prematurely and block draining. Preserve factory reset recovery marker and flash protection. Preparation deadline failure before irreversible commitment returns Running with terminal failure; previously cancelled work remains cancelled. Successful lifecycle terminal Response means committed to execution, not reboot completed. After barrier and successful commitment, proceed once original HTTP acknowledgement attempt completed/disconnected/timed out; no second HTTP acknowledgement required for already sent 202. Local button operation has no HTTP requirement. No extra mailbox/task/polling. Exact synchronization and marker failure ordering verify during 26.7; do not report success while still abortable. Transport acknowledgement timeout after commitment does not cancel. No need to free unrelated payloads. One lifecycle operation outstanding; second rejected.

## 21. Group D — Automated acceptance specification (design closed)

Reuse existing C++ host runners, Python REST/UART/runtime-resources.py, JavaScript/browser and web asset tests where applicable; inspect actual fixtures before extending. No new framework without need. Deterministic seeds, independent setup/cleanup, machine-readable results, fast versus extended stress, no production instrumentation overhead. Host correctness first, Wokwi Basic integration, native authoritative timing/heap/flash/RMT/power-loss. User runs tests locally.

| Suite | Required coverage (scenario IDs retained) |
|---|---|
| EQ-01–16 | Empty, insert/remove, FIFO, exhaustion, protected capacity, reserve/commit, rollback, replacement, merge, eviction, partial delivery protection, in-progress handover protection (not executing handler tracking), accepted Request protection, handle integrity, repeated saturation, randomized invariants |
| ED-01–18 | Registration, duplicates, unsubscribe, exactly-once fanout, filtering, no subscribers, designated Request owner, automatic Response subscription, routing, correlation isolation, one-shot removal, partial delivery, owner context, reentrant publish, lease/ownership handover, exhaustion, repeated cycles, concurrent dispatch |
| ES-01–28 | Notification/Request admission, rollback, priority, FIFO, three-bypass protection, blocked event accounting, protected FIFO, no preemption, execution serialization (replaces compatible concurrency), conflicting work exclusion, atomic authorization, release/wake, lightweight independent work, Response priority, full queue completion guarantee, exactly one terminal Response, protected lifecycle, draining, cancelling, barrier, preparation timeout, acknowledgement timeout, concurrent admission, reentrancy, wake races, saturation recovery, randomized invariants |
| PM-01–18 | Alignment, type, stale handle, ownership, leases, exhaustion, rollback, response reservation, zeroization, concurrency, lifecycle protection, random stress, object lifetime, injected failure, independent payload lifetime, retained payload saturation, replacement overlap, deferred reclamation |
| PB-01–09 | Frequent small, mixed, large, concurrent retained, fragmentation, saturation/recovery, long random, alternating large/small, lifecycle under saturation |
| SI-01–24 | DateTime, sensors, buttons, display commands, PATCH, replacement, configuration notifications, persistence, location, weather, Wi-Fi, network state, concurrent admission, weather/HTTP serialization, flash/display, disconnect, timeout, retained response saturation, cross-core delivery, wake-up, periodic timing, static framebuffer, dynamic framebuffer, sustained workload |
| LF-01–22 | Idle restart, pending work, deferred persistence, weather, idle reset, pending cancellation, executing work, queue saturation, payload saturation, concurrent lifecycle, rejection during transition, acknowledgement success, disconnect, acknowledgement timeout, preparation timeout, abort recovery, local buttons, restart persistence failure, reset marker failure, interrupted reset recovery, post-boot validation, repeated cycles |

Additional explicit assertions across suites: no unauthorized execution path (including HTTP GET/assets, parsing before authorization, direct local operations); maximum one active scheduled operation; nested authorization reuse and no dependency/self-wait deadlock; authorization held until transient resource cleanup; final Notification handover frees queue entry before handler completion while read leases protect payload; no duplicate delivery or premature reclaim on failed handover. Replace any earlier test requiring concurrent resource-compatible execution or subscriber execution tracking. All applicable tests pass, zero lost accepted Requests/Responses, leaks, corruption, deadlocks, invalid ownership or resource violations; lifecycle admission under ordinary saturation succeeds 100%. No callbacks, blocking I/O, allocation/destruction or logging under scheduler metadata lock.

## 22. Quantitative acceptance and backend selection

Mandatory: minimum free heap >=8192 B, largest contiguous block no regression on equivalent workload, display stack >=1024 B, weather and HTTP >=2048 B, 30 FPS target, 10 ms button sampling, no button responsiveness regression, no unnecessary static LED transmission, zero additional tasks. Preserve REST behavior except explicitly approved changes. Measure total combined resident/active footprint (not isolated queue savings), idle/min heap, operation-local and boot-wide minima, largest block, recovery, stack, flash, payload requested/allocated bytes, descriptor peaks and rejection reasons. Latency median/P95/P99/max for publication, admission, dispatch, end-to-end Request/Response, authorization/release, lock hold/contention and allocation/release. No arbitrary timing thresholds before native baseline; agree material regression tolerances before comparative acceptance. Preserve existing HTTP/PATCH/persistence responsiveness and avoid unnecessary scheduler-induced delays; serialization trade-offs measured, not assumed absent.

Repeat Group A workloads, especially A02-08.1 (operation-local weather minimum 5420 B vs isolated 13440 B; 2772 B below gate) and recovery tests. Under new policy, test contention attempts and correct exclusion, not require old unsafe overlap. If still below gate, investigate measured cause before targeted safeguards. Compare fixed pools, variable arena, managed heap with/without optional small fast path; same seeded sequences and lifetimes, equal budget then optimized configurations. All correctness gates before scoring: runtime memory 25%, fragmentation 20%, predictability 15%, utilization 15%, maintainability 15%, extensibility 10%. Prefer simpler comparable backend; none qualify means revisit design, not relax gates. Retain all three in repo; compile only selected backend. Exact budgets/durations/normalization and tolerances deferred to benchmark preparation. Native validation mandatory.

## 23. Final implementation roadmap and remaining verification

| Phase | Scope / acceptance gate |
|---|---|
| 26.1 | Design review closed; revision 9 consolidation; source/ABI checks deferred to dependent steps |
| 26.2.1 | PayloadManager backend-independent core: handles, descriptors, ownership, leases, lifetime; host core PM tests |
| 26.2.2 | Fixed pool backend; applicable PM tests |
| 26.2.3 | Variable arena backend; applicable PM tests |
| 26.2.4 | Managed heap backend; applicable PM tests |
| 26.2.5 | Optional small fast path; applicable PM tests across configurations |
| 26.2.6 | Adapt EventQueue; EQ tests |
| 26.2.7 | Adapt EventDispatcher; ED tests |
| 26.2.8 | EventScheduler, internal ExecutionScheduler and common communication interfaces/base functionality; ES and combined tests |
| 26.3 | Notifications/buttons/Telemetry; notification/display regression. Phase remains open. |
| 26.3.2 | Complete: centralized topic registration, display consumer registration and registration freeze |
| 26.3.3 | Complete: `DateTimeChanged` / `DateTimeData`, TimeView and DateView |
| 26.3.4 | Complete: `ButtonStateChanged` / `ButtonStateData`, InputController and dispatch/display stack optimization |
| 26.3.5 | Next: TelemetryService migration |
| 26.4 | Settings/display commands; remove SettingsMailbox; integration tests |
| 26.5 | Configuration/typed PATCH/REST; remove ConfigurationMailbox/AsyncMutationSlot; REST regression |
| 26.6 | Weather/Wi-Fi/location/persistence/wake-up; migrate all relevant authorization paths; concurrency tests |
| 26.7 | Restart/Factory Reset; LF tests |
| 26.8 | Remove obsolete infrastructure including old standalone OperationScheduler; verify no bypass/duplicate path |
| 26.9.1 | Full automated functional regression |
| 26.9.2 | Comparative backend benchmarks |
| 26.9.3 | Memory/performance optimization and acceptance |
| 26.10 | Native hardware validation, documentation, closure |

The integrated checkpoint provisionally uses `ManagedHeapBackend` with the
inline payload fast path disabled. Legacy infrastructure temporarily serves
unmigrated paths. The [architecture](ARCHITECTURE.md#startup-and-task-ownership)
records the implemented delivery and gesture behavior. The
[checkpoint record](PROJECT_STATUS.md#ar-07263234-event-scheduler-checkpoint)
holds the reported verification, final resource baseline and open observations.
Backend comparison and native verification remain in their assigned phases.

Keep each stage buildable, temporary coexistence only without duplicate delivery or competing authorization for migrated paths; remove superseded components promptly. No unrelated changes. Verification gates: V01 ownership peaks and protected capacity (PM/integration); V02 queue/correlation layout (26.2.6–8); V03 actual subscriber inventory (26.2.7/integration); V04 response record and active execution layout (26.2.8); V05 descriptor ABI/generation/read bounds (26.2.1); V06 typed PATCH and V07 replacement peak (26.5); V08 lifecycle acknowledgement (26.7); V09 wake/poll dependencies and V10 obsolete interfaces (26.3–8); V11 benchmark budgets/durations/scoring and V12 tolerances (26.9). These are implementation verification gates, not another design review. Future implementation prompts remain subject to §9 guardrails. Reopen architecture only for concrete implementation problems.
