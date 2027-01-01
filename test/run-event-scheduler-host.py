"""Build and run the EventScheduler host smoke suite in both inline modes."""
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

TASKS = """#pragma once
#include "FreeRTOS.h"
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>

struct tskTaskControlBlock {
    std::mutex mutex;
    std::condition_variable notified;
    std::uint32_t count = 0;
};
using TaskHandle_t = tskTaskControlBlock*;

namespace HostFreeRTOS {
inline thread_local TaskHandle_t currentTask = nullptr;
constexpr auto MaxWait = std::chrono::milliseconds(2000);
}

inline TaskHandle_t xTaskGetCurrentTaskHandle() {
    return HostFreeRTOS::currentTask;
}

inline int xTaskNotifyGive(TaskHandle_t task) {
    if (!task) {
        std::abort();
    }
    {
        const std::lock_guard<std::mutex> lock(task->mutex);
        ++task->count;
    }
    task->notified.notify_one();
    return pdTRUE;
}

// One host tick is one millisecond. Cap all waits, including portMAX_DELAY.
// As in FreeRTOS, return the count before clearing it or consuming one.
inline std::uint32_t ulTaskNotifyTake(int clearCountOnExit, TickType_t ticksToWait) {
    auto* task = xTaskGetCurrentTaskHandle();
    if (!task) {
        std::abort();
    }
    const auto requested = std::chrono::milliseconds(ticksToWait);
    const auto timeout = requested < HostFreeRTOS::MaxWait ? requested : HostFreeRTOS::MaxWait;
    std::unique_lock<std::mutex> lock(task->mutex);
    if (!task->notified.wait_for(lock, timeout, [task] { return task->count != 0; })) {
        return 0;
    }
    const auto before = task->count;
    task->count = clearCountOnExit ? 0 : before - 1;
    return before;
}
"""

SOURCES = (
    "src/events/EventScheduler.cpp",
    "src/events/EventDispatcher.cpp",
    "src/events/EventQueue.cpp",
    "src/events/ExecutionScheduler.cpp",
    "src/events/DeliveryOrder.cpp",
    "src/core/PayloadManager.cpp",
    "src/core/FixedPoolBackend.cpp",
)


def main():
    queue_runner = runpy.run_path(str(ROOT / "test" / "run-event-queue-host.py"))
    failed = False
    with tempfile.TemporaryDirectory(prefix="matrix-clock-event-scheduler-") as directory:
        work = Path(directory)
        shims = work / "freertos"
        shims.mkdir()
        (shims / "FreeRTOS.h").write_text(queue_runner["FREE_RTOS"], encoding="ascii")
        (shims / "semphr.h").write_text(queue_runner["SEMAPHORES"], encoding="ascii")
        (shims / "task.h").write_text(TASKS, encoding="ascii")
        for inline in (1, 0):
            mode = "enabled" if inline else "disabled"
            print(f"event-scheduler-host inline {mode}", flush=True)
            exe = work / f"event-scheduler-inline-{mode}.exe"
            try:
                subprocess.run([
                    "cl", "/nologo", "/std:c++17", "/EHsc", "/O2",
                    "/DMATRIX_EVENT_SCHEDULER_HOST_TEST=1",
                    f"/DMATRIX_PAYLOAD_SMALL_FAST_PATH={inline}", f"/I{work}", f"/I{ROOT}", f"/Fe:{exe}",
                    str(ROOT / "test" / "event-scheduler-host.cpp"),
                    *(str(ROOT / source) for source in SOURCES),
                ], cwd=work, check=True)
                subprocess.run([str(exe)], cwd=work, check=True, timeout=30)
            except (OSError, subprocess.SubprocessError) as error:
                print(f"event-scheduler-host inline {mode} FAIL {error}", flush=True)
                failed = True
    print(f"event-scheduler-host aggregate {'FAIL' if failed else 'PASS'}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
