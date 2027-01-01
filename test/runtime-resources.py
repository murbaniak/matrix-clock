"""Measure one AR-07 runtime memory workload on a fresh Wokwi session."""

import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import getpass
import gzip
import http.client
import json
import os
from pathlib import Path
import re
from statistics import median
from threading import Event, Thread
import time


ROOT = Path(__file__).resolve().parents[1]
ASSETS = {"/": "index.html", "/web/styles.css": "styles.css", "/web/app.js": "app.js"}
API = "/api/v1/"
TAG = re.compile(r'"([0-9a-f]{32})-(\d+)"')
BLINK = ("display", "views", "time", "blinkColon")
FAULT = re.compile(r"Guru Meditation|stack overflow|watchdog.*trigger|"
                   r"allocation fail|out of memory|OutOfMemory|abort\(\)|"
                   r"\[CONFIG\].*persistence failed", re.I)


def require(condition, message):
    if not condition:
        raise AssertionFailure(message)


def value_at(config, path):
    for key in path:
        config = config[key]
    return config


def patch_for(changes):
    patch = {}
    for path, value in changes.items():
        branch = patch
        for key in path[:-1]:
            branch = branch.setdefault(key, {})
        branch[path[-1]] = value
    return patch


class AssertionFailure(RuntimeError):
    pass


class Inconclusive(RuntimeError):
    pass


# Parse only known telemetry. Never write raw serial lines or server payloads.
STARTUP_HEAP = re.compile(
    r"\[HEAP-START\] us=(\d+) ([\w.]+) rest=(\d+)/(\d+)/(\d+) internal=(\d+)/(\d+)/(\d+)"
)
HTTP_HEAP = re.compile(
    r"\[HEAP-HTTP\] us=(\d+) dispatch=(\d+) route=([\w-]+) phase=([\w-]+) "
    r"active=([\w-]+) free=(\d+) min=(\d+) largest=(\d+)"
)
OP_HEAP = re.compile(
    r"\[OP-HEAP\] operation=(config\.patch|config\.save|location\.resolve|weather\.fetch) "
    r"result=(\w+) durationUs=(\d+) freeBefore=(\d+) minimumDuring=(-?\d+) freeAfter=(\d+) "
    r"largestBefore=(\d+) largestAfter=(\d+) peakConsumption=-?\d+ retainedBytes=-?\d+ "
    r"start=(ok|failed)\(-?\d+\) stop=(ok|failed|skipped)\(-?\d+\)"
)
ABI_LAYOUT = re.compile(r"\[AR-07\.26\.1\.A\] ([\w :]+) sizeof=(\d+) alignof=(\d+) bytes \([^)]*\)")
OPERATIONS = API + "config/operations/"
OPERATION_ID = re.compile(r"[0-9a-f]{32}-[1-9][0-9]{0,19}")
DISPLAY_COMMAND = API + "display/navigation"
POLL_ROUTES = tuple(API + route for route in ("system", "sensors", "display", "config"))
DEFAULT_ITERATIONS = dict(zip((f"A02-{n:02}" for n in range(1, 10)), (1, 8, 1, 8, 20, 10, 1, 30, 10)))
DISPLAY_COMPARISONS = ("A02-05A", "A02-05B", "A02-05C")
DEFAULT_ITERATIONS.update(dict.fromkeys(DISPLAY_COMPARISONS, 10))
DEFAULT_ITERATIONS["A02-08.1"] = DEFAULT_ITERATIONS["A02-08"]
DISPLAY_RECOVERY_SECONDS = (10, 30, 60, 120)
HTTP_TRACE_LIMIT = 32


def serial_record(line, at, operation_trace):
    if match := ABI_LAYOUT.fullmatch(line):
        name, size, alignment = match.groups()
        return dict(source="abi-uart", at=at, name=name, sizeBytes=int(size), alignmentBytes=int(alignment))
    if match := re.fullmatch(r"\[AR-07\.26\.1\.A\] Resident bytes=(\d+) \([^)]*\)", line):
        return dict(source="abi-uart", at=at, residentBytes=int(match[1]))
    if match := STARTUP_HEAP.fullmatch(line):
        us, stage, free, low, largest, internal, internal_low, internal_largest = match.groups()
        return dict(source="startup-uart", at=at, deviceUs=int(us), stage=stage,
                    freeHeapBytes=int(free), minimumFreeHeapBytes=int(low),
                    largestFreeBlockBytes=int(largest), internalFreeBytes=int(internal),
                    internalMinimumBytes=int(internal_low), internalLargestBytes=int(internal_largest),
                    minimumScope="monitor-may-be-active" if operation_trace else "boot-wide")
    if match := HTTP_HEAP.fullmatch(line):
        us, dispatch, route, phase, active, free, low, largest = match.groups()
        return dict(source="http-uart", at=at, deviceUs=int(us), dispatch=int(dispatch),
                    route=route, phase=phase, active=active, freeHeapBytes=int(free),
                    minimumFreeHeapBytes=int(low), largestFreeBlockBytes=int(largest),
                    minimumScope="monitor-may-be-active" if operation_trace else "boot-wide")
    if match := OP_HEAP.fullmatch(line):
        operation, result, duration, before, low, after, largest_before, largest_after, start, stop = match.groups()
        return dict(source="operation-uart", at=at, operation=operation, result=result,
                    durationUs=int(duration), freeBeforeBytes=int(before), freeAfterBytes=int(after),
                    minimumScope="operation-local", minimumFreeHeapBytes=int(low) if start == stop == "ok" else None,
                    largestBeforeBytes=int(largest_before), largestAfterBytes=int(largest_after),
                    monitorStart=start, monitorStop=stop)
    markers = {
        "[HEAP-START] reset_reason=": "reset",
        "[APP] Initialization complete": "initialized",
        "[WEATHER] First observation:": "weather-valid",
        "[LOCATION] Resolved location persisted": "location-persisted",
    }
    for prefix, stage in markers.items():
        if line.startswith(prefix):
            return dict(source="uart-marker", at=at, stage=stage)
    if FAULT.search(line):
        return dict(source="uart-marker", at=at, stage="firmware-fault")
    return None


class SerialEvidence:
    """Collect allowlisted metrics over the existing Wokwi RFC2217 forward."""

    def __init__(self, port, output, operation_trace):
        import serial

        self.records = []
        self.error = False
        self.stop = Event()
        deadline = time.monotonic() + 90
        while True:
            try:
                self.port = serial.serial_for_url(f"rfc2217://127.0.0.1:{port}",
                                                  baudrate=115200, timeout=0.25)
                break
            except serial.SerialException:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.5)
        self.thread = Thread(target=self.read, args=(output, operation_trace), daemon=True)
        self.thread.start()

    def read(self, output, operation_trace):
        try:
            with output.open("w", encoding="utf-8") as log:
                pending = b""
                while not self.stop.is_set():
                    pending += self.port.read(256)
                    lines = pending.split(b"\n")
                    pending = lines.pop()[-4096:]
                    for raw in lines:
                        record = serial_record(raw.decode(errors="replace").strip(),
                                               time.monotonic(), operation_trace)
                        if record is not None:
                            self.records.append(record)
                            log.write(json.dumps(record) + "\n")
                            log.flush()
        except Exception:
            self.error = True

    def close(self):
        self.stop.set()
        self.thread.join(timeout=2)
        self.port.close()


class Workload:
    def __init__(self, args, password, directory):
        self.args = args
        self.auth = "Basic " + base64.b64encode(("admin:" + password).encode("ascii")).decode("ascii")
        self.started = time.monotonic()
        self.serial = SerialEvidence(args.serial_port, directory / "serial.jsonl", args.operation_trace)
        self.phase = "workload"
        self.requests = []
        self.samples = []
        self.original = None
        self.touched = {}
        self.pending = None
        self.admission_uncertain = False
        self.original_display = None
        self.display_dirty = False
        self.restore_results = {}
        self.overlap = {"observed": False}

    def request(self, route, method="GET", payload=None, tag=None, allow_deferral=False, timeout=None):
        start = time.monotonic()
        label = OPERATIONS + "{id}" if route.startswith(OPERATIONS) else route
        record = dict(phase=self.phase, method=method, route=label, start=start,
                      outcome="unexpected-failure")
        headers = {"Authorization": self.auth, "Connection": "close", "Accept-Encoding": "gzip"}
        if payload is not None:
            headers["Content-Type"] = "application/merge-patch+json" if method == "PATCH" else "application/json"
        if tag is not None:
            headers["If-Match"] = tag
        connection = http.client.HTTPConnection(
            "127.0.0.1", self.args.port, timeout=self.args.http_timeout if timeout is None else timeout)
        try:
            connection.request(method, route, json.dumps(payload) if payload is not None else None, headers)
            response = connection.getresponse()
            record["status"] = response.status
            body = response.read()
            record["bodyBytes"] = len(body)
            metadata = {key.lower(): value for key, value in response.getheaders()}
            if response.status == 503:
                deferred = route in ASSETS and metadata.get("retry-after") == "1"
                if route not in ASSETS:
                    try:
                        deferred = json.loads(body).get("error", {}).get("code") == "scheduler_busy"
                    except (ValueError, AttributeError):
                        pass
                if deferred:
                    record["outcome"] = "scheduler-deferral"
                    if allow_deferral:
                        return None
                    raise Inconclusive("A required HTTP observation was deferred")
            require(response.status == (202 if method == "PATCH" else 200),
                    f"{method} {label}: unexpected HTTP status {response.status}")
            if route in ASSETS:
                require(metadata.get("content-encoding") == "gzip", "Asset did not use gzip")
                require(gzip.decompress(body) == (ROOT / "web" / ASSETS[route]).read_bytes(),
                        "Asset bytes differ from local source")
                data = None
            else:
                data = json.loads(body)
                require(isinstance(data, dict), "Expected a JSON object")
            record["outcome"] = "success"
            return data, metadata
        except TimeoutError:
            record["outcome"] = "timeout"
            raise
        finally:
            connection.close()
            record["end"] = time.monotonic()
            record["durationMs"] = round((record["end"] - start) * 1000, 3)
            self.requests.append(record)

    def pause(self, started, seconds):
        time.sleep(max(0, started + seconds - time.monotonic()))

    def await_uart(self, predicate, detail, deadline=None):
        if deadline is None:
            deadline = time.monotonic() + self.args.wait_timeout
        while time.monotonic() < deadline and not self.serial.error:
            if predicate(self.serial.records):
                return
            time.sleep(0.1)
        raise Inconclusive(detail)

    def await_boot(self):
        self.await_uart(lambda rows: any(row.get("stage") == "httpd.routes.ready" for row in rows),
                        "Listener startup checkpoint not captured")
        if not any(row.get("stage") == "setup.entry" for row in self.serial.records):
            raise Inconclusive("Capture must start before setup")

    def sample(self, label, allow_deferral=False):
        reply = self.request(API + "diagnostics", allow_deferral=allow_deferral)
        if reply is None:
            return
        data, _ = reply
        self.record_diagnostics(label, data)

    def record_diagnostics(self, label, data):
        sample = {key: data[key] for key in (
            "freeHeapBytes", "minimumFreeHeapBytes", "largestFreeBlockBytes", "taskStackHeadroomBytes")}
        sample.update(source="diagnostics-rest", label=label, at=time.monotonic(),
                      minimumScope="monitor-may-be-active" if self.args.operation_trace else "boot-wide")
        if self.phase == "readiness":
            sample["phase"] = self.phase
        self.samples.append(sample)

    @staticmethod
    def config_state(reply):
        data, headers = reply
        tag = headers.get("etag", "")
        require(TAG.fullmatch(tag) and type(data.get("schemaVersion")) is int,
                "Configuration schema or strong ETag is missing")
        persistence = headers.get("x-config-persistence")
        require(persistence in ("pending", "saved"), "Configuration persistence unavailable")
        return data, tag, persistence

    def config(self):
        deadline = time.monotonic() + self.args.wait_timeout
        while time.monotonic() < deadline:
            reply = self.request(API + "config", allow_deferral=True)
            if reply is not None:
                return self.config_state(reply)
            time.sleep(self.args.status_interval)
        raise Inconclusive("Configuration read remained deferred")

    def wait_saved(self, expected_tag=None):
        deadline = time.monotonic() + self.args.wait_timeout
        while time.monotonic() < deadline:
            state = self.config()
            require(expected_tag is None or state[1] == expected_tag, "Configuration changed before persistence")
            if state[2] == "saved":
                return state
            time.sleep(self.args.status_interval)
        raise AssertionFailure("Configuration did not report saved")

    def terminal(self):
        deadline = time.monotonic() + self.args.wait_timeout
        while time.monotonic() < deadline:
            data, metadata = self.request(OPERATIONS + self.pending)
            require(data.get("operationId") == self.pending, "Unexpected operation identity")
            state = data.get("status")
            if state in ("applied", "rejected"):
                self.pending = None
                return state, metadata.get("etag")
            require(state in ("queued", "executing"), "Unexpected operation state")
            time.sleep(self.args.status_interval)
        raise TimeoutError("PATCH did not reach a terminal state")

    def apply(self, changes, current):
        self.admission_uncertain = True
        data, _ = self.request(API + "config", "PATCH", patch_for(changes), current[1])
        operation = data.get("operationId", "")
        require(isinstance(operation, str) and OPERATION_ID.fullmatch(operation)
                and data.get("status") == "queued", "Invalid PATCH admission")
        self.pending = operation
        self.admission_uncertain = False
        state, tag = self.terminal()
        boot, revision = TAG.fullmatch(current[1]).groups()
        require(state == "applied" and tag == f'"{boot}-{int(revision) + 1}"',
                "PATCH did not apply exactly one revision")
        saved = self.wait_saved(tag)
        require(all(value_at(saved[0], path) == value for path, value in changes.items()),
                "Saved configuration did not match the requested change")
        return saved

    def restore_config(self):
        if self.pending:
            if TAG.fullmatch(self.config()[1])[1] == self.pending.split("-", 1)[0]:
                self.terminal()
            else:
                self.pending = None
        if self.admission_uncertain:
            # A lost admission response can leave a queued mutation. Allow it to
            # settle before reading the authoritative state. Never replay it.
            time.sleep(self.args.wait_timeout)
        current = self.wait_saved()
        changes = {}
        for path, allowed in self.touched.items():
            observed, original = value_at(current[0], path), value_at(self.original, path)
            require(observed in allowed, "Configuration changed outside the workload")
            if observed != original:
                changes[path] = original
        restored = self.apply(changes, current) if changes else current
        require(all(value_at(restored[0], path) == value_at(self.original, path) for path in self.touched),
                "Original workload settings were not restored")

    def display_state(self):
        data, _ = self.request(API + "display")
        require(type(data.get("enabled")) is bool, "Display response lacks enabled state")
        return data

    def set_display(self, enabled):
        data, _ = self.request(DISPLAY_COMMAND, "POST", {"enabled": enabled})
        require(data.get("enabled") is enabled and self.display_state()["enabled"] is enabled,
                "Display command and readback disagree")

    def cleanup(self):
        self.phase = "restore"
        actions = []
        if self.touched:
            actions.append(("configuration", self.restore_config))
        if self.display_dirty:
            actions.append(("display", lambda: self.set_display(self.original_display)))
        for name, action in actions:
            try:
                action()
                self.restore_results[name] = "PASS"
            except Exception:
                self.restore_results[name] = "FAIL"

    def rounds(self, action):
        for index in range(self.args.iterations):
            start = time.monotonic()
            action(index)
            if index + 1 < self.args.iterations:
                self.pause(start, self.args.interval)

    def cold_boot(self):
        self.await_uart(lambda rows: any(row.get("stage") == "initialized" for row in rows),
                        "Initialization completion was not captured")
        time.sleep(self.args.recovery)
        require(not any(row["source"] == "http-uart" for row in self.serial.records),
                "HTTP traffic was observed during cold boot")

    def control(self):
        self.rounds(lambda index: self.sample(f"control-{index + 1}", allow_deferral=True))
        if not self.samples:
            raise Inconclusive("No diagnostics sample was admitted")

    def burst(self):
        def batch(_):
            with ThreadPoolExecutor(max_workers=2) as pool:
                assets = pool.submit(self.read_routes, ASSETS)
                reads = pool.submit(self.read_routes, POLL_ROUTES)
                assets.result()
                reads.result()
        self.rounds(batch)
        self.require_routes((*ASSETS, *POLL_ROUTES))

    def read_routes(self, routes):
        for route in routes:
            self.request(route, allow_deferral=True)

    def require_routes(self, routes):
        admitted = {row["route"] for row in self.requests if row["outcome"] == "success"}
        if not set(routes) <= admitted:
            raise Inconclusive("Some workload routes were never admitted")

    def poll(self):
        time.sleep(self.args.settle)
        self.rounds(lambda _: self.read_routes(POLL_ROUTES))
        self.require_routes(POLL_ROUTES)

    def await_display_ready(self):
        self.phase = "readiness"
        time.sleep(self.args.settle)
        deadline = time.monotonic() + self.args.wait_timeout
        observed = None
        last_probe = "no response"
        while (remaining := deadline - time.monotonic()) > 0:
            try:
                reply = self.request(API + "display", allow_deferral=True,
                                     timeout=min(self.args.http_timeout, remaining))
            except TimeoutError:
                last_probe = "timeout"
            else:
                last_probe = "scheduler deferral"
                if reply is not None:
                    last_probe = "display state received"
                    state, _ = reply
                    mode = state.get("mode")
                    enabled = state.get("enabled")
                    test_active = state.get("testActive", False)
                    observed = {
                        "mode": mode if mode in ("sequence", "manual", "modal") else "missing or unknown",
                        "enabled": enabled if type(enabled) is bool else "missing or invalid",
                        "testActive": (test_active if type(test_active) is bool else "invalid")
                        if "testActive" in state else "absent",
                    }
                    if mode in ("sequence", "manual") and type(enabled) is bool and test_active is False:
                        self.original_display = enabled
                        break
            time.sleep(max(0, min(self.args.status_interval, deadline - time.monotonic())))
        else:
            raise Inconclusive(f"Display readiness timed out. Last probe: {last_probe}. "
                               f"Last observed state: {json.dumps(observed)}")

        self.phase = "workload"

    def display(self):
        self.await_display_ready()
        self.display_dirty = True
        self.rounds(lambda index: self.set_display(
            not self.original_display if index % 2 == 0 else self.original_display))

    def display_comparison(self):
        self.await_display_ready()
        scenario = self.args.scenario
        self.phase = "baseline"
        self.sample("before-workload")
        self.samples[-1]["phase"] = self.phase
        self.phase = "workload"
        expected = self.original_display

        def cycle(index):
            nonlocal expected
            if scenario == "A02-05C":
                expected = not expected
            if scenario == "A02-05A":
                require(self.display_state()["enabled"] is expected, "First display GET disagrees")
                require(self.display_state()["enabled"] is expected, "Second display GET disagrees")
            else:
                self.display_dirty = True
                self.set_display(expected)

        self.rounds(cycle)
        self.phase = "restore"
        if expected != self.original_display:
            self.set_display(self.original_display)
        else:
            require(self.display_state()["enabled"] is self.original_display,
                    "Original display state was not preserved")
        self.display_dirty = False
        self.restore_results["display"] = "PASS"
        self.sample("after-restoration")
        self.samples[-1]["phase"] = self.phase

        self.phase = "recovery"
        previous = 0
        for seconds in DISPLAY_RECOVERY_SECONDS:
            time.sleep(seconds - previous)
            self.sample(f"idle-{seconds}s")
            self.samples[-1].update(phase=self.phase, cumulativeIdleSeconds=seconds)
            previous = seconds

    def await_transaction_baseline(self):
        self.phase = "readiness"
        time.sleep(self.args.settle)
        deadline = time.monotonic() + self.args.wait_timeout
        # Weather's first accepted observation is downstream of durable
        # resolution. An already-resolved fixture may not save location at boot.
        self.await_uart(lambda rows: any(row.get("stage") == "weather-valid" for row in rows),
                        "Startup weather observation not captured; durable location readiness unconfirmed",
                        deadline=deadline)

        previous_tag = None
        reason = "No startup diagnostics response"
        while (remaining := deadline - time.monotonic()) > 0:
            try:
                reply = self.request(API + "diagnostics", allow_deferral=True,
                                     timeout=min(self.args.http_timeout, remaining))
                reason = "Startup diagnostics deferred by scheduler"
                if reply is not None:
                    data, _ = reply
                    self.record_diagnostics("startup-readiness", data)
                    location = data["locationResolution"]
                    persistence = data["configurationPersistence"]
                    weather = data["weather"]
                    if location.get("resolved") is not True or location.get("status") != "resolved":
                        reason = "Startup location resolution is incomplete"
                    elif persistence.get("status") != "saved" or persistence.get("savePending") is not False:
                        reason = "Startup configuration persistence is incomplete"
                    elif weather.get("status") != "valid" or not weather.get("successfulRetrievals", 0):
                        reason = "Initial weather observation is not valid"
                    elif (remaining := deadline - time.monotonic()) > 0:
                        reply = self.request(API + "config", allow_deferral=True,
                                             timeout=min(self.args.http_timeout, remaining))
                        reason = "Configuration baseline read deferred by scheduler"
                        if reply is not None:
                            current = self.config_state(reply)
                            if current[2] == "saved":
                                if current[1] == previous_tag and time.monotonic() <= deadline:
                                    self.phase = "workload"
                                    return current
                                previous_tag = current[1]
                                reason = "Waiting for two consecutive saved reads with the same revision"
                                time.sleep(max(0, min(self.args.status_interval, deadline - time.monotonic())))
                                continue
                            reason = "Configuration snapshot still pending persistence"
            except TimeoutError:
                reason = "Startup readiness probe timed out"
            previous_tag = None
            time.sleep(max(0, min(self.args.status_interval, deadline - time.monotonic())))
        raise Inconclusive(f"Startup readiness timed out: {reason}")

    def transactions(self, current=None):
        if current is None:
            current = self.await_transaction_baseline()
        self.original = current[0]
        original = value_at(self.original, BLINK)
        require(type(original) is bool, "Fixture lacks a writable blink setting")
        self.touched[BLINK] = {original, not original}

        def transaction(index):
            nonlocal current
            current = self.apply({BLINK: not original if index % 2 == 0 else original}, current)

        self.rounds(transaction)

    def recovery(self):
        current = self.await_transaction_baseline()
        self.sample("before-transactions")
        self.transactions(current)
        self.sample("after-transactions")
        self.cleanup()
        require(self.restore_results.get("configuration") == "PASS", "Configuration restoration failed")
        self.touched.clear()
        self.phase = "workload"
        time.sleep(self.args.recovery)
        self.sample("after-recovery")

    def weather_only(self):
        def completed(rows):
            if self.args.operation_trace:
                return sum(row.get("operation") == "weather.fetch" and row.get("result") == "success"
                           for row in rows) >= self.args.iterations
            return self.args.iterations == 1 and any(row.get("stage") == "weather-valid" for row in rows)
        self.await_uart(completed, "Requested successful weather fetches were not observed")
        time.sleep(self.args.recovery)

    def targeted_weather_overlap(self):
        self.await_uart(
            lambda rows: any(row.get("stage") == "weather.first.before" for row in rows),
            "First weather retrieval start marker was not captured; no HTTP workload sent",
        )
        self.combined()

    def combined(self):
        routes = ("/", *POLL_ROUTES)
        self.rounds(lambda _: self.read_routes(routes))
        # This workload sends requests serially from a fresh boot, so the
        # firmware dispatch number identifies the matching client request.
        overlapping = []
        for row in self.serial.records:
            if row["source"] != "http-uart" or row["phase"] != "entry" or row["active"] != "weather":
                continue
            index = row["dispatch"] - 1
            if 0 <= index < len(self.requests):
                request = self.requests[index]
                expected = "asset" if request["route"] in ASSETS else request["route"].removeprefix(API)
                if row["route"] == expected and request["start"] <= row["at"] <= request["end"] + 0.5:
                    overlapping.append(row["dispatch"])
        self.overlap = {
            "observed": bool(overlapping),
            "dispatches": overlapping,
            "source": "HTTP dispatch entry with active weather lease",
        }
        if not self.overlap["observed"]:
            raise Inconclusive("No HTTP dispatch observed during a weather retrieval lease")
        self.await_uart(lambda rows: any(row.get("stage") == "weather-valid" or
                                         (row.get("operation") == "weather.fetch" and
                                          row.get("result") == "success") for row in rows),
                        "No successful weather retrieval was observed")
        self.require_routes(routes)


def display_comparison_report(requests, samples, serial, scenario, cycles):
    entries = {row["dispatch"]: row for row in serial
               if row["source"] == "http-uart" and row["phase"] == "entry"}
    workload = [(dispatch, request) for dispatch, request in enumerate(requests, 1)
                if request["phase"] == "workload"]
    cycle_samples = []
    # Requests are serialized with one connection per request. Readiness and
    # baseline requests also advance the firmware's dispatch counter.
    for cycle, (dispatch, request) in enumerate(workload[::2], 1):
        entry = entries.get(dispatch)
        route = "display" if scenario == "A02-05A" else "non-get"
        if (entry is not None and entry["route"] == route
                and request["start"] <= entry["at"] <= request["end"] + 0.5):
            cycle_samples.append({"cycle": cycle, **entry})
    reduction = None
    if len(cycle_samples) >= 2:
        first, last = cycle_samples[0], cycle_samples[-1]
        reduction = (first["freeHeapBytes"] - last["freeHeapBytes"]) / (last["cycle"] - first["cycle"])
    baseline = next((sample for sample in samples if sample["label"] == "before-workload"), None)
    restored = next((sample for sample in samples if sample["label"] == "after-restoration"), None)
    recovery = []
    for sample in samples:
        if sample.get("phase") != "recovery":
            continue
        free = sample["freeHeapBytes"]
        recovery.append({
            **sample,
            "recoveredBytes": free - restored["freeHeapBytes"],
            "residualReductionBytes": baseline["freeHeapBytes"] - free,
        })
    return {
        "traceDispatchLimit": HTTP_TRACE_LIMIT,
        "cyclesRequested": cycles,
        "cyclesWithEntrySamples": len(cycle_samples),
        "cyclesWithoutEntrySamples": [number for number in range(1, cycles + 1)
                                      if not any(sample["cycle"] == number for sample in cycle_samples)],
        "cycleEntrySamples": cycle_samples,
        "heapReductionBytesPerCycle": reduction,
        "baseline": baseline,
        "afterRestoration": restored,
        "recovery": recovery,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", choices=DEFAULT_ITERATIONS, required=True)
    parser.add_argument("--build-id", required=True, help="Build label or commit with a dirty-build suffix")
    parser.add_argument("--operation-trace", action="store_true", help="Firmware was built with operation heap tracing")
    parser.add_argument("--port", type=int, default=8180)
    parser.add_argument("--serial-port", type=int, required=True, help="Existing Wokwi RFC2217 forward")
    parser.add_argument("--iterations", type=int)
    parser.add_argument("--interval", type=float, default=2)
    parser.add_argument("--recovery", type=float, default=30)
    parser.add_argument("--settle", type=float, default=30,
                        help="Idle seconds before polling, display, or configuration readiness checks")
    parser.add_argument("--status-interval", type=float, default=0.5)
    parser.add_argument("--wait-timeout", type=float, default=150)
    parser.add_argument("--http-timeout", type=float, default=10)
    parser.add_argument("--output", type=Path, default=ROOT / ".pio" / "ar07261-memory")
    args = parser.parse_args()
    if args.iterations is None:
        args.iterations = DEFAULT_ITERATIONS[args.scenario]
    if (args.iterations < 1 or not all(0 <= value < float("inf") for value in
                                      (args.interval, args.recovery, args.settle))
            or not all(0 < value < float("inf") for value in
                       (args.status_interval, args.wait_timeout, args.http_timeout))):
        parser.error("Invalid iteration count or timing")
    if args.scenario == "A02-01" and args.iterations != 1:
        parser.error("Cold boot measures one boot per invocation")
    if args.scenario == "A02-07" and args.iterations > 1 and not args.operation_trace:
        parser.error("Multiple weather fetches require --operation-trace")
    directory = args.output / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    directory.mkdir(parents=True)
    print(f"Evidence directory: {directory}", flush=True)

    no_http = args.scenario in ("A02-01", "A02-07")
    run = None
    status, detail = "FAIL", "Runner initialization failed"
    try:
        password = "" if no_http else (os.environ.get("MATRIX_CLOCK_ADMIN_PASSWORD")
                                      or getpass.getpass("Wokwi admin password: "))
        run = Workload(args, password, directory)
        print("UART connected. Start or reset the disposable Wokwi instance now.", flush=True)
        run.await_boot()
        actions = (run.cold_boot, run.control, run.burst, run.poll, run.display, run.transactions,
                   run.weather_only, run.combined, run.recovery)
        if args.scenario in DISPLAY_COMPARISONS:
            run.display_comparison()
        elif args.scenario == "A02-08.1":
            run.targeted_weather_overlap()
        else:
            actions[int(args.scenario[-2:]) - 1]()
        status, detail = "PASS", None
    except Inconclusive as error:
        status, detail = "INCONCLUSIVE", str(error)
    except (Exception, KeyboardInterrupt) as error:
        # Only our assertion text is safe to report. Transport/parser exceptions can contain payloads.
        detail = str(error) if type(error) is AssertionFailure else type(error).__name__
    finally:
        if run:
            run.cleanup()
            run.serial.close()
            markers = [row.get("stage") for row in run.serial.records]
            if (run.serial.error or "firmware-fault" in markers or markers.count("setup.entry") > 1
                    or markers.count("reset") > 1 or "FAIL" in run.restore_results.values()
                    or (no_http and any(row["source"] == "http-uart" for row in run.serial.records))):
                status, detail = "FAIL", "Serial fault, unexpected traffic or restart, or restoration failure"
        requests = sorted(run.requests, key=lambda row: row["start"]) if run else []
        workload_requests = [row for row in requests if row["phase"] == "workload"]
        counts = {outcome: sum(row["outcome"] == outcome for row in workload_requests) for outcome in
                  ("success", "scheduler-deferral", "unexpected-failure", "timeout")}
        durations = [row["durationMs"] for row in workload_requests if row["outcome"] == "success"]
        report = {
            "formatVersion": 1, "scenario": args.scenario, "status": status, "detail": detail,
            "build": {"id": args.build_id, "environment": "esp32dev_wokwi",
                      "flags": {"MATRIX_AR07261_MEMORY": True, "MATRIX_STARTUP_HEAP_TRACE": True,
                                "MATRIX_HTTP_HEAP_TRACE": True, "MATRIX_OPERATION_HEAP_TRACE": args.operation_trace}},
            "parameters": {key: getattr(args, key) for key in
                           ("iterations", "interval", "recovery", "settle", "status_interval",
                            "wait_timeout", "http_timeout")},
            "http": {"counts": counts, "successfulLatencyMs": (
                {"min": min(durations), "median": median(durations), "max": max(durations)} if durations else None),
                     "requests": requests},
            "samples": run.samples if run else [],
            "serial": run.serial.records if run else [],
            "weatherOverlap": run.overlap if run else {"observed": False},
            "restoration": run.restore_results if run else {},
        }
        if args.scenario in DISPLAY_COMPARISONS:
            report["displayComparison"] = display_comparison_report(
                requests, report["samples"], report["serial"], args.scenario, args.iterations)
        (directory / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"{args.scenario} {status} | {directory / 'results.json'}")
    return {"PASS": 0, "FAIL": 1, "INCONCLUSIVE": 2}[status]


if __name__ == "__main__":
    raise SystemExit(main())

