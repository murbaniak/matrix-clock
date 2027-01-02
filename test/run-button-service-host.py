"""Build and run the deterministic ButtonStateChanged host suite."""

from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]

ARDUINO = """#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
constexpr int INPUT_PULLUP = 2;
constexpr int LOW = 0;
constexpr int HIGH = 1;
void pinMode(uint8_t pin, int mode);
int digitalRead(uint8_t pin);
void captureButtonSerial(const uint8_t* data, size_t length);
inline struct {
    int availableForWrite() const { return 48; }
    size_t write(const uint8_t* data, size_t length) const {
        captureButtonSerial(data, length);
        return length;
    }
} Serial;
"""

BUTTON_TASKS = """
constexpr int pdPASS = 1;
int xTaskCreatePinnedToCore(void(*entry)(void*), const char*, unsigned, void*, unsigned, TaskHandle_t*, int);
inline TickType_t xTaskGetTickCount() { return 0; }
inline TickType_t pdMS_TO_TICKS(TickType_t ms) { return ms; }
void vTaskDelayUntil(TickType_t*, TickType_t);
"""


def main():
    test = ROOT / "test"
    date_time = runpy.run_path(str(test / "run-date-time-host.py"))
    scheduler = runpy.run_path(str(test / "run-event-scheduler-host.py"))
    queue = runpy.run_path(str(test / "run-event-queue-host.py"))
    arduino_json = date_time["ARDUINO_JSON"]
    if not arduino_json.is_dir():
        raise SystemExit("The Wokwi ArduinoJson dependency is required.")

    shims = {
        "Arduino.h": ARDUINO,
        "esp_timer.h": date_time["SHIMS"]["esp_timer.h"],
        "freertos/FreeRTOS.h": queue["FREE_RTOS"] + "#include <freertos/portmacro.h>\n",
        "freertos/portmacro.h": date_time["SHIMS"]["freertos/portmacro.h"],
        "freertos/semphr.h": queue["SEMAPHORES"],
        "freertos/task.h": scheduler["TASKS"] + BUTTON_TASKS,
    }
    with tempfile.TemporaryDirectory(prefix="matrix-clock-button-") as directory:
        work = Path(directory)
        for name, source in shims.items():
            shim = work / name
            shim.parent.mkdir(parents=True, exist_ok=True)
            shim.write_text(source, encoding="ascii")
        exe = work / "button-service-host.exe"
        subprocess.run([
            "cl", "/nologo", "/std:c++17", "/EHsc", "/DDIAGNOSTICS_LEVEL=1",
            "/DMATRIX_EVENT_SCHEDULER_HOST_TEST=1", "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0",
            f"/I{work}", f"/I{ROOT}", f"/I{ROOT / 'include'}", f"/I{arduino_json}", f"/Fe:{exe}",
            str(test / "button-service-host.cpp"), str(ROOT / "src/services/ButtonService.cpp"),
            *(str(ROOT / source) for source in scheduler["SOURCES"]),
        ], cwd=work, check=True)
        subprocess.run([str(exe)], cwd=work, check=True, timeout=30)


if __name__ == "__main__":
    main()
