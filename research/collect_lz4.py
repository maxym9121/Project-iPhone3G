"""Stage 1.2g-7: build and run the host LZ4 benchmark, collect JSON/CSV.

Host-only (PC) research tool, mirroring collect.py/collect_frag.py. Timing
comes from the Windows high-resolution counter; ratios and round-trip
correctness are deterministic and pinned in research/tests_research.py.
"""
import csv
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "lz4_bench.c"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("lz4_bench.exe" if sys.platform == "win32" else "lz4_bench")
FIELDS = ["corpus", "size", "level", "compressed_size", "ratio_permille",
          "compress_ns_per_byte", "decompress_ns_per_byte", "correct"]


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC, SRC.parent / "vendor/lz4/lz4.c", SRC.parent / "vendor/lz4/lz4hc.c")
    sp.run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fno-strict-aliasing",
            "-I" + str(SRC.parent / "vendor/lz4"), *map(str, sources), "-o", str(EXE)], check=True)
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
        elif parts[0] == "BENCH" and len(parts) == 9:
            row = dict(zip(FIELDS, parts[1:]))
            for key in ("size", "level", "compressed_size", "ratio_permille"):
                row[key] = int(row[key])
            for key in ("compress_ns_per_byte", "decompress_ns_per_byte"):
                row[key] = float(row[key])
            row["correct"] = bool(int(row["correct"]))
            rows.append(row)
    return meta, rows


def write_outputs(meta, rows, compiler_version):
    payload = {
        "stage": "1.2g-7",
        "module": "lz4_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": compiler_version,
        "meta": meta,
        "results": rows,
    }
    (OUT_DIR / "lz4.json").write_text(json.dumps(payload, indent=2, ensure_ascii=False))
    with (OUT_DIR / "lz4.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return payload


def main():
    version = build()
    meta, rows = run_bench()
    if not rows:
        raise SystemExit("no LZ4 benchmark rows produced")
    bad = [r for r in rows if not r["correct"]]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    payload = write_outputs(meta, rows, version)
    print(f"lz4_bench: {len(rows)} rows, all round trips verified")
    print(f"wrote {OUT_DIR / 'lz4.json'} and {OUT_DIR / 'lz4.csv'}")
    return payload


if __name__ == "__main__":
    main()
