"""Observe notification regressions on an already-running Wokwi Basic instance."""

import argparse
import base64
from datetime import datetime, timezone
import getpass
import gzip
import http.client
import io
import json
import math
import os
from pathlib import Path
import re
import signal
from threading import Event, Thread
import time


API = "/api/v1/"
OPERATIONS = API + "config/operations/"
TAG = re.compile(r'"([0-9a-f]{32})-([0-9]{1,10})"')
OPERATION = re.compile(r"[0-9a-f]{32}-[1-9][0-9]{0,19}")
SCENARIOS = ("TS-11", "TS-12", "TS-13", "TS-14", "TS-15")
SENSORS = {
    "ambientLight": ("lux",),
    "indoorTemperature": ("celsius",),
    "presence": ("moving", "stationary"),
    "weather": ("celsius", "humidityPercent", "pressureHpa"),
}
HEAP = ("freeHeapBytes", "minimumFreeHeapBytes", "largestFreeBlockBytes")
FPS = ("targetFps", "renderingFps", "transmissionFps", "measurementIntervalMs", "sampleAgeMs",
       "acceptedTransmissions", "completedTransmissions", "transmissionFailures", "transmissionTimeouts")
STACKS = ("display", "weather", "http")
PERSISTENCE = ("saveAttempts", "successfulSaves", "failedSaves", "lastSaveDurationMs")
STATUSES = ("valid", "stale", "unavailable", "invalid", "disabled")
BODY_LIMIT = 256 * 1024
FAULT = re.compile(r"Guru Meditation|stack overflow|watchdog.*trigger|abort\(\)|"
                   r"allocation fail|out of memory|OutOfMemory|\[EventScheduler\] fatal invariant", re.I)
LIGHT = re.compile(r"\[LIGHT\] available=([01]) valid=([01]) good=(\d+) failed=(\d+) retries=(\d+)"
                   r"(?: lux=(-?\d+\.\d+) age=(\d+) ms)?")
DISPLAY = re.compile(r"\[DISPLAY\] FPS: (\d+\.\d+), rendered: (\d+), transmitted: (\d+),"
                     r" stack free: (\d+) bytes")
BUTTON = re.compile(r"\[BUTTON\] (SELECT|PLUS|MINUS|SET|AUX) "
                    r"(Pressed|ShortPress|LongPress|Repeat|DoublePress)( \(dropped\))?")


class Failure(RuntimeError):
    pass


class Inconclusive(RuntimeError):
    pass


def require(condition, message):
    if not condition:
        raise Failure(message)


def number(value):
    if type(value) is int or (type(value) is float and math.isfinite(value)):
        return value
    return None


def metrics(data, keys):
    return {key: number(data.get(key)) for key in keys}


def serial_record(line):
    if line in ("Matrix Clock starting...", "[APP] Initialization complete"):
        return {"kind": "restart", "marker": "boot-banner" if line.startswith("Matrix") else "initialized"}
    if FAULT.search(line):
        return {"kind": "firmware-fault"}
    if match := re.fullmatch(r"\[DATETIME\] Event publication failed: (\d+)", line):
        return {"kind": "publication-failure", "source": "date-time", "code": int(match[1])}
    if match := BUTTON.fullmatch(line):
        return {"kind": "publication-failure" if match[3] else "button-admission",
                "source": "button", "button": match[1], "action": match[2]}
    if match := re.fullmatch(r"\[EventScheduler\] (delivery payload acquisition|payload release|"
                             r"response rollback|response payload publication|response reservation unavailable|"
                             r"response construction state) failed \((\d+)\)", line):
        return {"kind": "scheduler-failure", "operation": match[1], "code": int(match[2])}
    if match := LIGHT.fullmatch(line):
        return {"kind": "light-acquisition", "available": match[1] == "1", "valid": match[2] == "1",
                "good": int(match[3]), "failed": int(match[4]), "retries": int(match[5]),
                "lux": float(match[6]) if match[6] is not None else None,
                "ageMs": int(match[7]) if match[7] is not None else None}
    if match := DISPLAY.fullmatch(line):
        return {"kind": "display-window", "renderingFps": float(match[1]), "rendered": int(match[2]),
                "transmitted": int(match[3]), "stackHeadroomBytes": int(match[4])}
    if match := re.fullmatch(r"\[INDOOR\] (First valid|Recovered|Sample): (-?\d+\.\d+) C", line):
        return {"kind": "indoor-acquisition", "stage": match[1], "celsius": float(match[2])}
    if match := re.fullmatch(r"\[PRESENCE\] [A-Za-z -]+ valid=([01]) available=([01]) "
                             r"moving=([01]) stationary=([01]) timestamp=(\d+) ms", line):
        return {"kind": "presence-acquisition", "valid": match[1] == "1", "available": match[2] == "1",
                "moving": match[3] == "1", "stationary": match[4] == "1", "deviceMs": int(match[5])}
    markers = {
        "[SETTINGS] Configuration saved": "settings-saved",
        "[SETTINGS] Save failed, retry scheduled": "settings-save-failed",
        "[LOCATION] Resolved location persisted": "location-saved",
        "[LOCATION] Save failed, retry scheduled": "location-save-failed",
        "[PRESENCE-DISPLAY] presentation resumed": "presentation-resumed",
        "[PRESENCE-DISPLAY] presentation suspended": "presentation-suspended",
    }
    if line in markers:
        return {"kind": markers[line]}
    if line.startswith("[WEATHER] First observation:"):
        return {"kind": "first-weather-observation"}
    return None


class SerialEvidence:
    def __init__(self, port, clock):
        self.clock = clock
        self.endpoint = f"rfc2217://127.0.0.1:{port}"
        self.records = []
        self.stop = Event()
        self.error = None
        self.connected = Event()
        self.thread = Thread(target=self.read, daemon=True)

    def read(self):
        try:
            import serial

            # The RFC2217 socket also bounds connect time independently of read timeout.
            with serial.serial_for_url(self.endpoint, baudrate=115200, timeout=0.25) as port:
                self.connected.set()
                pending = bytearray()
                discard = False
                while not self.stop.is_set():
                    for byte in port.read(256):
                        if byte == 10:
                            if not discard:
                                row = serial_record(pending.decode("ascii", errors="replace").strip())
                                if row is not None:
                                    self.records.append(dict(row, atMs=self.clock()))
                            pending.clear()
                            discard = False
                        elif not discard:
                            if len(pending) == 1024:
                                pending.clear()
                                discard = True
                            else:
                                pending.append(byte)
        except Exception as error:
            self.error = type(error).__name__
            self.connected.set()


class Regression:
    def __init__(self, args, password):
        self.args = args
        self.auth = "Basic " + base64.b64encode(("admin:" + password).encode("utf-8")).decode("ascii")
        self.start = time.monotonic()
        self.uart = SerialEvidence(args.serial_port, self.clock)
        self.requests = []
        self.events = []
        self.samples = []
        self.sensor_samples = []
        self.assertions = []
        self.phase = "readiness"
        self.boot = None
        self.uptime = None
        self.restarted = False
        self.original = None
        self.touched = False
        self.pending = None
        self.uncertain_until = None
        self.restoration = "NOT_REQUIRED"

    def clock(self):
        return round((time.monotonic() - self.start) * 1000, 3)

    def deadline(self):
        return time.monotonic() + self.args.wait_timeout

    def pause(self, deadline, interval=None):
        delay = self.args.poll_interval if interval is None else interval
        time.sleep(max(0, min(delay, deadline - time.monotonic())))

    def event(self, kind, **fields):
        self.events.append(dict(fields, kind=kind, phase=self.phase, atMs=self.clock()))

    def assertion(self, name, observed, detail):
        self.assertions.append({"name": name, "status": "PASS" if observed else "INCONCLUSIVE",
                                "detail": detail})

    def request(self, route, deadline, *, tag=None, blink=None):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return None
        method = "GET" if blink is None else "PATCH"
        label = "config-operation" if route.startswith(OPERATIONS) else route.removeprefix(API)
        row = {"method": method, "route": label, "phase": self.phase, "startMs": self.clock()}
        headers = {"Authorization": self.auth, "Accept-Encoding": "gzip", "Connection": "close"}
        body = None
        if method == "PATCH":
            headers.update({"If-Match": tag, "Content-Type": "application/merge-patch+json"})
            body = json.dumps({"display": {"views": {"time": {"blinkColon": blink}}}})
        conn = http.client.HTTPConnection("127.0.0.1", self.args.port,
                                          timeout=min(remaining, self.args.http_timeout))
        try:
            conn.request(method, route, body, headers)
            response = conn.getresponse()
            row["status"] = response.status
            expected = 200 if method == "GET" else 202
            if response.status not in (expected, 503):
                raise Failure(f"{method} {label}: unexpected HTTP {response.status}")
            encoded = response.read(BODY_LIMIT + 1)
            require(len(encoded) <= BODY_LIMIT, "HTTP response exceeded the evidence size limit")
            encoding = response.getheader("Content-Encoding", "identity").lower()
            require(encoding in ("identity", "gzip"), "Unexpected HTTP content encoding")
            if encoding == "gzip":
                with gzip.GzipFile(fileobj=io.BytesIO(encoded)) as compressed:
                    encoded = compressed.read(BODY_LIMIT + 1)
                require(len(encoded) <= BODY_LIMIT, "Decoded HTTP response exceeded the evidence size limit")
            data = json.loads(encoded)
            require(isinstance(data, dict), "Expected an HTTP JSON object")
            if response.status == 503:
                error = data.get("error")
                code = error.get("code") if isinstance(error, dict) else None
                if code in ("scheduler_busy", "mutation_pending", "unavailable"):
                    row["outcome"] = code
                    if method == "PATCH":
                        self.uncertain_until = None
                        raise Inconclusive("PATCH admission was explicitly deferred")
                    return None
                raise Failure(f"{method} {label}: unexpected HTTP 503")
            row["outcome"] = "ok"
            return data, response.getheader("ETag"), response.getheader("X-Config-Persistence")
        except (OSError, http.client.HTTPException) as error:
            row["outcome"] = type(error).__name__
            if method == "PATCH":
                raise Inconclusive("PATCH response lost; admission is uncertain") from None
            return None
        finally:
            conn.close()
            row["endMs"] = self.clock()
            self.requests.append(row)

    def config(self, deadline):
        reply = self.request(API + "config", deadline)
        if reply is None:
            return None
        data, tag, persistence = reply
        match = TAG.fullmatch(tag or "")
        require(match and type(data.get("schemaVersion")) is int, "Configuration schema or strong ETag missing")
        if self.boot is not None and self.boot != match[1]:
            self.restarted = True
        self.boot = match[1]
        require(persistence in ("pending", "saved"), "Unexpected configuration persistence status")
        blink = data["display"]["views"]["time"]["blinkColon"]
        require(type(blink) is bool, "Configuration blinkColon is not a boolean")
        return tag, int(match[2]), persistence, blink

    def saved(self, deadline, expected=None, observe=None):
        while time.monotonic() < deadline:
            state = self.config(deadline)
            if state:
                tag, revision, persistence, _ = state
                if expected is not None:
                    require(tag == expected, "Configuration revision changed while waiting for persistence")
                self.event("configuration-persistence", revision=revision, status=persistence)
                if persistence == "saved":
                    return state
                if observe is not None:
                    observe(deadline, state)
            self.pause(deadline)
        if expected:
            raise Inconclusive("Applied revision was not observed as saved before the deadline")
        raise Inconclusive("No saved configuration baseline was available")

    def admit(self, current, value, deadline):
        require(current[2] == "saved" and current[3] != value, "PATCH requires a different saved baseline")
        self.touched = True
        self.uncertain_until = time.monotonic() + self.args.wait_timeout
        reply = self.request(API + "config", deadline, tag=current[0], blink=value)
        if reply is None:
            raise Inconclusive("PATCH was not started within its time budget")
        data, _, _ = reply
        operation = data.get("operationId")
        require(isinstance(operation, str) and OPERATION.fullmatch(operation)
                and operation.split("-", 1)[0] == TAG.fullmatch(current[0])[1]
                and data.get("status") == "queued", "Invalid PATCH admission")
        self.pending = operation
        self.uncertain_until = None
        self.event("patch-admitted", previousRevision=current[1])

    def terminal(self, deadline, observe=None):
        while time.monotonic() < deadline:
            reply = self.request(OPERATIONS + self.pending, deadline)
            if reply:
                data, tag, _ = reply
                require(data.get("operationId") == self.pending, "Unexpected PATCH operation identity")
                state = data.get("status")
                require(state in ("queued", "executing", "applied", "rejected"), "Unexpected PATCH state")
                self.event("patch-operation", status=state)
                if state in ("applied", "rejected"):
                    self.pending = None
                    if state == "applied":
                        require(tag and TAG.fullmatch(tag) and data.get("etag") == tag,
                                "Applied PATCH response lacks matching strong ETags")
                    return state, tag
            if observe is not None:
                observe(deadline)
            self.pause(deadline)
        raise Inconclusive("PATCH terminal state was not observed before the deadline")

    def transaction(self, current, value, observe_operation=None, observe_persistence=None):
        self.admit(current, value, self.deadline())
        outcome, tag = self.terminal(self.deadline(), observe_operation)
        boot = TAG.fullmatch(current[0])[1]
        require(outcome == "applied" and tag == f'"{boot}-{current[1] + 1}"',
                "PATCH did not apply exactly one configuration revision")
        saved = self.saved(self.deadline(), tag, observe_persistence)
        require(saved[3] == value, "Saved configuration does not contain the requested blinkColon value")
        return saved

    def restore(self):
        if not self.touched:
            return
        self.phase = "restore"
        if self.uncertain_until is not None:
            # A missing response may hide an admitted mutation. Never replay it.
            self.pause(self.uncertain_until, self.args.wait_timeout)
        if self.pending:
            deadline = self.deadline()
            current = None
            while time.monotonic() < deadline and current is None:
                current = self.config(deadline)
                if current is None:
                    self.pause(deadline)
            if current is None:
                raise Inconclusive("Could not establish the boot identity before restoration")
            if TAG.fullmatch(current[0])[1] == self.pending.split("-", 1)[0]:
                self.terminal(deadline)
            else:
                self.pending = None
        current = self.saved(self.deadline())
        if current[3] != self.original:
            current = self.transaction(current, self.original)
        require(current[3] == self.original, "Original blinkColon value was not restored")
        self.touched = False
        self.restoration = "PASS"

    def sensors(self, deadline):
        reply = self.request(API + "sensors", deadline)
        if reply is None:
            return None
        row = {"atMs": self.clock(), "phase": self.phase}
        for sensor, keys in SENSORS.items():
            source = reply[0].get(sensor)
            require(isinstance(source, dict), "Sensors response is missing an expected stream")
            status = source.get("status")
            require(status in STATUSES, "Sensors response has an unknown status")
            values = metrics(source, ("ageMs", *keys))
            if sensor == "presence":
                for key in keys:
                    values[key] = source.get(key) if type(source.get(key)) is bool else None
            row[sensor] = dict(values, status=status)
        self.sensor_samples.append(row)
        return row["ambientLight"]

    def diagnostics(self, deadline, label):
        reply = self.request(API + "diagnostics", deadline)
        if reply is None:
            return None
        data = reply[0]
        row = dict(metrics(data, HEAP), atMs=self.clock(), phase=self.phase, label=label,
                   taskStackHeadroomBytes=metrics(data.get("taskStackHeadroomBytes") or {}, STACKS),
                   displayPerformance=metrics(data.get("displayPerformance") or {}, FPS),
                   configurationPersistence=metrics(data.get("configurationPersistence") or {}, PERSISTENCE))
        self.samples.append(row)
        return row

    def system(self, deadline):
        reply = self.request(API + "system", deadline)
        if not reply:
            return None
        uptime = reply[0].get("uptimeMs")
        require(type(uptime) is int and uptime >= 0, "System response lacks valid uptime")
        if self.uptime is not None and uptime < self.uptime:
            self.restarted = True
        self.uptime = uptime
        self.event("system-uptime", uptimeMs=uptime)
        return uptime

    def ready(self):
        deadline = self.deadline()
        self.uart.thread.start()
        if not self.uart.connected.wait(self.args.wait_timeout) or self.uart.error:
            raise Inconclusive("RFC2217 capture unavailable; check the Wokwi forward and pyserial")
        while time.monotonic() < deadline:
            if self.system(deadline) is not None:
                self.phase = "workload"
                return
            self.pause(deadline)
        raise Inconclusive("Running Wokwi REST endpoint did not respond before the deadline")

    def prompt_light(self, repeated=False):
        if self.args.non_interactive:
            raise Inconclusive("An operator is required to manipulate the Wokwi light sensor")
        print("Keep the light sensor enabled with its fault control off. Note the initial slider position.")
        action = ("alternate illumination between two well-separated levels until the workload ends"
                  if repeated else "move illumination to a noticeably different level and hold it")
        try:
            input(f"Press Enter, then {action}. Do not change firmware settings. ")
        except EOFError:
            raise Inconclusive("Operator input was unavailable") from None
        self.event("operator-stimulus-start")

    def light_baseline(self):
        deadline = self.deadline()
        while time.monotonic() < deadline:
            sample = self.sensors(deadline)
            if sample and sample["status"] == "valid" and sample["lux"] is not None:
                return sample["lux"]
            self.pause(deadline)
        raise Inconclusive("No valid ambient-light baseline was observable")

    def light_changed(self, sample, baseline):
        return (sample is not None and sample["status"] == "valid" and sample["lux"] is not None
                and abs(sample["lux"] - baseline) >= self.args.lux_delta)

    def delivery(self):
        baseline = self.light_baseline()
        self.prompt_light()
        deadline = self.deadline()
        try:
            while time.monotonic() < deadline:
                if self.light_changed(self.sensors(deadline), baseline):
                    self.assertion("ambient-light-convergence", True, "REST lux changed after operator stimulus")
                    return
                self.pause(deadline)
            self.assertion("ambient-light-convergence", False, "No qualifying REST lux change was observed")
        finally:
            print("Return the illumination slider to its initial position.", flush=True)

    def cadence(self):
        deadline = time.monotonic() + self.args.observation
        started = self.clock()
        previous = None
        refreshes = []
        while time.monotonic() < deadline:
            sample = self.sensors(deadline)
            if sample and sample["status"] == "valid" and sample["ageMs"] is not None:
                age = sample["ageMs"]
                if previous is not None and age < previous:
                    refreshes.append(self.clock())
                previous = age
            self.pause(deadline)
        rows = [row for row in self.uart.records if row["atMs"] >= started]
        counts = [row["good"] for row in rows if row["kind"] == "light-acquisition" and row["valid"]]
        acquisition_advances = sum(after > before for before, after in zip(counts, counts[1:]))
        display_windows = sum(row["kind"] == "display-window" and row["rendered"] > 0 for row in rows)
        self.event("periodic-observations", ambientAgeDropsAtMs=refreshes,
                   lightAcquisitionCounterAdvances=acquisition_advances, displayWindows=display_windows)
        self.assertion("recurring-acquisition-and-telemetry", acquisition_advances >= 2 and len(refreshes) >= 2,
                       "Basic UART acquisition counts and REST age drops show recurrence when both are visible")
        self.assertion("recurring-display-processing", display_windows >= 2,
                       "Requires two UART display reporting windows with rendered frames")

    def mutation_scenario(self, overlap_only):
        current = self.saved(self.deadline())
        self.original = current[3]
        baseline = self.light_baseline()
        self.prompt_light(repeated=True)
        bracketed = False
        observed_change = False
        admitted_reads = set()
        last_lux = baseline

        def observe(deadline, during_mutation=True):
            nonlocal observed_change, last_lux
            sample = self.sensors(deadline)
            if sample:
                admitted_reads.add("sensors")
            changed = self.light_changed(sample, last_lux)
            if changed:
                last_lux = sample["lux"]
                observed_change |= during_mutation
            if not overlap_only:
                if self.system(deadline) is not None:
                    admitted_reads.add("system")
                if self.request(API + "display", deadline):
                    admitted_reads.add("display")
            return sample, changed

        def during_persistence(deadline, pending_state):
            nonlocal bracketed
            before = self.clock()
            sample, changed = observe(deadline)
            end = self.clock()
            after = self.config(deadline)
            if after and after[0] == pending_state[0] and after[2] == "pending" and sample:
                self.event("telemetry-bracketed-by-pending-persistence", revision=after[1],
                           observationStartMs=before, observationEndMs=end, ambientLuxChanged=changed)
                bracketed |= changed

        try:
            for index in range(self.args.iterations):
                current = self.transaction(current, not current[3], observe, during_persistence)
                admitted_reads.add("config")
                if not overlap_only:
                    observe(self.deadline(), during_mutation=False)
                    self.diagnostics(self.deadline(), "between-mutations")
                if index + 1 < self.args.iterations:
                    self.pause(time.monotonic() + self.args.interval, self.args.interval)
        finally:
            print("Return the illumination slider to its initial position.", flush=True)
        self.assertion("patch-terminal-and-saved-readback", True, "Each admitted workload mutation applied and was saved")
        if overlap_only:
            self.assertion("telemetry-change-while-save-pending", bracketed,
                           "Requires a REST lux change bracketed by two pending reads of the same applied ETag")
        else:
            self.assertion("combined-reads-and-mutations", admitted_reads == {"sensors", "system", "display", "config"},
                           "Sensor, system, display and config reads in the workload must all be admitted")
            self.assertion("telemetry-under-combined-load", observed_change,
                           "Requires an operator-driven REST lux change before a mutation is observed as saved")

    def resources(self):
        current = self.saved(self.deadline())
        self.original = current[3]
        baseline = self.diagnostics(self.deadline(), "baseline")
        peak = None
        for index in range(self.args.iterations):
            current = self.transaction(current, not current[3], self.sensors)
            self.sensors(self.deadline())
            sample = self.diagnostics(self.deadline(), "workload")
            if sample is not None:
                peak = sample
            if index + 1 < self.args.iterations:
                self.pause(time.monotonic() + self.args.interval, self.args.interval)
        self.restore()
        self.phase = "recovery"
        self.pause(time.monotonic() + self.args.recovery, self.args.recovery)
        deadline = self.deadline()
        recovery = self.diagnostics(deadline, "recovery")
        while time.monotonic() < deadline and (
                recovery is None or recovery["displayPerformance"]["renderingFps"] is None):
            self.pause(deadline)
            recovery = self.diagnostics(deadline, "recovery")
        self.assertion("resource-snapshots", all(row and all(row[key] is not None for key in HEAP)
                                                 for row in (baseline, peak, recovery)),
                       "Heap measurements before load, under load and after recovery")
        self.assertion("recovery-observations", bool(recovery and
                       all(recovery["taskStackHeadroomBytes"][key] is not None for key in ("display", "http"))
                       and all(recovery["displayPerformance"][key] is not None
                               for key in ("renderingFps", "transmissionFps"))),
                       "REST diagnostics report display and HTTP stack headroom and both FPS rates after recovery")

    def summary(self):
        def minimum(rows, key):
            values = [row[key] for row in rows if row[key] is not None]
            return min(values) if values else None

        return {
            "sampledHeapMinima": {key: minimum(self.samples, key) for key in HEAP},
            "sampledStackMinima": {
                key: minimum([row["taskStackHeadroomBytes"] for row in self.samples], key) for key in STACKS
            },
            "sampledFpsMinima": {
                key: minimum([row["displayPerformance"] for row in self.samples], key)
                for key in ("renderingFps", "transmissionFps")
            },
            "observedPublicationFailures": sum(row["kind"] == "publication-failure" for row in self.uart.records),
            "observedSchedulerFailures": sum(row["kind"] == "scheduler-failure" for row in self.uart.records),
            "observedConfigurationSaveFailures": sum(
                row["kind"] == "settings-save-failed" for row in self.uart.records),
            "observedLocationSaveFailures": sum(
                row["kind"] == "location-save-failed" for row in self.uart.records),
        }


def interrupted(_signum, _frame):
    raise KeyboardInterrupt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", required=True, choices=SCENARIOS)
    parser.add_argument("--serial-port", required=True, type=int, help="Existing Wokwi RFC2217 forward")
    parser.add_argument("--port", type=int, default=8180, help="Existing Wokwi HTTP forward")
    parser.add_argument("--iterations", type=int, default=3)
    parser.add_argument("--interval", type=float, default=0.4, help="Seconds between mutation rounds")
    parser.add_argument("--poll-interval", type=float, default=0.25)
    parser.add_argument("--wait-timeout", type=float, default=30)
    parser.add_argument("--http-timeout", type=float, default=3)
    parser.add_argument("--observation", type=float, default=35, help="TS-12 observation window in seconds")
    parser.add_argument("--recovery", type=float, default=15)
    parser.add_argument("--lux-delta", type=float, default=5, help="Minimum qualifying ambient light change")
    parser.add_argument("--non-interactive", action="store_true", help="Skip scenarios requiring sensor manipulation")
    parser.add_argument("--output", type=Path, default=Path(".pio/ar072638-notification-regression"))
    args = parser.parse_args()
    positive = (args.poll_interval, args.wait_timeout, args.http_timeout, args.observation, args.lux_delta)
    if not (args.iterations >= 1 and all(1 <= port <= 65535 for port in (args.port, args.serial_port))
            and all(math.isfinite(value) and value > 0 for value in positive)
            and all(math.isfinite(value) and value >= 0 for value in (args.interval, args.recovery))):
        parser.error("Invalid port, iteration count, timing or lux delta")
    directory = args.output / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    directory.mkdir(parents=True)
    report_path = directory / "results.json"
    run = None
    status, detail = "FAIL", "Runner did not complete"
    signal.signal(signal.SIGTERM, interrupted)
    try:
        password = os.environ.get("MATRIX_CLOCK_ADMIN_PASSWORD") or getpass.getpass("Wokwi admin password: ")
        run = Regression(args, password)
        run.ready()
        run.diagnostics(run.deadline(), "initial")
        actions = (run.delivery, run.cadence, lambda: run.mutation_scenario(True),
                   lambda: run.mutation_scenario(False), run.resources)
        actions[SCENARIOS.index(args.scenario)]()
        run.diagnostics(run.deadline(), "final")
        if run.system(run.deadline()) is None:
            run.assertion("final-uptime", False, "Final firmware uptime was not observable")
        status = "PASS" if all(row["status"] == "PASS" for row in run.assertions) else "INCONCLUSIVE"
        detail = "Observable assertions satisfied" if status == "PASS" else "Required evidence was incomplete"
    except Inconclusive as error:
        status, detail = "INCONCLUSIVE", str(error)
    except Failure as error:
        status, detail = "FAIL", str(error)
    except (KeyboardInterrupt, EOFError):
        status, detail = "INCONCLUSIVE", "Run interrupted"
    except Exception as error:
        status, detail = "FAIL", type(error).__name__
    finally:
        # A repeated Ctrl+C or termination signal must not interrupt restoration.
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        if run is not None:
            try:
                run.restore()
            except Exception:
                run.restoration = "FAIL"
            run.uart.stop.set()
            if run.uart.thread.ident is not None:
                run.uart.thread.join(timeout=2)
            markers = {row["kind"] for row in run.uart.records}
            if run.restoration == "FAIL":
                status, detail = "FAIL", "Configuration restoration could not be verified"
            elif run.restarted or markers & {"restart", "firmware-fault", "scheduler-failure"}:
                status, detail = "FAIL", "Firmware restart, fault, or notification scheduler failure observed"
            elif run.uart.error and status == "PASS":
                status, detail = "INCONCLUSIVE", "Serial evidence was interrupted"
        evidence = {
            "formatVersion": 1, "scenario": args.scenario, "status": status, "detail": detail,
            "parameters": {name: getattr(args, name) for name in (
                "iterations", "interval", "poll_interval", "wait_timeout", "http_timeout",
                "observation", "recovery", "lux_delta", "non_interactive")},
            "assertions": run.assertions if run else [],
            "requests": run.requests if run else [],
            "events": run.events if run else [],
            "sensorSamples": run.sensor_samples if run else [],
            "resourceSamples": run.samples if run else [],
            "resourceSummary": run.summary() if run else None,
            "serial": run.uart.records if run else [],
            "serialError": run.uart.error if run else None,
            "restoration": run.restoration if run else "NOT_REQUIRED",
            "limitations": [
                "Host monotonic times describe observations, not internal delivery latency or scheduler wake timing.",
                "Basic UART only exposes some admission failures; silent retries cannot be counted.",
                "Heap observations are sampled and the firmware minimum can include time before this run.",
                "Pending persistence is bracketed at REST, not timed against an individual flash write.",
                "No final resource acceptance thresholds are enforced.",
            ],
        }
        report_path.write_text(json.dumps(evidence, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(f"{args.scenario} {status} | {detail} | {report_path}", flush=True)
    return {"PASS": 0, "FAIL": 1, "INCONCLUSIVE": 2}[status]


if __name__ == "__main__":
    raise SystemExit(main())
