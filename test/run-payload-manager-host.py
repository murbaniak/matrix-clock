"""Compile and run the payload manager and allocation backend host suites."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    suites = (
        ("payload-manager-inline", "payload-manager-host", ("PayloadManager",),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=1"),
        ("payload-manager-backend-only", "payload-manager-host", ("PayloadManager",),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0"),
        ("fixed-pool-backend", "fixed-pool-backend-host", ("FixedPoolBackend",), None),
        ("arena-backend-inline", "arena-backend-host", ("ArenaBackend", "PayloadManager"),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=1"),
        ("arena-backend-only", "arena-backend-host", ("ArenaBackend", "PayloadManager"),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0"),
        ("managed-heap-inline", "managed-heap-backend-host", ("ManagedHeapBackend", "PayloadManager"),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=1"),
        ("managed-heap-backend-only", "managed-heap-backend-host", ("ManagedHeapBackend", "PayloadManager"),
         "/DMATRIX_PAYLOAD_SMALL_FAST_PATH=0"),
    )
    failed = False
    with tempfile.TemporaryDirectory(prefix="matrix-clock-payload-manager-") as directory:
        work = Path(directory)
        for name, fixture, sources, define in suites:
            print(name, flush=True)
            exe = work / (name + ".exe")
            flags = [define] if define else []
            try:
                subprocess.run([
                    "cl", "/nologo", "/std:c++17", "/EHsc", "/O2", *flags,
                    f"/I{ROOT}", f"/Fe:{exe}",
                    str(ROOT / "test" / (fixture + ".cpp")),
                    *(str(ROOT / "src" / "core" / (source + ".cpp")) for source in sources),
                ], cwd=work, check=True)
                subprocess.run([str(exe)], cwd=work, check=True)
            except (OSError, subprocess.CalledProcessError) as error:
                failed = True
                print(f"{name} FAIL {error}", flush=True)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
