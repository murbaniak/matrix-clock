"""Compile the scheduler queue host tests with link-only legacy FreeRTOS shims."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

FREE_RTOS = """#pragma once
#include <cstdint>
using TickType_t = std::uint32_t;
constexpr auto portMAX_DELAY = static_cast<TickType_t>(-1);
constexpr int pdTRUE = 1;
"""

SEMAPHORES = """#pragma once
#include "FreeRTOS.h"
#include <cstdlib>
struct StaticSemaphore_t {};
using SemaphoreHandle_t = StaticSemaphore_t*;

// The host suite only exercises SchedulerEventQueue. Fail if it accidentally
// invokes a legacy RTOS primitive.
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t*) { std::abort(); }
inline SemaphoreHandle_t xSemaphoreCreateCountingStatic(unsigned, unsigned, StaticSemaphore_t*) { std::abort(); }
inline void vSemaphoreDelete(SemaphoreHandle_t) { std::abort(); }
inline int xSemaphoreTake(SemaphoreHandle_t, TickType_t) { std::abort(); }
inline int xSemaphoreGive(SemaphoreHandle_t) { std::abort(); }
"""


def main():
    with tempfile.TemporaryDirectory(prefix="matrix-clock-event-queue-") as directory:
        work = Path(directory)
        shims = work / "freertos"
        shims.mkdir()
        (shims / "FreeRTOS.h").write_text(FREE_RTOS, encoding="ascii")
        (shims / "semphr.h").write_text(SEMAPHORES, encoding="ascii")
        exe = work / "event-queue-host.exe"
        try:
            subprocess.run([
                "cl", "/nologo", "/std:c++17", "/EHsc", "/O2",
                f"/I{work}", f"/I{ROOT}", f"/Fe:{exe}",
                str(ROOT / "test" / "event-queue-host.cpp"),
                str(ROOT / "src" / "events" / "EventQueue.cpp"),
                str(ROOT / "src" / "events" / "DeliveryOrder.cpp"),
            ], cwd=work, check=True)
            return subprocess.run([str(exe)], cwd=work).returncode
        except (OSError, subprocess.CalledProcessError) as error:
            print(f"event-queue-host FAIL {error}", flush=True)
            return 1


if __name__ == "__main__":
    raise SystemExit(main())
