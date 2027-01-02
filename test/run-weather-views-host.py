"""Build and run the standalone weather views fixture with MSVC."""

from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCES = (
    "test/weather-views-host.cpp",
    "src/config/ConfigurationValidator.cpp",
    "src/config/ValidationResult.cpp",
    "src/services/OpenMeteoProvider.cpp",
    "src/services/RestReadModel.cpp",
    "src/services/TelemetryService.cpp",
    "src/display/MeasurementFreshness.cpp",
    "src/display/ViewRegistry.cpp",
    "src/display/effects/Breathing.cpp",
    "src/display/effects/Checkerboard.cpp",
    "src/display/effects/ColorCycle.cpp",
    "src/display/effects/DiagonalStripes.cpp",
    "src/display/effects/HorizontalGradient.cpp",
    "src/display/effects/Plasma.cpp",
    "src/display/effects/Ripple.cpp",
    "src/display/effects/Twinkle.cpp",
    "src/display/effects/VerticalGradient.cpp",
    "src/display/effects/Waves.cpp",
    "src/views/HumidityView.cpp",
    "src/views/OutdoorHumidityView.cpp",
    "src/views/PressureView.cpp",
    "src/graphics/FrameBuffer.cpp",
    "src/graphics/Graphics.cpp",
    "src/graphics/Font5x7.cpp",
    "src/graphics/HorizontalScroller.cpp",
)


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
        "esp_timer.h": date_time["SHIMS"]["esp_timer.h"],
        "freertos/FreeRTOS.h": queue["FREE_RTOS"] + "#include <freertos/portmacro.h>\n",
        "freertos/portmacro.h": date_time["SHIMS"]["freertos/portmacro.h"],
        "freertos/semphr.h": queue["SEMAPHORES"],
        "freertos/task.h": scheduler["TASKS"],
    }
    with tempfile.TemporaryDirectory(prefix="matrix-clock-weather-views-") as directory:
        work = Path(directory)
        for name, source in shims.items():
            shim = work / name
            shim.parent.mkdir(parents=True, exist_ok=True)
            shim.write_text(source, encoding="ascii")

        exe = work / "weather-views-host.exe"
        subprocess.run([
            "cl", "/nologo", "/std:c++17", "/EHsc", "/UNDEBUG", "/Gy", "/Gw",
            "/DDIAGNOSTICS_LEVEL=1", "/DMATRIX_CLOCK_ENABLE_HTTP=1",
            "/DMATRIX_EVENT_SCHEDULER_HOST_TEST=1", "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0",
            f"/I{work}", f"/I{ROOT}", f"/I{ROOT / 'include'}", f"/I{arduino_json}", f"/Fe:{exe}",
            *(str(ROOT / source) for source in SOURCES + scheduler["SOURCES"]),
            "/link", "/OPT:REF",
        ], cwd=work, check=True)
        subprocess.run([str(exe)], cwd=work, check=True, timeout=30)


if __name__ == "__main__":
    main()
