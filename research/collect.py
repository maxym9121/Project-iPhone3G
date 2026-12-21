"""Stage 1.2g: build and run the host allocator benchmark, collect JSON/CSV.

Host-only (PC) research tool. Does not touch the ARMv6 cross toolchain in
.local/cross and does not produce anything that runs on the phone -- that is
the separate diagnostics/AllocatorTest.c path built through native/legacy.py.
"""
import csv
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "alloc_bench.c"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("alloc_bench.exe" if sys.platform == "win32" else "alloc_bench")


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC, SRC.with_name("tlsf_case.c"), SRC.parent / "vendor/tlsf/tlsf.c")
    sp.run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fno-strict-aliasing",
            *map(str, sources), "-o", str(EXE)], check=True)
    version = sp.run([cc, "--version"], check=True, capture_output=True, text=True).stdout.splitlines()[0]
    return version


def run_bench():
    proc = sp.run([str(EXE)], check=True, capture_output=True, text=True)
    rows = []
    meta = {}
    for line in proc.stdout.splitlines():
        parts = line.split(",")
        if not parts:
            continue
        if parts[0] == "META" and len(parts) >= 3:
            meta[parts[1]] = parts[2]
        elif parts[0] == "BENCH" and len(parts) == 6:
            rows.append({
                "allocator": parts[1],
                "block_size": int(parts[2]),
                "operations": int(parts[3]),
                "ns_per_op": float(parts[4]),
                "correct": bool(int(parts[5])),
            })
        elif parts[0] == "NOTE":
            meta.setdefault("notes", []).append(",".join(parts[1:]))
    return meta, rows


def write_outputs(meta, rows, compiler_version):
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    payload = {
        "stage": "1.2g-2",
        "module": "alloc_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": compiler_version,
        "meta": meta,
        "results": rows,
    }
    (OUT_DIR / "alloc_bench.json").write_text(json.dumps(payload, indent=2, ensure_ascii=False))
    with (OUT_DIR / "alloc_bench.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["allocator", "block_size", "operations", "ns_per_op", "correct"])
        writer.writeheader()
        for row in rows:
            writer.writerow(row)
    return payload


def main():
    version = build()
    meta, rows = run_bench()
    payload = write_outputs(meta, rows, version)
    bad = [r for r in rows if not r["correct"]]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    if not rows:
        raise SystemExit("no benchmark rows produced")
    print(f"alloc_bench: {len(rows)} rows, all correctness checks passed")
    print(f"wrote {OUT_DIR / 'alloc_bench.json'} and {OUT_DIR / 'alloc_bench.csv'}")
    return payload


if __name__ == "__main__":
    main()
