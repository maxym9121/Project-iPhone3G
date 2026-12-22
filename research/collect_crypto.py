"""Stage 1.2g-9: build and run the host crypto benchmark, collect JSON/CSV.

Host-only (PC) research tool mirroring collect_stream.py. Row schema:
workload (aes128ecb/aes192ecb/aes256ecb/chacha20), mode (encrypt/decrypt/xor),
peak_bytes (application-level live buffers), ok, ns_per_byte. The official
FIPS-197 and RFC 8439 vectors are gated inside the binary before any timing;
ns columns are PC-only observations.
"""
import csv
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "crypto_bench.c"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("crypto_bench.exe" if sys.platform == "win32" else "crypto_bench")
FIELDS = ["workload", "mode", "peak_bytes", "ok", "ns_per_byte"]


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC, SRC.parent / "crypto.c", SRC.parent / "crypto_selftest.c")
    sp.run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fno-strict-aliasing",
            "-I" + str(SRC.parent), *map(str, sources), "-o", str(EXE)], check=True)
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
            meta[parts[1]] = ",".join(parts[2:])
        elif parts[0] == "BENCH" and len(parts) == 6:
            row = dict(zip(FIELDS, parts[1:]))
            row["peak_bytes"] = int(row["peak_bytes"])
            row["ok"] = bool(int(row["ok"]))
            row["ns_per_byte"] = float(row["ns_per_byte"])
            rows.append(row)
    return meta, rows


def write_outputs(meta, rows, compiler_version):
    payload = {
        "stage": "1.2g-9",
        "module": "crypto_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": compiler_version,
        "meta": meta,
        "results": rows,
    }
    (OUT_DIR / "crypto.json").write_text(json.dumps(payload, indent=2, ensure_ascii=False))
    with (OUT_DIR / "crypto.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return payload


def main():
    version = build()
    meta, rows = run_bench()
    if not rows:
        raise SystemExit("no crypto rows produced")
    bad = [r for r in rows if not r["ok"]]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    payload = write_outputs(meta, rows, version)
    print(f"crypto_bench: {len(rows)} rows, all gates passed")
    print(f"wrote {OUT_DIR / 'crypto.json'} and {OUT_DIR / 'crypto.csv'}")
    return payload


if __name__ == "__main__":
    main()
