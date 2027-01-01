"""Compile and run host tests against the production scheduler dispatcher."""
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

TASKS = """#pragma once
#include "FreeRTOS.h"
struct tskTaskControlBlock;
using TaskHandle_t = tskTaskControlBlock*;
"""


def main():
    queue_runner = runpy.run_path(str(ROOT / "test" / "run-event-queue-host.py"))
    with tempfile.TemporaryDirectory(prefix="matrix-clock-event-dispatcher-") as directory:
        work = Path(directory)
        shims = work / "freertos"
        shims.mkdir()
        (shims / "FreeRTOS.h").write_text(queue_runner["FREE_RTOS"], encoding="ascii")
        (shims / "semphr.h").write_text(queue_runner["SEMAPHORES"], encoding="ascii")
        (shims / "task.h").write_text(TASKS, encoding="ascii")
        exe = work / "event-dispatcher-host.exe"
        try:
            subprocess.run([
                "cl", "/nologo", "/std:c++17", "/EHsc", "/O2",
                f"/I{work}", f"/I{ROOT}", f"/Fe:{exe}",
                str(ROOT / "test" / "event-dispatcher-host.cpp"),
                str(ROOT / "src" / "events" / "EventDispatcher.cpp"),
            ], cwd=work, check=True)
            return subprocess.run([str(exe)], cwd=work).returncode
        except (OSError, subprocess.CalledProcessError) as error:
            print(f"event-dispatcher-host FAIL {error}", flush=True)
            return 1


if __name__ == "__main__":
    raise SystemExit(main())
