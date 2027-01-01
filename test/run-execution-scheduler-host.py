"""Compile and run host tests against the production execution permit manager."""
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    queue_runner = runpy.run_path(str(ROOT / "test" / "run-event-queue-host.py"))
    with tempfile.TemporaryDirectory(prefix="matrix-clock-execution-scheduler-") as directory:
        work = Path(directory)
        shims = work / "freertos"
        shims.mkdir()
        (shims / "FreeRTOS.h").write_text(queue_runner["FREE_RTOS"], encoding="ascii")
        (shims / "semphr.h").write_text(queue_runner["SEMAPHORES"], encoding="ascii")
        exe = work / "execution-scheduler-host.exe"
        try:
            subprocess.run([
                "cl", "/nologo", "/std:c++17", "/EHsc", "/O2",
                f"/I{work}", f"/I{ROOT}", f"/Fe:{exe}",
                str(ROOT / "test" / "execution-scheduler-host.cpp"),
                str(ROOT / "src" / "events" / "ExecutionScheduler.cpp"),
            ], cwd=work, check=True)
            return subprocess.run([str(exe)], cwd=work).returncode
        except (OSError, subprocess.CalledProcessError) as error:
            print(f"execution-scheduler-host FAIL {error}", flush=True)
            return 1


if __name__ == "__main__":
    raise SystemExit(main())
