"""Stage 1.2g-8: build and run the host streaming study, collect JSON/CSV.

Host-only (PC) research tool mirroring collect.py/collect_lz4.py. Row schema:
workload, mode, peak_bytes (application-level live buffers), compressed_total
(0 for crc32), ratio_permille (0 for crc32), ok, ns_per_byte. Correctness is
gated inside the binary (CRC check value, streamed==whole digest, chunked LZ4
round trip) and re-checked here; ns columns are PC-only observations.
"""
import csv
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "stream_bench.c"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("stream_bench.exe" if sys.platform == "win32" else "stream_bench")
FIELDS = ["workload", "mode", "peak_bytes", "compressed_total", "ratio_permille",
          "ok", "ns_per_byte"]


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC, SRC.parent / "vendor/lz4/lz4.c")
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
        elif parts[0] == "BENCH" and len(parts) == 8:
            row = dict(zip(FIELDS, parts[1:]))
            for key in ("peak_bytes", "compressed_total", "ratio_permille"):
                row[key] = int(row[key])
            row["ok"] = bool(int(row["ok"]))
            row["ns_per_byte"] = float(row["ns_per_byte"])
            rows.append(row)
    return meta, rows


def write_outputs(meta, rows, compiler_version):
    payload = {
        "stage": "1.2g-8",
        "module": "stream_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": compiler_version,
        "meta": meta,
        "results": rows,
    }
    (OUT_DIR / "stream.json").write_text(json.dumps(payload, indent=2, ensure_ascii=False))
    with (OUT_DIR / "stream.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return payload


def main():
    version = build()
    meta, rows = run_bench()
    if not rows:
        raise SystemExit("no streaming rows produced")
    bad = [r for r in rows if not r["ok"]]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    payload = write_outputs(meta, rows, version)
    print(f"stream_bench: {len(rows)} rows, all gates passed")
    print(f"wrote {OUT_DIR / 'stream.json'} and {OUT_DIR / 'stream.csv'}")
    return payload


if __name__ == "__main__":
    main()
