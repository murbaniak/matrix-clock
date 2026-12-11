"""Compile the DateTime task against deterministic ESP32 API substitutes."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ARDUINO_JSON = ROOT / ".pio/libdeps/esp32dev_wokwi/ArduinoJson/src"

SHIMS = {
    "Arduino.h": """#pragma once
#include <cstdlib>
#include <ctime>
#include <cstdint>
#include <cstdio>
void captureSerial(const char*);
inline struct {
    template<class... Args> void printf(const char* format, Args... args) {
        char message[160];
        std::snprintf(message, sizeof(message), format, args...);
        captureSerial(message);
    }
    void println(const char*) {}
} Serial;
inline struct {
    unsigned getFreeHeap() const { return 0; }
    unsigned getMinFreeHeap() const { return 0; }
} ESP;
""",
    "freertos/FreeRTOS.h": """#pragma once
#include <mutex>
using TickType_t = unsigned;
constexpr unsigned portMAX_DELAY = ~0u;
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(mux) (mux)->lock()
#define portEXIT_CRITICAL(mux) (mux)->unlock()
""",
    "freertos/semphr.h": """#pragma once
struct StaticSemaphore_t {};
using SemaphoreHandle_t = StaticSemaphore_t*;
""",
    "freertos/task.h": """#pragma once
#include <freertos/FreeRTOS.h>
using TaskHandle_t = void*;
using UBaseType_t = unsigned;
using BaseType_t = int;
constexpr int pdPASS = 1;
int xTaskCreatePinnedToCore(void(*entry)(void*), const char*, unsigned, void*, unsigned, void**, int);
inline int xPortGetCoreID() { return 0; }
inline TickType_t xTaskGetTickCount() { return 0; }
inline TickType_t pdMS_TO_TICKS(TickType_t ms) { return ms; }
void vTaskDelayUntil(TickType_t*, TickType_t);
void vTaskDelay(TickType_t);
inline unsigned uxTaskGetStackHighWaterMark(void*) { return 0; }
constexpr unsigned tskIDLE_PRIORITY = 0;
constexpr int pdTRUE = 1;
""",
    "freertos/queue.h": """#pragma once
#include <cstring>
#include <cstdint>
#include <freertos/task.h>
struct StaticQueue_t { uint8_t* data; size_t size; bool ready; };
using QueueHandle_t = StaticQueue_t*;
inline QueueHandle_t xQueueCreateStatic(unsigned, size_t size, uint8_t* bytes, StaticQueue_t* storage) {
    *storage = {bytes, size, false};
    return storage;
}
inline int xQueueOverwrite(QueueHandle_t queue, const void* value) {
    std::memcpy(queue->data, value, queue->size);
    queue->ready = true;
    return pdPASS;
}
inline int xQueueReceive(QueueHandle_t queue, void* value, unsigned) {
    if (!queue->ready) return 0;
    std::memcpy(value, queue->data, queue->size);
    queue->ready = false;
    return pdTRUE;
}
""",
    "WiFi.h": """#pragma once
constexpr int WL_CONNECTED = 1;
inline struct {
    int connected = 0;
    int status() const { return connected; }
} WiFi;
void configTzTime(const char*, const char*, const char*, const char*);
""",
    "esp_timer.h": """#pragma once
#include <cstdint>
int64_t esp_timer_get_time();
""",
    "esp_sntp.h": """#pragma once
#include <cstdint>
struct timeval { int64_t tv_sec; };
void esp_sntp_stop();
void sntp_set_sync_interval(uint32_t);
void sntp_set_time_sync_notification_cb(void(*)(timeval*));
""",
}


def main():
    if not ARDUINO_JSON.is_dir():
        raise SystemExit("Build Wokwi Basic first to install its ArduinoJson dependency.")
    with tempfile.TemporaryDirectory(prefix="matrix-clock-datetime-") as directory:
        work = Path(directory)
        for name, source in SHIMS.items():
            shim = work / name
            shim.parent.mkdir(parents=True, exist_ok=True)
            shim.write_text(source, encoding="ascii")
        for fixture in ("date-time-service-host", "weather-service-host", "location-resolver-host"):
            exe = work / (fixture + ".exe")
            subprocess.run([
                "cl", "/nologo", "/std:c++17", "/EHsc", "/DDIAGNOSTICS_LEVEL=1",
                f"/I{ROOT}", f"/I{ROOT / 'include'}", f"/I{work}", f"/I{ARDUINO_JSON}",
                f"/Fe:{exe}", str(ROOT / "test" / (fixture + ".cpp"))
            ], cwd=work, check=True)
            subprocess.run([str(exe)], cwd=work, check=True)


if __name__ == "__main__":
    main()
