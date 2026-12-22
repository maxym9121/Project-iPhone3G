"""Stage 1.2h-2: census of ARMv6 media/DSP instructions across the
original 8C148 system binaries.

Scans every __text section of (a) the 124 complete images in the dyld
shared cache and (b) every Mach-O in the extracted root filesystem
tree, decoding with capstone and counting the ARMv6 media/DSP
extension plus VFP instructions. Literal pools inside __text carry no
data-in-code tables in these old binaries, so undecodable words are
counted as data and skipped; media counts are presence/density
evidence, not a formal ISA audit.

Output: out/research/dsp_audit.json (+.csv rows per image).
"""
import argparse
import csv
import json
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "native"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import capstone
from image32 import Image, cache_index

from apple_baseline import MEDIA, VFP_PREFIXES, classify

FOCUS = ["WebCore", "Accelerate", "libvDSP", "CoreText", "AVFoundation",
         "CoreGraphics", "ImageIO", "QuartzCore"]


def census_image(img, cache):
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    census = Counter()
    words = 0
    data_words = 0
    text = [(a, n, o) for k, (a, n, o, f) in img.sections.items()
            if f & 0x80000400 and k.endswith("__text")]
    for a, n, o in text:
        for i in range(o, min(o + n, len(img.b)) - 3, 4):
            words += 1
            ins = next(md.disasm(img.b[i:i + 4], a + (i - o)), None)
            if ins is None or ins.size != 4:
                data_words += 1
                continue
            census[ins.mnemonic] += 1
    media = {m: c for m, c in census.items() if classify(m) == "armv6_media"}
    vfp = {m: c for m, c in census.items() if classify(m) == "vfp"}
    return dict(text_words=words, data_words=data_words,
                instructions=sum(census.values()),
                media=media, vfp=vfp,
                truncated=cache and img.truncated)


def cache_images(cache_path):
    b = cache_path.read_bytes()
    idx = cache_index(b)
    for name, off in sorted(idx.items()):
        try:
            img = Image(b, off, cache=True)
        except Exception as err:  # stale/garbage entries
            yield name, None, str(err)
            continue
        yield name, img, None


def tree_images(root):
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        with path.open("rb") as f:
            if f.read(4) not in (bytes.fromhex("cefaedfe"),
                                 bytes.fromhex("cafebabe")):
                continue
        try:
            yield "/" + path.relative_to(root).as_posix(), \
                Image(path.read_bytes()), None
        except Exception as err:
            yield "/" + path.relative_to(root).as_posix(), None, str(err)


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("cache", nargs="?", type=Path,
                     default=Path(".local/dyld_shared_cache_armv6"))
    cli.add_argument("root", nargs="?", type=Path,
                     default=Path(".local/root"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/dsp_audit.json"))
    args = cli.parse_args()
    rows = []
    errors = []
    for name, img, err in cache_images(args.cache):
        if err is not None:
            errors.append(dict(source="cache", image=name, error=err))
            continue
        r = census_image(img, cache=True)
        rows.append(dict(source="cache", image=name, **r))
    for name, img, err in tree_images(args.root):
        if err is not None:
            errors.append(dict(source="tree", image=name, error=err))
            continue
        r = census_image(img, cache=False)
        rows.append(dict(source="tree", image=name, **r))

    for row in rows:
        row["media_total"] = sum(row["media"].values())
        row["vfp_total"] = sum(row["vfp"].values())
    rows.sort(key=lambda r: -r["media_total"])

    payload = dict(
        stage="1.2h-2",
        platform="static_analysis_of_apple_binaries_not_a_device_measurement",
        generated_at=datetime.now(timezone.utc).isoformat(),
        methodology="capstone decode of __text; undecodable words counted "
                    "as data (no data-in-code tables in these binaries); "
                    "media counts are presence/density evidence",
        images=len(rows), errors=errors[:40],
        focus={name: next((r for r in rows if name in r["image"]), None)
               for name in FOCUS},
        results=rows,
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, indent=2))
    fields = ["source", "image", "text_words", "data_words", "instructions",
              "media_total", "vfp_total"]
    with args.out.with_suffix(".csv").open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, extrasaction="ignore")
        w.writeheader()
        w.writerows(rows)
    print(f"dsp_audit: {len(rows)} images scanned, {len(errors)} parse errors")
    top = rows[:8]
    for r in top:
        print(f"  {r['media_total']:6d} media  {r['image'][:70]}")
    print("focus:")
    for name, r in payload["focus"].items():
        if r:
            print(f"  {name}: media={r['media_total']} vfp={r['vfp_total']} "
                  f"({', '.join(sorted(r['media']))})")
        else:
            print(f"  {name}: NOT PRESENT in image set")


if __name__ == "__main__":
    main()
