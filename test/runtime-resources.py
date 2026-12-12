"""Run the paced Step 34.6.3 workload on a fresh Wokwi Basic session."""

import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import getpass
import gzip
import hashlib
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
TIMEOUT = ("display", "manualViewTimeoutMs")
BLINK = ("display", "views", "time", "blinkColon")
WEATHER = ("services", "weather", "enabled")
WRITABLE = (TIMEOUT, BLINK, WEATHER)
FAULT = re.compile(r"Guru Meditation|stack overflow|watchdog.*trigger|"
                   r"allocation fail|out of memory|OutOfMemory|abort\(\)|"
                   r"\[CONFIG\].*persistence failed", re.I)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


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


def digest(config):
    canonical = json.dumps(config, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(canonical.encode()).hexdigest()


class SerialEvidence:
    """Optional live RFC2217 capture from an existing disposable simulator forward."""

    def __init__(self, port, output, wait=False):
        import serial

        self.lines = []
        self.error = None
        self.stop = Event()
        deadline = time.monotonic() + (90 if wait else 0)
        while True:
            try:
                self.port = serial.serial_for_url(f"rfc2217://127.0.0.1:{port}",
                                                  baudrate=115200, timeout=0.25)
                break
            except serial.SerialException:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.5)
        self.thread = Thread(target=self.read, args=(output,), daemon=True)
        self.thread.start()

    def read(self, output):
        try:
            with output.open("w", encoding="utf-8") as log:
                pending = b""
                while not self.stop.is_set():
                    pending += self.port.read(256)
                    lines = pending.split(b"\n")
                    pending = lines.pop()
                    for raw in lines:
                        line = raw.decode(errors="replace").rstrip()
                        stamp = time.monotonic()
                        self.lines.append((stamp, line))
                        log.write(f"{stamp:.6f} {line}\n")
                    log.flush()
        except Exception as error:
            self.error = str(error)

    def close(self):
        self.stop.set()
        self.thread.join(timeout=2)
        self.port.close()


class Workload:
    def __init__(self, port, password, directory, serial_port=None):
        self.port = port
        self.auth = "Basic " + base64.b64encode(("admin:" + password).encode("ascii")).decode("ascii")
        self.directory = directory
        self.serial = SerialEvidence(serial_port, directory / "serial.log") if serial_port else None
        self.started = time.monotonic()
        self.phase = "startup"
        self.boot = None
        self.original = None
        self.touched = {}
        self.requests = []
        self.samples = []
        self.phases = {}
        self.overlap = {"status": "not observed"}
        self.restore_result = "not needed"

    def request(self, route, changes=None, tag=None):
        method = "PATCH" if changes is not None else "GET"
        start = time.monotonic()
        record = {"phase": self.phase, "method": method, "route": route, "start": start}
        headers = {"Authorization": self.auth, "Connection": "close", "Accept-Encoding": "gzip"}
        payload = None
        if changes is not None:
            headers.update({"If-Match": tag, "Content-Type": "application/merge-patch+json"})
            payload = json.dumps(patch_for(changes), separators=(",", ":"))
            record["ifMatch"] = tag
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        try:
            connection.request(method, route, payload, headers)
            response = connection.getresponse()
            record["status"] = response.status
            metadata = {k.lower(): v for k, v in response.getheaders()}
            body = response.read()
            require(response.status == 200, f"{method} {route}: HTTP {response.status}")
            if route in ASSETS:
                require(metadata.get("content-encoding") == "gzip", f"{route}: not gzip")
                require(gzip.decompress(body) == (ROOT / "data_wokwi/web" / ASSETS[route]).read_bytes(),
                        f"{route}: decoded bytes differ from accepted source")
                return None
            data = json.loads(body)
            if route != API + "config":
                return data
            tag = metadata.get("etag")
            match = TAG.fullmatch(tag or "")
            require(match and data.get("schemaVersion") == 18, "Expected a schema 18 configuration and strong ETag")
            boot, revision = match[1], int(match[2])
            record.update(boot=boot, revision=revision, persistence=metadata.get("x-config-persistence"))
            if self.boot is None:
                self.boot = boot
            require(boot == self.boot, f"Unexpected boot change: {self.boot} -> {boot}")
            require(record["persistence"] in ("pending", "saved"), "Configuration persistence failed or unavailable")
            return data, tag, revision, record["persistence"]
        except Exception as error:
            record["error"] = str(error)
            raise
        finally:
            connection.close()
            record["end"] = time.monotonic()
            record["durationMs"] = round((record["end"] - start) * 1000, 1)
            self.requests.append(record)

    def sample(self, label):
        _, tag, revision, persistence = self.request(API + "config")
        diagnostic_start = time.monotonic()
        diagnostics = self.request(API + "diagnostics")
        diagnostic_end = time.monotonic()
        sensors = self.request(API + "sensors")
        system = self.request(API + "system")
        display = self.request(API + "display")
        sample = {"phase": self.phase, "label": label, "at": time.monotonic(), "etag": tag,
                  "diagnosticStart": diagnostic_start, "diagnosticEnd": diagnostic_end,
                  "revision": revision, "persistence": persistence,
                  "wifiConnected": system["wifi"]["connected"], "uptimeMs": system["uptimeMs"],
                  "weather": sensors["weather"], "display": display, **diagnostics}
        self.samples.append(sample)
        require(sample["wifiConnected"], "Wokwi Wi-Fi disconnected")
        require(display["mode"] in ("sequence", "manual", "modal") and bool(display["viewId"]),
                "No active display view reported")
        return sample

    def pause(self, start, seconds):
        time.sleep(max(0, start + seconds - time.monotonic()))

    def wait_saved(self, tag, seconds=45):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            state = self.request(API + "config")
            require(state[1] == tag, "Configuration revision changed while waiting for persistence")
            if state[3] == "saved":
                return state
            time.sleep(min(2, max(0, deadline - time.monotonic())))
        raise RuntimeError("Configuration did not report saved within the observation window")

    def apply(self, changes, current=None):
        current = current or self.request(API + "config")
        for path, setting in changes.items():
            # A response could be lost after commit. Remember the attempted value for recovery.
            self.touched.setdefault(path, set()).update((value_at(current[0], path), setting))
        result = self.request(API + "config", changes, current[1])
        require(result[2] == current[2] + 1, "Expected exactly one configuration revision")
        require(all(value_at(result[0], path) == setting for path, setting in changes.items()),
                "PATCH response did not contain the requested settings")
        return result

    def restore(self):
        if not self.touched:
            return
        current = self.request(API + "config")
        changes = {}
        for path, allowed in self.touched.items():
            observed, original = value_at(current[0], path), value_at(self.original, path)
            require(observed in allowed, "Unexpected edit to a workload setting; refusing to overwrite it")
            if observed != original:
                changes[path] = original
        restored = self.apply(changes, current) if changes else current
        saved = self.wait_saved(restored[1])
        self.restore_result = "saved"
        require(digest(saved[0]) == digest(self.original), "Saved configuration differs from original")
        self.restore_result = "saved; entire configuration matches original"
        self.touched.clear()

    def baseline(self):
        initial = self.sample("initial")
        sample = initial
        deadline = time.monotonic() + 150
        while not self.ready(sample) and time.monotonic() < deadline:
            time.sleep(10)
            sample = self.sample("settling")
        require(self.ready(sample), "Baseline did not reach saved, synchronized and valid Weather")
        self.pause(initial["at"], 60)
        self.sample("settled")
        self.original, _, _, save = self.request(API + "config")
        require(save == "saved" and value_at(self.original, WEATHER), "Start from saved configuration with Weather enabled")

    @staticmethod
    def ready(sample):
        return (sample["persistence"] == "saved" and sample["ntp"]["status"] == "synchronized" and
                sample["weather"]["status"] == "valid")

    def rest_workload(self):
        routes = [API + route for route in ("config", "system", "diagnostics", "sensors", "display")]
        with ThreadPoolExecutor(max_workers=2) as pool:
            for round_index in range(8):
                started = time.monotonic()
                for route in routes:
                    self.request(route)
                # One REST consumer and one asset consumer for half the rounds.
                if round_index % 2 == 0:
                    shell = pool.submit(self.request, "/")
                    polling = pool.submit(self.request, API + "config")
                    shell.result()
                    polling.result()
                else:
                    self.request("/")
                self.request("/web/styles.css")
                self.request("/web/app.js")
                if round_index in (0, 7):
                    self.sample(f"batch {round_index + 1}")
                self.pause(started, 17)

    def mutations(self):
        original_timeout = value_at(self.original, TIMEOUT)
        original_blink = value_at(self.original, BLINK)
        for index in range(10):
            started = time.monotonic()
            changes = {TIMEOUT: original_timeout + (1000 if index % 2 == 0 else 2000)}
            if index % 3 == 2:
                changes[BLINK] = not original_blink
            elif index % 3 == 0 and index:
                changes[BLINK] = original_blink
            updated = self.apply(changes)
            self.sample(f"mutation {index + 1} accepted")
            self.wait_saved(updated[1])
            self.sample(f"mutation {index + 1} saved")
            self.pause(started, 24)
        self.restore()
        self.sample("configuration restored")

    def combined(self):
        self.sample("before Weather refresh")
        disabled = self.apply({WEATHER: False})
        self.wait_saved(disabled[1])
        disabled_sample = self.sample("Weather disabled and saved")
        require(disabled_sample["weather"]["status"] == "disabled", "Expected Weather invalidation")
        started = time.monotonic()
        enabled = self.apply({WEATHER: True})
        # Enabling invalidates the observation and schedules a fresh HTTPS request.
        # The existing weather cycle resumes after this single trigger.
        with ThreadPoolExecutor(max_workers=2) as pool:
            for index in range(3):
                cycle = time.monotonic()
                asset = pool.submit(self.request, tuple(ASSETS)[index])
                config = pool.submit(self.request, API + "config")
                asset.result()
                latest = config.result()
                if index == 0:
                    require(latest[1] == enabled[1], "Unexpected revision while enabling Weather")
                    self.apply({TIMEOUT: value_at(self.original, TIMEOUT) + 1000}, latest)
                self.sample(f"Weather overlap sample {index + 1}")
                self.pause(cycle, 8)
        deadline = started + 180
        while time.monotonic() < deadline:
            self.sample("Weather and persistence observation")
            time.sleep(min(15, max(0, deadline - time.monotonic())))
        self.characterize_overlap(started)
        self.restore()
        self.sample("combined workload restored")

    def weather_window(self, started):
        if not self.serial:
            return None
        lines = [(at, line) for at, line in self.serial.lines if at >= started and "[WEATHER]" in line]
        for begin, line in lines:
            if "state: retrieving" not in line:
                continue
            end = next((at for at, text in lines if at > begin and
                        ("First observation:" in text or "Request failed" in text)), None)
            if end is None:
                continue
            return begin, end
        return None

    def characterize_overlap(self, started):
        window = self.weather_window(started)
        if window is None:
            self.overlap = {"status": "unproven", "reason": "no complete timestamped Weather request window"}
            return
        begin, end = window
        # Require complete requests inside the serial window, with a guard for
        # buffered serial timestamps. Scheduling alone is not evidence.
        inside = [r for r in self.requests if r["phase"] == self.phase and r.get("status") == 200 and
                  r["start"] > begin + 0.5 and r["end"] < end - 0.5]
        reads = [r["route"] for r in inside if r["method"] == "GET"]
        writes = [r for r in inside if r["method"] == "PATCH"]
        saved = any(r.get("revision") == write["revision"] and r.get("persistence") == "saved"
                    and r["start"] > write["end"] for write in writes for r in inside)
        self.overlap = {"status": "serial window observed", "seconds": round(end - begin, 3),
                        "configRead": API + "config" in reads, "assetRead": any(route in ASSETS for route in reads),
                        "mutation": bool(writes), "persistenceObservedSaved": saved}

    def final(self):
        self.restore()
        started = time.monotonic()
        for index in range(10):
            self.pause(started, index * 30)
            self.sample("recovery")
        final = self.sample("final")
        require(self.ready(final), "Final configuration, Weather or NTP did not recover")
        require(digest(self.request(API + "config")[0]) == digest(self.original),
                "Final configuration differs from original")

    def run_phase(self, phase, action):
        self.phase = phase
        print(f"{phase}: starting", flush=True)
        self.phases[phase] = "FAIL"
        action()
        self.phases[phase] = "PASS"
        print(f"{phase}: PASS", flush=True)
        self.save_report()

    def write_report(self):
        summary = {}
        for phase in self.phases:
            samples = [sample for sample in self.samples if sample["phase"] == phase]
            requests = [request for request in self.requests if request["phase"] == phase]
            durations = [request["durationMs"] for request in requests]
            row = {"status": self.phases[phase], "requests": len(requests),
                   "failures": sum("error" in request for request in requests),
                   "latencyMs": {"min": min(durations), "median": median(durations),
                                 "max": max(durations)} if durations else None}
            if samples:
                keys = ("freeHeapBytes", "minimumFreeHeapBytes", "largestFreeBlockBytes",
                        "taskStackHeadroomBytes", "littleFs")
                row.update(initial={key: samples[0][key] for key in keys},
                           final={key: samples[-1][key] for key in keys},
                           lowestObservedFreeHeap=min(sample["freeHeapBytes"] for sample in samples),
                           smallestObservedLargestBlock=min(sample["largestFreeBlockBytes"] for sample in samples),
                           minimumObservedStackHeadroom={
                               task: min((sample["taskStackHeadroomBytes"][task] for sample in samples
                                          if sample["taskStackHeadroomBytes"][task] is not None), default=None)
                               for task in samples[0]["taskStackHeadroomBytes"]
                           })
            summary[phase] = row
        serial_lines = self.serial.lines if self.serial else []
        serial_faults = [line for _, line in serial_lines if FAULT.search(line)]
        restarts = sum("[STARTUP] POST complete" in line for at, line in serial_lines if at > self.started)
        return summary, serial_faults, restarts

    def save_report(self, error=None):
        summary, serial_faults, restarts = self.write_report()
        report = {"elapsedSeconds": round(time.monotonic() - self.started, 1),
                  "phaseSummary": summary, "samples": self.samples, "requests": self.requests,
                  "boot": self.boot, "originalConfigSha256": digest(self.original) if self.original else None,
                  "restore": self.restore_result, "weatherOverlap": self.overlap,
                  "serialAvailable": self.serial is not None, "serialError": self.serial.error if self.serial else None,
                  "serialFaults": serial_faults, "postCompletionsDuringRun": restarts, "error": error}
        (self.directory / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        return report


class WeatherWorkload(Workload):
    def __init__(self, port, password, directory, serial_port, cycles):
        super().__init__(port, password, directory)
        self.cycles = cycles
        self.cycle_results = {}
        if serial_port:
            self.serial = SerialEvidence(serial_port, directory / "serial.log", wait=True)

    def await_listener(self):
        deadline = time.monotonic() + 150
        while True:
            try:
                return self.request(API + "system")
            except (OSError, http.client.RemoteDisconnected):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(2)

    def observe_weather(self, until):
        while True:
            now = time.monotonic()
            sample = self.sample("awaiting Weather observation")
            if self.ready(sample):
                return sample
            require(time.monotonic() < until, "Weather and saved configuration did not settle")
            self.pause(now, 3)

    def record_cycle(self, started, isolated, outcome):
        samples = [s for s in self.samples if s["phase"] == self.phase]
        window = self.weather_window(started)
        within = [s for s in samples if window and
                  s["diagnosticStart"] > window[0] + 0.5 and s["diagnosticEnd"] < window[1] - 0.5]
        waiting = [s for s in samples if s["diagnosticStart"] >= started and
                   s["diagnosticEnd"] <= outcome["diagnosticStart"] and s["weather"]["status"] == "unavailable"]
        self.cycle_results[self.phase] = {
            "isolated": isolated, "boot": self.boot, "weather": outcome["weather"],
            "serialWindow": window, "pre": samples[0], "post": samples[-1],
            "lowestSampleDuringSerialWindow": min(within, key=lambda s: s["freeHeapBytes"], default=None),
            "lowestSampleWhileAwaitingValidWeather": min(waiting, key=lambda s: s["freeHeapBytes"], default=None),
        }

    def weather_startup(self):
        started = self.started
        outcome = self.observe_weather(time.monotonic() + 120)
        self.pause(outcome["at"], 25)
        self.sample("initial Weather settled")
        self.original, _, _, save = self.request(API + "config")
        require(save == "saved" and value_at(self.original, WEATHER), "Start from saved Weather configuration")
        self.record_cycle(started, True, outcome)

    def refresh_weather(self, combined):
        self.sample("before refresh")
        disabled = self.apply({WEATHER: False})
        self.wait_saved(disabled[1])
        require(self.sample("Weather disabled")["weather"]["status"] == "disabled",
                "Weather observation was not invalidated")
        started = time.monotonic()
        enabled = self.apply({WEATHER: True})
        if combined:
            # Exercise representative work while the first observation is invalidated.
            with ThreadPoolExecutor(max_workers=2) as pool:
                asset = pool.submit(self.request, "/")
                config = pool.submit(self.request, API + "config")
                asset.result()
                current = config.result()
            require(current[1] == enabled[1], "Unexpected revision before combined PATCH")
            self.apply({TIMEOUT: value_at(self.original, TIMEOUT) + 1000}, current)
        outcome = self.observe_weather(started + 110)
        if combined:
            self.characterize_overlap(started)
        self.pause(outcome["at"], 30)
        self.pause(started, 65)
        self.sample("refresh settled")
        self.record_cycle(started, not combined, outcome)
        if combined:
            self.restore()

    def weather_final(self):
        self.restore()
        self.sample("restored")
        time.sleep(35)
        require(self.ready(self.sample("restored and settled")), "Weather or NTP failed to recover")
        require(digest(self.request(API + "config")[0]) == digest(self.original),
                "Final configuration differs from original")

    def save_report(self, error=None):
        report = super().save_report(error)
        report["weatherCycles"] = self.cycle_results
        (self.directory / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8180)
    parser.add_argument("--serial-port", type=int, help="optional existing Wokwi RFC2217 forward")
    parser.add_argument("--weather-cycles", type=int, choices=(3, 4, 5),
                        help="run only the focused Weather investigation with this many additional refreshes")
    parser.add_argument("--output", type=Path, default=ROOT / ".pio" / "step3463-runtime")
    args = parser.parse_args()
    directory = args.output / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    directory.mkdir(parents=True)
    password = os.environ.get("MATRIX_CLOCK_ADMIN_PASSWORD") or getpass.getpass("Wokwi admin password: ")
    print(f"Evidence directory: {directory}", flush=True)
    run = (WeatherWorkload(args.port, password, directory, args.serial_port, args.weather_cycles)
           if args.weather_cycles else Workload(args.port, password, directory, args.serial_port))
    failure = None
    try:
        system = run.await_listener() if args.weather_cycles else run.request(API + "system")
        require(system["profile"] == "wokwi", "This workload is for Wokwi only")
        if args.weather_cycles:
            run.run_phase("W0", run.weather_startup)
            for cycle in range(1, args.weather_cycles + 1):
                run.run_phase(f"W{cycle}", lambda: run.refresh_weather(combined=cycle == args.weather_cycles - 1))
            run.run_phase("WR", run.weather_final)
        else:
            for phase, action in (("A", run.baseline), ("B", run.rest_workload), ("C", run.mutations),
                                  ("D", run.combined)):
                run.run_phase(phase, action)
            run.phases["E"] = "DEFERRED (live interruption unavailable; run existing host fixture separately)"
            run.run_phase("F", run.final)
    except (Exception, KeyboardInterrupt) as error:
        failure = f"{type(error).__name__}: {error}"
    finally:
        if run.touched:
            run.phase = "restore"
            try:
                run.restore()
            except Exception as error:
                run.restore_result = f"FAILED: {error}"
                failure = f"{failure or 'Workload ended'}; {run.restore_result}"
        if run.serial:
            run.serial.close()
        _, faults, restarts = run.write_report()
        if faults or restarts > bool(args.weather_cycles) or (run.serial and run.serial.error):
            failure = failure or "Unexpected serial fault, boot marker or capture error"
        report = run.save_report(failure)
    for phase, row in report["phaseSummary"].items():
        final = row.get("final")
        blank = {"freeHeapBytes": "-", "minimumFreeHeapBytes": "-"}
        print(f"{phase}: {row['status']}; {row['requests']} requests, {row['failures']} failures; "
              f"ending free/min heap {(final or blank)['freeHeapBytes']}/"
              f"{(final or blank)['minimumFreeHeapBytes']} B")
    print("RESTORE:", report["restore"])
    print("WEATHER OVERLAP:", report["weatherOverlap"])
    print("RESULT:", failure or "PASS for executed phases; see any deferred or unproven coverage")
    print("JSON:", directory / "results.json")
    return int(failure is not None)


if __name__ == "__main__":
    raise SystemExit(main())
