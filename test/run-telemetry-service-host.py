"""Build and run the standalone TelemetryService fixture with MSVC."""

from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    test = ROOT / "test"
    date_time = runpy.run_path(str(test / "run-date-time-host.py"))
    scheduler = runpy.run_path(str(test / "run-event-scheduler-host.py"))
    queue = runpy.run_path(str(test / "run-event-queue-host.py"))
    arduino_json = date_time["ARDUINO_JSON"]
    if not arduino_json.is_dir():
        raise SystemExit("The Wokwi ArduinoJson dependency is required.")

    shims = {
        "Arduino.h": date_time["SHIMS"]["Arduino.h"],
        "freertos/FreeRTOS.h": queue["FREE_RTOS"] + "#include <freertos/portmacro.h>\n",
        "freertos/portmacro.h": date_time["SHIMS"]["freertos/portmacro.h"],
        "freertos/semphr.h": queue["SEMAPHORES"],
        "freertos/task.h": scheduler["TASKS"],
    }
    with tempfile.TemporaryDirectory(prefix="matrix-clock-telemetry-") as directory:
        work = Path(directory)
        for name, source in shims.items():
            shim = work / name
            shim.parent.mkdir(parents=True, exist_ok=True)
            shim.write_text(source, encoding="ascii")
        exe = work / "telemetry-service-host.exe"
        subprocess.run([
            "cl", "/nologo", "/std:c++17", "/EHsc", "/UNDEBUG", "/DDIAGNOSTICS_LEVEL=1",
            "/DMATRIX_EVENT_SCHEDULER_HOST_TEST=1", "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0",
            f"/I{work}", f"/I{ROOT}", f"/I{ROOT / 'include'}", f"/I{arduino_json}", f"/Fe:{exe}",
            str(test / "telemetry-service-host.cpp"),
            str(ROOT / "src/services/TelemetryService.cpp"),
            str(ROOT / "src/display/MeasurementFreshness.cpp"),
            *(str(ROOT / source) for source in scheduler["SOURCES"]),
        ], cwd=work, check=True)
        subprocess.run([str(exe)], cwd=work, check=True, timeout=30)


if __name__ == "__main__":
    main()
