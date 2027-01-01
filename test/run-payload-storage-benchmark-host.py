"""Build two optimized host binaries and write one payload storage benchmark report."""
import argparse
import json
from pathlib import Path
import platform
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BACKENDS = ("fixed_pool", "arena", "managed_heap")
WORKLOADS = {
    "PB-01": "10000 individual reserve/release iterations cycling 8, 16, 24, 32, 48, 64 B.",
    "PB-02": "10000 individual reserve/release iterations cycling PB-01 sizes then "
             "80, 96, 128, 192, 256, 384 B.",
    "PB-03": "1000 individual reserve/release iterations cycling 3680, 3712, 3840, 3912 B.",
    "PB-04": "1000 replacements across a 12-slot ring, with overlapping lifetimes on one thread. "
             "At iteration i, replace slot i%12 with PB-02 size index (i+i//12)%12, "
             "then verify slot (i+5)%12 if live.",
    "PB-05": "1000 cycles filling 12 slots with 96, 128, 192, 256 B at index "
             "(cycle+slot)%4, freeing even slots, probing 384, 256, 3712 B in slots "
             "0, 2, 4, then draining.",
    "PB-06": "100 cycles retaining descriptor capacity + 8 ordinary requests "
             "(88 by default), with PB-01 size index (slot+cycle)%6, then draining.",
    "PB-07": "100000 logical operations using mt19937 seed 0x50420701. Every operation "
             "draws slot modulo 96, action modulo 20, and size index modulo 16 (PB-02 "
             "sizes followed by PB-03 sizes). Actions 0–10 replace, 11–16 release, 17–19 verify.",
    "PB-08": "1000 pairs, each reserving a PB-03 size and then a PB-01 size "
             "(both indexed by iteration modulo cycle length), freeing small then large.",
    "PB-09": "100 cycles retaining descriptor capacity + 8 ordinary 8 B requests "
             "(88 by default), then reserving 96 B and 384 B lifecycle payloads before draining.",
}


def run_configuration(work, inline):
    mode = "enabled" if inline else "disabled"
    exe = work / f"payload-storage-inline-{mode}.exe"
    sources = ("PayloadManager", "FixedPoolBackend", "ArenaBackend", "ManagedHeapBackend")
    command = [
        "cl", "/nologo", "/std:c++17", "/EHsc", "/O2",
        f"/DMATRIX_PAYLOAD_SMALL_FAST_PATH={int(inline)}",
        f"/I{ROOT}", f"/Fe:{exe}",
        str(ROOT / "test" / "payload-storage-benchmark-host.cpp"),
        *(str(ROOT / "src" / "core" / (source + ".cpp")) for source in sources),
    ]
    try:
        subprocess.run(command, cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True)
    except (OSError, subprocess.CalledProcessError) as error:
        return [], [f"inline {mode}: {error}"]

    errors = []
    rows = []
    for line in result.stdout.splitlines():
        try:
            row = json.loads(line)
            row["inline_enabled"] = inline
            rows.append(row)
        except (json.JSONDecodeError, TypeError) as error:
            errors.append(f"inline {mode}: invalid benchmark output: {error}")
    actual = {(row.get("backend"), row.get("workload")) for row in rows}
    expected = {(backend, workload) for backend in BACKENDS for workload in WORKLOADS}
    if actual != expected or len(rows) != len(expected):
        errors.append(f"inline {mode}: expected {len(expected)} unique measurement rows")
    if result.returncode:
        errors.append(f"inline {mode}: executable exited with {result.returncode}")
    if result.stderr:
        print(result.stderr.rstrip())
    return rows, errors


def print_summary(rows):
    print("Inline    Backend       ID     Accepted/attempted  Reject  Peak bytes  Reserve/release P95 ns")
    for row in rows:
        mode = "enabled" if row["inline_enabled"] else "disabled"
        label = f"{mode:9} {row['backend']:13} {row['workload']}"
        if "correctness_error" in row:
            print(f"{label}  FAIL  {row['correctness_error']}")
            continue
        counts = f"{row['successes']}/{row['attempts']}"
        print(f"{label}  {counts:>18}  {row['rejections']:>6}  {row['peak_occupied_bytes']:>10}  "
              f"{row['allocation_ns']['p95']}/{row['reclamation_ns']['p95']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=Path("payload-storage-benchmark-host.json"))
    args = parser.parse_args()
    rows, errors = [], []
    with tempfile.TemporaryDirectory(prefix="matrix-clock-payload-benchmark-") as directory:
        for inline in (True, False):
            measurements, failures = run_configuration(Path(directory), inline)
            rows.extend(measurements)
            errors.extend(failures)

    for workload in WORKLOADS:
        totals = {
            (row["attempts"], row["requested_bytes_attempted"])
            for row in rows if row.get("workload") == workload and "correctness_error" not in row
        }
        if len(totals) > 1:
            errors.append(f"{workload}: configurations did not issue the same logical allocation requests")
    report = {
        "schema_version": 1,
        "environment": {"platform": platform.platform(), "machine": platform.machine(),
                        "compiler": "MSVC cl", "flags": ["/std:c++17", "/EHsc", "/O2"]},
        "workloads": WORKLOADS,
        "measurement_notes": [
            "Sequential host benchmarks only. Retained payload workloads overlap lifetimes, "
            "not execution. Host timings, heap behavior and fragmentation are not ESP32 evidence.",
            "Allocation latency includes successful and rejected reserve calls. Reclamation "
            "latency measures release with no active read lease. Both include timer overhead. "
            "Construction, publication, integrity verification, statistics and output are untimed.",
            "Latency uses nearest-rank percentiles. Largest free during is the minimum sampled "
            "after reserve or release, and includes both capacity classes per the backend contract.",
            "Occupied bytes charge an entire inline slot or the backend's reported allocation delta. "
            "These counts exclude idle storage, allocator headers and manager metadata. The host "
            "managed heap largest-block value is a budget estimate, not a fragmentation measurement.",
            "Descriptor exhaustion and backend allocation failures are counted as capacity rejections. "
            "The public backend contract cannot distinguish fragmentation, exhaustion and host OOM.",
        ],
        "results": rows,
        "errors": errors,
    }
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print_summary(rows)
    for error in errors:
        print(f"FAIL  {error}")
    print(f"JSON report: {args.output.resolve()}")
    return int(bool(errors or any("correctness_error" in row for row in rows)))


if __name__ == "__main__":
    raise SystemExit(main())
