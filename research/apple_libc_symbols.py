"""Stage 1.2h verification: full symbol basis of the static libc subset
inside /usr/lib/dyld (dyld-179.7, 8C148).

Stage 1.2h measured only 7-10 hand-picked functions.  This pass decodes
EVERY LC_SYMTAB symbol that lands in an executable section, bounding
each by the next distinct symbol value, and records per symbol

  * address, byte size, capstone instruction count, undecodable words
    (literal pools carry no data-in-code tables in these binaries),
  * a mini-census: pld preload count, ldm/stm multi-register totals,
    ARMv6 media/DSP and VFP instruction totals.

The goal is a candidate list for future Apple-vs-ours comparisons
(memcmp/strncpy/bcopy/memchr and the compiler-rt integer helpers), not
an ISA audit.  Output is derived statistics only -- no Apple binary text
is written to the repository.
"""
import argparse
import json
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "native"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import capstone
from image32 import Image, need
from apple_baseline import classify

# Names already measured in stage 1.2h (apple_baseline.TARGETS); the new
# basis is interesting exactly where it goes beyond this set.
MEASURED_1_2H = {"_memcpy", "_memmove", "_memset", "_strlen", "_strcmp",
                 "_strncmp", "_strlcpy", "_bcopy", "_malloc", "_free"}

N_SECT = 0xE
N_EXT = 0x1


def text_sections(img):
    """[(addr, size)] of executable __text sections."""
    return sorted((a, n) for k, (a, n, _o, f) in img.sections.items()
                  if f & 0x80000400 and k.endswith("__text"))


def defined_code_symbols(img):
    """name -> value for N_SECT symbols whose value falls in __text."""
    spans = text_sections(img)
    out = {}
    for name, (val, desc, t) in img.syms.items():
        if val == 0 or t & 0xE != N_SECT:
            continue
        if not any(a <= val < a + n for a, n in spans):
            continue
        out[name] = val
    return out


def symbol_records(img, syms):
    """One record per distinct value; each bounded by the next distinct
    symbol value (aliases share the range), the last one bounded by the
    end of its __text section."""
    spans = text_sections(img)
    values = sorted(set(syms.values()))
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    records = []
    for i, v in enumerate(values):
        nxt = values[i + 1] if i + 1 < len(values) else None
        if nxt is None:
            nxt = max(a + n for a, n in spans if a <= v < a + n)
        names = sorted(n for n, val in syms.items() if val == v)
        external = [n for n in names if img.syms[n][2] & N_EXT]
        census = Counter()
        undecoded = 0
        for va in range(v, nxt, 4):
            off = img.offset(va)
            raw = img.b[off:off + 4]
            if len(raw) < 4:
                break
            ins = next(md.disasm(raw, va), None)
            if ins is None or ins.size != 4:
                undecoded += 1
                continue
            census[ins.mnemonic] += 1
        media = {m: c for m, c in census.items() if classify(m) == "armv6_media"}
        vfp = {m: c for m, c in census.items() if classify(m) == "vfp"}
        records.append(dict(
            names=names,
            primary=(external or names)[0],
            external=bool(external),
            aliases=len(names),
            address=v, bytes=nxt - v,
            instructions=sum(census.values()),
            undecoded_words=undecoded,
            pld=census.get("pld", 0),
            ldm_total=sum(c for m, c in census.items() if m.startswith("ldm")),
            stm_total=sum(c for m, c in census.items() if m.startswith("stm")),
            media=media,
            media_total=sum(media.values()),
            vfp=vfp,
            vfp_total=sum(vfp.values()),
            measured_in_1_2h=bool(set(names) & MEASURED_1_2H),
        ))
    return records


def build(dyld_path):
    """Analyze one dyld image; returns the full payload dict (minus the
    timestamp), so tests can recompute the basis without touching JSON."""
    img = Image(Path(dyld_path).read_bytes())
    need(img.kind == 7, "expected the dyld linker image")
    code = defined_code_symbols(img)
    records = symbol_records(img, code)
    summary = dict(
        symtab_symbols=len(img.syms),
        defined_sect_symbols=sum(1 for _n, (_v, _d, t) in img.syms.items()
                                 if t & 0xE == N_SECT),
        code_symbol_values=len(records),
        code_symbol_names=len(code),
        alias_names=len(code) - len(records),
        text_bytes=sum(n for _a, n in text_sections(img)),
        text_sections=[dict(address=hex(a), bytes=n) for a, n in text_sections(img)],
        instructions=sum(r["instructions"] for r in records),
        undecoded_words=sum(r["undecoded_words"] for r in records),
        pld_total=sum(r["pld"] for r in records),
        ldm_total=sum(r["ldm_total"] for r in records),
        stm_total=sum(r["stm_total"] for r in records),
        media_total=sum(r["media_total"] for r in records),
        vfp_total=sum(r["vfp_total"] for r in records),
        measured_in_1_2h=sum(1 for r in records if r["measured_in_1_2h"]),
        candidates=len(records) - sum(1 for r in records
                                      if r["measured_in_1_2h"]),
    )
    payload = dict(
        stage="1.2h-verify",
        platform="static_analysis_of_apple_binary_not_a_device_measurement",
        generated_at=datetime.now(timezone.utc).isoformat(),
        source="/usr/lib/dyld (dyld-179.7 static libc subset, 8C148)",
        source_path=str(dyld_path),
        summary=summary,
        symbols=records,
    )
    return payload


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("dyld", nargs="?", type=Path,
                     default=Path(".local/root/usr/lib/dyld"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/verify/dyld_libc_symbols.json"))
    args = cli.parse_args()
    if not args.dyld.is_file():
        print("apple_libc_symbols: SKIP - extracted dyld not present")
        return 0
    payload = build(args.dyld)
    summary = payload["summary"]
    records = payload["symbols"]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, indent=2))
    print(f"dyld libc symbols: {summary['code_symbol_names']} names on "
          f"{summary['code_symbol_values']} values "
          f"({summary['candidates']} new candidates), "
          f"{summary['instructions']} instructions, "
          f"pld={summary['pld_total']} ldm={summary['ldm_total']} "
          f"stm={summary['stm_total']} media={summary['media_total']} "
          f"vfp={summary['vfp_total']}")
    for r in records:
        if r["measured_in_1_2h"]:
            continue
        flags = []
        if r["pld"]:
            flags.append(f"pld={r['pld']}")
        if r["ldm_total"]:
            flags.append(f"ldm={r['ldm_total']}")
        if r["stm_total"]:
            flags.append(f"stm={r['stm_total']}")
        if r["media_total"]:
            flags.append(f"media={r['media_total']}")
        if r["vfp_total"]:
            flags.append(f"vfp={r['vfp_total']}")
        print(f"  {r['primary']:<24} {r['address']:#x} {r['bytes']:>5}B "
              f"{r['instructions']:>4} ins {' '.join(flags)}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
