"""Stage 1.2j-3: build and run the host JPEG study, collect JSON/CSV and
generate the guest-side headers.

Host-only (PC) research tool mirroring collect_stream.py/collect_lz4.py.
The benchmark binary is built with the host MinGW GCC from the SAME
vendored IJG libjpeg 9f sources and the SAME decode core the guest
diagnostic uses (research/jpeg_decode.c), so the guest CRC gates pin
guest == host byte for byte. Timing columns are PC-only observations
(QueryPerformanceCounter); guest instruction hooks live in
native/tests_jpeg.py (Unicorn ARM1176), never here.

Outputs (under out/exp/j3_jpeg/):
  corpus/                  - fixed synthetic JPEG corpus (baseline and
                             progressive, 4:2:0 and 4:4:4, plus the three
                             guest-reference images)
  jpeg_bench.json / .csv   - META + BENCH rows, corpus SHA-256
  jpeg_bench.exe           - built binary (rebuild via this script)

Generated committed headers:
  research/jpeg_guest_images.h - byte arrays of the guest-reference JPEGs
  research/jpeg_guest_crcs.h   - expected guest CRCs (host references)
"""
import hashlib
import json
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research" / "jpeg_bench.c"
OUT_DIR = ROOT / "out" / "exp" / "j3_jpeg"
CORPUS = OUT_DIR / "corpus"
EXE = OUT_DIR / ("jpeg_bench.exe" if sys.platform == "win32" else "jpeg_bench")
FS = ROOT / "research" / "jpeg_fscompat"
VENDOR = ROOT / "research" / "vendor" / "jpeg"
IMAGES_HDR = ROOT / "research" / "jpeg_guest_images.h"
CRC_HDR = ROOT / "research" / "jpeg_guest_crcs.h"

# full vendored closure for the host build: decoder + encoder (+ arith on
# both sides, referenced unconditionally by the module dispatch in
# jdmaster.c/jcinit.c). jdcolor.c is NOT in the list - the color
# deconverter module is ours (research/jpeg_colorout.c); jdatasrc.c and
# jmemnobs.c are likewise replaced by jpeg_srcmem.c / jpeg_mempool.c.
VENDOR_SOURCES = [
    "jaricom.c", "jcomapi.c", "jerror.c", "jmemmgr.c", "jutils.c",
    # decoder
    "jdapimin.c", "jdapistd.c", "jdarith.c", "jdcoefct.c",
    "jddctmgr.c", "jdhuff.c", "jdinput.c", "jdmainct.c", "jdmarker.c",
    "jdmaster.c", "jdmerge.c", "jdpostct.c", "jdsample.c", "jidctflt.c",
    "jidctfst.c", "jidctint.c", "jquant1.c", "jquant2.c",
    # encoder (corpus generation; not part of the guest build)
    "jcapimin.c", "jcapistd.c", "jcarith.c", "jccoefct.c", "jccolor.c",
    "jcdctmgr.c", "jchuff.c", "jcinit.c", "jcmainct.c", "jcmarker.c",
    "jcmaster.c", "jcparam.c", "jcprepct.c", "jcsample.c", "jdatadst.c",
    "jfdctflt.c", "jfdctfst.c", "jfdctint.c",
]
# our replacements live outside the vendored tree: the pool replaces
# jmemnobs.c, jpeg_colorout.c replaces jdcolor.c, jpeg_srcmem.c replaces
# jdatasrc.c (none of those vendored files are compiled)
SHIM_SOURCES = [
    "jpeg_mempool.c", "jpeg_colorout.c", "jpeg_srcmem.c", "jpeg_decode.c",
]

GUEST_FILES = ("guest_base64", "guest_prog64", "guest_base160")
GUEST_META = {
    "guest_base64": dict(w=64, h=64, enc="baseline"),
    "guest_prog64": dict(w=64, h=64, enc="progressive"),
    "guest_base160": dict(w=160, h=120, enc="baseline"),
}


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    CORPUS.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = [SRC] + [ROOT / "research" / s for s in SHIM_SOURCES] + \
        [VENDOR / s for s in VENDOR_SOURCES]
    cmd = [cc, "-O2", "-std=c11", "-fno-strict-aliasing",
           "-Wno-unused-parameter",
           f"-DJPEG_POOL_BYTES={160 * 1024 * 1024}",  # arena: 4K progressive
                                                      # 4:4:4 needs ~72 MiB of
                                                      # whole-image coefficient
                                                      # arrays in the encoder
           "-DJPEG_HOST_SETJMP",   # host: C library setjmp/longjmp
           "-I" + str(FS), "-I" + str(ROOT / "research"),
           "-I" + str(VENDOR),
           *map(str, sources), "-o", str(EXE)]
    sp.run(cmd, check=True)
    version = sp.run([cc, "--version"], check=True,
                     capture_output=True, text=True).stdout.splitlines()[0]
    return version


def run_bench():
    proc = sp.run([str(EXE), str(CORPUS)], check=True, cwd=str(OUT_DIR),
                  capture_output=True, text=True)
    meta = {}
    rows = []
    for line in proc.stdout.splitlines():
        parts = line.split(",")
        if parts[0] == "META" and len(parts) >= 3:
            meta[",".join(parts[1:-1])] = parts[-1]
        elif parts[0] == "BENCH" and len(parts) == 8:
            rows.append(dict(label=parts[1], scale=int(parts[2]),
                             ms=float(parts[3]), pool_peak=int(parts[4]),
                             out_bytes=int(parts[5]), crc=int(parts[6]),
                             ok=bool(int(parts[7]))))
    return meta, rows


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def emit_guest_images(meta):
    """research/jpeg_guest_images.h: the guest embeds these arrays."""
    lines = [
        "/* GENERATED by research/collect_jpeg.py - do not edit by hand.",
        " * Regenerate: PYTHONPATH=python-anything python research/collect_jpeg.py",
        " * Guest-reference JPEG corpus, encoded by the vendored IJG libjpeg 9f",
        " * encoder at fixed settings (quality 85, YCbCr 4:2:0, ITU-R BT.601;",
        " * baseline / progressive as noted). Byte-identical to",
        " * out/exp/j3_jpeg/corpus/<name>.jpg; SHA-256 of each source file:",
        " */",
    ]
    for name in GUEST_FILES:
        data = (CORPUS / f"{name}.jpg").read_bytes()
        lines.append(f"/* {name}.jpg {len(data)} bytes "
                     f"sha256={sha(CORPUS / f'{name}.jpg')} */")
    lines.append("#ifndef JPEG_GUEST_IMAGES_H")
    lines.append("#define JPEG_GUEST_IMAGES_H")
    lines.append("")
    for name in GUEST_FILES:
        data = (CORPUS / f"{name}.jpg").read_bytes()
        m = GUEST_META[name]
        lines.append(f"/* {name}: {m['w']}x{m['h']} {m['enc']} q85 4:2:0, "
                     f"{len(data)} bytes */")
        lines.append(f"#define JPEG_GUEST_{name.upper()}_BYTES {len(data)}")
        lines.append("static const unsigned char jpeg_guest_" + name +
                     "[" + str(len(data)) + "] = {")
        for off in range(0, len(data), 20):
            chunk = ",".join(f"0x{b:02X}" for b in data[off:off + 20])
            lines.append(f"    {chunk},")
        lines.append("};")
        lines.append("")
    lines.append("#endif /* JPEG_GUEST_IMAGES_H */")
    IMAGES_HDR.write_text("\n".join(lines) + "\n", encoding="utf-8")


def emit_guest_crcs(meta):
    """research/jpeg_guest_crcs.h: host-reference CRC gates."""
    lines = [
        "/* GENERATED by research/collect_jpeg.py - do not edit by hand.",
        " * Host reference CRCs (research/jpeg_decode.c on PC, the same",
        " * all-integer decode sequence the guest runs) over the",
        " * guest-reference JPEG corpus. Regenerate: python",
        " * research/collect_jpeg.py; the host META lines in",
        " * out/exp/j3_jpeg/jpeg_bench.json carry the same values.",
        " */",
        "#ifndef JPEG_GUEST_CRCS_H",
        "#define JPEG_GUEST_CRCS_H",
        "",
    ]
    for name in GUEST_FILES:
        for key in ("rgb565", "rgb888", "rgba8888", "gray"):
            v = meta[f"guest_ref_{name}_fmt{key}"]
            lines.append(f"#define JPEG_CRC_{name.upper()}_"
                         f"{key.upper()} {v}u")
        for s in (2, 4, 8):
            v = meta[f"guest_ref_{name}_scaled{s}"]
            lines.append(f"#define JPEG_CRC_{name.upper()}_SCALED{s} {v}u")
    lines += [
        "",
        f"#define JPEG_CORRUPTION_DIFFERS {meta['corruption_gate']}u",
        f"#define JPEG_GARBAGE_RC {meta['garbage_rc']}",
        f"#define JPEG_GARBAGE_MSG {meta['garbage_msg_code']}u",
        "",
        "#endif /* JPEG_GUEST_CRCS_H */",
    ]
    CRC_HDR.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    version = build()
    meta, rows = run_bench()
    if len(rows) != 76 or len({r["label"] for r in rows}) != 76:
        raise SystemExit("expected 76 distinct benchmark rows")
    bad = [r for r in rows if not r["ok"]]
    if bad:
        for r in bad:
            print(f"CORRECTNESS FAIL: {r}", file=sys.stderr)
        raise SystemExit(1)
    if meta.get("corruption_gate") != "1":
        raise SystemExit("corruption gate failed: CRC unchanged")
    for name in GUEST_FILES:
        for key, val in meta.items():
            if key.startswith(f"guest_ref_{name}_") and val == "FAIL":
                raise SystemExit(f"guest reference decode failed: {key}")

    by_label = {r["label"]: r for r in rows}
    for label, baseline in by_label.items():
        if "_baseline_" in label:
            prog = by_label[label.replace("_baseline_", "_progressive_")]
            if (baseline["crc"], baseline["out_bytes"]) != (prog["crc"], prog["out_bytes"]):
                raise SystemExit(f"progressive mismatch: {label}")
    corpus_files = sorted(CORPUS.glob("*.jpg"))
    per_file = {f.name: sha(f) for f in corpus_files}
    total = hashlib.sha256(
        b"".join(f.name.encode() + b"\0" + f.read_bytes()
                 for f in corpus_files)).hexdigest()

    if (len(corpus_files) != 19 or
            total != "21bf6353217968e92b4b2c4481cf96d8a2dde75a277455c1e4a067095d81b6ec"):
        raise SystemExit(f"corpus differs: {total}")
    for path in corpus_files:
        # Fixed IJG encoder emits SOF0 or SOF2 before entropy data.
        data = path.read_bytes()
        progressive = "prog" in path.name
        sof = data.find(b"\xff\xc2" if progressive else b"\xff\xc0")
        sample = 0x11 if "_444" in path.name else 0x22
        if sof < 0 or data[sof+11:sof+18:3] != bytes([sample, 0x11, 0x11]):
            raise SystemExit(f"wrong SOF/sampling: {path.name}")
    if meta.get("garbage_rc") != "-1" or meta.get("garbage_msg_code") != "55":
        raise SystemExit("unexpected garbage input result")

    payload = {
        "stage": "1.2j-3",
        "module": "jpeg_bench",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_reference_only_not_iphone",
        "compiler": version,
        "vendor": "IJG libjpeg 9f (jpegsrc.v9f.tar.gz)",
        "meta": meta,
        "corpus_sha256": {"per_file": per_file, "total": total},
        "results": rows,
    }
    (OUT_DIR / "jpeg_bench.json").write_text(
        json.dumps(payload, indent=2, ensure_ascii=False))

    import csv
    fields = ["label", "scale", "ms", "pool_peak", "out_bytes", "crc", "ok"]
    with (OUT_DIR / "jpeg_bench.csv").open("w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)

    emit_guest_images(meta)
    emit_guest_crcs(meta)
    print(f"jpeg_bench: {len(rows)} rows, all gates passed")
    print(f"corpus: {len(corpus_files)} files, total sha256 {total}")
    print(f"wrote {OUT_DIR / 'jpeg_bench.json'}, jpeg_bench.csv, "
          f"{IMAGES_HDR.name}, {CRC_HDR.name}")
    for name in GUEST_FILES:
        for key in ("rgb565", "rgb888", "rgba8888", "gray"):
            print(f"  guest_ref_{name}_fmt{key}: "
                  f"{meta[f'guest_ref_{name}_fmt{key}']}")
        for s in (2, 4, 8):
            print(f"  guest_ref_{name}_scaled{s}: "
                  f"{meta[f'guest_ref_{name}_scaled{s}']}")
    return payload


if __name__ == "__main__":
    main()
