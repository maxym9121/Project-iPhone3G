"""Stage 1.2h-2: static baseline of Apple's own ARMv6 implementations.

Analyzes the statically linked libc subset inside /usr/lib/dyld
(dyld-179.7, the copy shipped in the 8C148 root filesystem): the
memcpy/memmove/memset/strlen/strcmp family and the dyld allocator
(malloc/free). For every target function this tool records

  * exact address and byte size (next-symbol bound),
  * full capstone instruction census (mnemonic -> count),
  * the ARMv6 media/DSP and VFP instructions it contains,
  * an instruction listing (written to out/research/disasm/, which is
    gitignored -- Apple binary text never enters the repository).

No Apple binary content is embedded in this file or in committed
reports; only derived statistics are published.
"""
import argparse
import json
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "native"))
import capstone
from image32 import Image, need

TARGETS = ["_memcpy", "_memmove", "_memset", "_strlen", "_strcmp",
           "_strncmp", "_strlcpy", "_bcopy", "_malloc", "_free"]

# ARMv6 media/DSP extension (parallel arithmetic, SIMD-style multiplies,
# saturating ops, packing, extends, reversals) + VFP2 instructions.
MEDIA = {
    "usad8", "usada8", "smlad", "smladx", "smlsd", "smlsdx", "smuad",
    "smuadx", "smulbb", "smultt", "smultb", "smulbt", "smlabb", "smlabt",
    "smlatb", "smlatt", "smlawb", "smlawt", "smulwb", "smulwt",
    "uqadd8", "uqadd16", "uqsub8", "uqsub16", "uqasx", "uqsax",
    "sqadd8", "sqadd16", "sqsub8", "sqsub16", "uadd8", "uadd16",
    "usub8", "usub16", "sasx", "ssax", "uasx", "usax",
    "pkhbt", "pkhtb", "sel", "ssat", "usat", "rev", "rev16", "revsh",
    "uxtb", "uxth", "sxtb", "sxth", "uxtah", "sxtah", "uxtab", "uxtab16",
    "qadd", "qsub", "qdadd", "qdsub", "qadd8", "pld",
}
VFP_PREFIXES = ("vadd", "vsub", "vmul", "vdiv", "vmla", "vmls", "vnmla",
                "vnmls", "vnmul", "vabs", "vneg", "vsqrt", "vcmp", "vcvt",
                "vldr", "vstr", "vpush", "vpop", "vldm", "vstm", "vmov",
                "vrint", "vmax", "vmin", "vfma")


def classify(mnemonic):
    if mnemonic in MEDIA:
        return "armv6_media"
    if mnemonic.startswith(VFP_PREFIXES):
        return "vfp"
    return None


def function_ranges(img, names):
    """name -> (start, end) bounded by the next DISTINCT symbol value
    (aliases such as _memcpy==_memmove share one range)."""
    values = sorted({v for v, d, t in img.syms.values()})
    syms = {n: v for n, (v, d, t) in img.syms.items()}
    out = {}
    for n in names:
        if n not in syms:
            continue
        v = syms[n]
        nxt = next((u for u in values if u > v), v + 4096)
        out[n] = (v, nxt)
    return out


def disassemble(img, start, end):
    """Decode [start, end) with capstone; skip undecodable words
    (literal pools in these binaries carry no data-in-code tables)."""
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    listing = []
    census = Counter()
    undecoded = 0
    for va in range(start, end, 4):
        off = img.offset(va)
        raw = img.b[off:off + 4]
        if len(raw) < 4:
            break
        ins = next(md.disasm(raw, va), None)
        if ins is None or ins.size != 4:
            undecoded += 1
            listing.append((va, raw.hex(), "<data>"))
            continue
        census[ins.mnemonic] += 1
        listing.append((va, raw.hex(), f"{ins.mnemonic} {ins.op_str}"))
    return census, undecoded, listing


def analyze_dyld(path, out_dir):
    img = Image(path.read_bytes())
    need(img.kind == 7, "expected the dyld linker image")
    ranges = function_ranges(img, set(TARGETS))
    missing = [t for t in TARGETS if t not in ranges]
    need(not missing, f"missing targets {missing}")
    disasm_dir = out_dir / "disasm"
    disasm_dir.mkdir(parents=True, exist_ok=True)
    report = {}
    for name in TARGETS:
        start, end = ranges[name]
        census, undecoded, listing = disassemble(img, start, end)
        media = {m: c for m, c in census.items() if classify(m)}
        report[name] = dict(
            address=start, bytes=end - start,
            instructions=sum(census.values()),
            undecoded_words=undecoded,
            census=dict(sorted(census.items())),
            armv6_media=media,
            vfp_instructions={m: c for m, c in census.items()
                              if classify(m) == "vfp"},
        )
        with (disasm_dir / f"{name.lstrip('_')}.txt").open("w") as f:
            f.write(f"{name} {start:#x}..{end:#x} ({end-start} bytes)\n")
            for va, raw, text in listing:
                f.write(f"{va:08x}  {raw}  {text}\n")
    return img, report


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("dyld", nargs="?", type=Path,
                     default=Path(".local/root/usr/lib/dyld"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/apple_impl.json"))
    args = cli.parse_args()
    out_dir = args.out.parent
    img, report = analyze_dyld(args.dyld, out_dir)
    payload = dict(
        stage="1.2h-2",
        source="/usr/lib/dyld (dyld-179.7 static libc subset, 8C148)",
        platform="static_analysis_of_apple_binary_not_a_device_measurement",
        generated_at=datetime.now(timezone.utc).isoformat(),
        image=dict(kind=img.kind, bytes=len(img.b),
                   segments=[(hex(a), hex(sz)) for a, _, sz, _ in img.segs]),
        functions=report,
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, indent=2))
    for name, fn in report.items():
        print(f"{name}: {fn['bytes']}B {fn['instructions']} ins "
              f"({fn['undecoded_words']} data words) "
              f"media={sum(fn['armv6_media'].values())}")
    print(f"wrote {args.out} and disasm listing in {out_dir / 'disasm'}")


if __name__ == "__main__":
    main()
