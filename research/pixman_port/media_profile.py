"""Static media-instruction census of the ported pixman kernels.

Two views per function:
  - assembled: mnemonic counts from the __text region of the assembled
    object between _dsp_px_<op> symbols (native/isa.py scan; literal-pool
    data-in-code is skipped as everywhere else in the project);
  - upstream: the same counts taken textually over the function's macro
    set in the untouched upstream pixman-arm-simd-asm.S (the bodies the
    converter renders 1:1, so this is the provenance profile).

Require matching mnemonic sets except for skeleton-driven pld. Expansion
counts depend on chunk widths and macro calls. Also check the pinned
1.2i-2 histogram and require each no-prefetch twin to keep the original
media histogram and eliminate all pld instructions.

Run from the repo root with PYTHONPATH=.local/runtime:
  python research/pixman_port/media_profile.py
"""
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "native"))
from image32 import Image, need  # noqa: E402
import isa  # noqa: E402

from convert_pixman import (FUNCTIONS, SRC, check_generated, parse_macros,
                            read_upstream, strip_comments)

MEDIA = ("uxtb16", "uxtab16", "uxtab", "uxtb", "mla", "mul", "sel",
         "uqadd8", "uadd8", "uqsub8", "uqadd16", "pkhtb", "pkhbt",
         "smlatt", "smlabb", "smlatb", "smlabt", "smlad", "smulbb",
         "smultt", "ssat", "usat", "rev16", "usada8", "pld")

# shared helper macros each function's expansion invokes (beyond its own
# macro set); matches convert_pixman.py FUNCTIONS/SHARED definitions
SHARED_USE = {
    "src_8888_8888": ["blit_init", "blit_process_head", "blit_inner_loop"],
    "src_0565_0565": ["blit_init", "blit_process_head", "blit_inner_loop"],
    "src_8_8": ["blit_init", "blit_process_head", "blit_inner_loop"],
    "src_n_8888": ["fill_process_tail"], "src_n_0565": ["fill_process_tail"],
    "src_n_8": ["fill_process_tail"],
    "over_8888_n_8888": ["mul_8888_8", "over_8888_8888_check_transparent"],
    "over_n_8_8888": ["mul_8888_8"], "over_reverse_n_8888": [],
    "over_white_8888_8888_ca": [], "over_n_8888_8888_ca": ["mul_8888_8"],
    "in_reverse_8888_8888": [], "over_n_8888": ["mul_8888_8"],
    "src_0565_8888": [], "src_x888_0565": [], "add_8_8": [],
    "src_x888_8888": [], "over_8888_8888": [],
}
# 1.2i-2 pinned profile of over_8888_8888 (STATUS.md)
PINNED_OVER_8888_8888 = {"uxtb16": 86, "mla": 86, "uxtab16": 86, "sel": 43,
                         "uqadd8": 43, "pld": 24}


def assembled_census(path):
    img = Image(path.read_bytes())
    listing = isa.scan(img)
    # A32 kernels only: the C references share the _dsp_px_ prefix with a
    # _c suffix (and dsp_* kernels are named differently and excluded too)
    fns = {n: v[0] for n, v in img.syms.items()
           if n.startswith("_dsp_px") and not n.endswith("_c")}
    order = sorted(fns.items(), key=lambda kv: kv[1])
    text_end = img.sections["__text"][0] + img.sections["__text"][1]
    out = {}
    for i, (name, addr) in enumerate(order):
        end = order[i + 1][1] if i + 1 < len(order) else text_end
        c = Counter()
        for va, ins in listing.items():
            if addr <= va < end:
                m = ins.mnemonic
                if m in MEDIA:
                    c[m] += 1
                c["__total__"] += 1
        out[name] = c
    return out


def upstream_census():
    blocks = parse_macros(strip_comments(read_upstream(SRC)))

    def count(names):
        c = Counter()
        for n in names:
            for ln in blocks[n][1]:
                code = ln.split("@")[0].strip()
                if not code or code.startswith("."):
                    continue
                m = code.split()[0].lower().split("&")[0].rstrip(":")
                if m in MEDIA:
                    c[m] += 1
        return c
    return {op: count(macros + SHARED_USE[op]) for op, _, _, _, macros, _ in FUNCTIONS}


def probe_patterns(path):
    """Distinguish transparent runs from interleaved pixels at equal coverage."""
    from guest_metrics import Meter
    from tests_dsp import A, D, PAGE, PX_SYMBOL, px_expected
    meter = Meter(path)
    for base in (A, D):
        meter.cpu.mem_map(base, PAGE)
    w = 320
    zero = bytes(4)
    opaque = bytes.fromhex("214389ff")
    dst = bytes.fromhex("11347880") * w
    patterns = {"empty": zero * w, "opaque": opaque * w,
                "runs": zero * (w // 2) + opaque * (w // 2),
                "mixed": (zero + opaque) * (w // 2)}
    op = "px_over_8888_8888"
    print("Unicorn, 320px OVER: pattern variant hooks passed read_B written_B")
    for name, src in patterns.items():
        expected = px_expected(op, src, dst, w, 1, w, w)
        meter.cpu.mem_write(A, src)
        for variant, suffix in PX_SYMBOL.items():
            meter.cpu.mem_write(D, dst)
            meter.call(f"_dsp_{op}{suffix}", (w, 1, D, w, A, w),
                       [(A, A + len(src), False), (D, D + len(dst), True)])
            need(meter.cpu.mem_read(D, len(dst)) == expected, f"{variant}/{name}")
            row = meter.metrics()
            print(name, variant, row["code_hooks"], row["predicate_passed"],
                  row["data_read_bytes"], row["data_written_bytes"])


def main():
    from legacy import Workspace
    check_generated()
    workspace = Workspace(Path("diagnostics/projects.json"), "release", out="out/exp/j2_dsp/census")
    path = workspace.build("DSPTest")
    asm = assembled_census(path)
    ups = upstream_census()
    expected = {name for _, _, name, _, _, _ in FUNCTIONS}
    expected.update(name + "_nopl" for _, _, name, _, _, twin in FUNCTIONS if twin)
    expected.add("_dsp_px_over_n_8888_8888_ca")
    need(set(asm) == expected, f"unexpected kernel set: {set(asm) ^ expected}")
    dispatch = "_dsp_px_over_n_8888_8888_ca"
    need(asm[dispatch]["__total__"] == 3, "CA dispatcher size")
    asm[dispatch].update(asm.pop(dispatch + "_helper"))
    print(f"{'function':36s} " + " ".join(f"{m:>7s}" for m in MEDIA) + "   total")
    bad = []
    for name, c in asm.items():
        op = name.removeprefix("_dsp_px_").removesuffix("_nopl")
        u = ups[op]
        gate = (set(c) - {"__total__", "pld"}) == (set(u) - {"pld"})
        if name.endswith("_nopl"):
            base = asm[name.removesuffix("_nopl")]
            gate &= not c["pld"] and base["pld"] > 0
            gate &= all(c[m] == base[m] for m in MEDIA if m != "pld")
        if not gate:
            bad.append(name)
        cells = " ".join(f"{c[m]:>3d}/{u[m]:<3d}" for m in MEDIA)
        print(f"{name:36s} {cells}  {c['__total__']:>5d}" + ("  gate=OK" if gate else "  gate=MISMATCH"))
    pinned = asm.get("_dsp_px_over_8888_8888", Counter())
    for m, v in PINNED_OVER_8888_8888.items():
        need(pinned[m] == v, f"pinned 1.2i-2 profile {m}: {pinned[m]} != {v}")
    need(not bad, f"census gate mismatch: {bad}")
    print("over_8888_8888 pinned 1.2i-2 profile reproduced; census equality gate OK")
    probe_patterns(path)


if __name__ == "__main__":
    main()
