"""Stage 1.2g-6: build and run the host fragmentation study, collect JSON/CSV.

Host-only (PC) research tool, mirroring collect.py. The hosted build exposes
tlsf_walk_pool for exact block accounting; results are deterministic (fixed
LCG seeds) and are a PC reference, never a device measurement.
"""
import csv
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "frag_bench.c"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("frag_bench.exe" if sys.platform == "win32" else "frag_bench")
FIELDS = ["allocator", "pattern", "allocs", "frees", "refused", "live_blocks", "requested",
          "free_bytes", "largest_free", "free_blocks", "internal_overhead", "correct", "tlsf_ok"]


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC, SRC.parent / "vendor/tlsf/tlsf.c")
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
        elif parts[0] == "BENCH" and len(parts) == 14:
            row = dict(zip(FIELDS, parts[1:]))
            for key in FIELDS[2:]:
                row[key] = int(row[key])
            row["correct"] = bool(row["correct"])
            row["tlsf_ok"] = bool(row["tlsf_ok"])
            rows.append(row)
    return meta, rows


def write_outputs(meta, rows, compiler_version):
    payload = {
        "stage": "1.2g-6",
        "module": "frag_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": compiler_version,
        "meta": meta,
        "results": rows,
    }
    (OUT_DIR / "frag.json").write_text(json.dumps(payload, indent=2, ensure_ascii=False))
    with (OUT_DIR / "frag.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return payload


def main():
    version = build()
    meta, rows = run_bench()
    if not rows:
        raise SystemExit("no fragmentation rows produced")
    bad = [r for r in rows if not r["correct"] or (r["allocator"] == "tlsf" and not r["tlsf_ok"])]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    payload = write_outputs(meta, rows, version)
    print(f"frag_bench: {len(rows)} rows, all correctness checks passed")
    print(f"wrote {OUT_DIR / 'frag.json'} and {OUT_DIR / 'frag.csv'}")
    return payload


if __name__ == "__main__":
    main()
