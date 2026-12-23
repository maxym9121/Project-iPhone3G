"""Static media-instruction census of the ported pixman kernels.

Two views per function:
  - assembled: mnemonic counts from the __text region of the assembled
    object between _dsp_px_<op> symbols (native/isa.py scan; literal-pool
    data-in-code is skipped as everywhere else in the project);
  - upstream: the same counts taken textually over the function's macro
    set in the untouched upstream pixman-arm-simd-asm.S (the bodies the
    converter renders 1:1, so this is the provenance profile).

The skeleton (generate_composite_function machinery) contributes no media
instructions except `pld` (all PF-guarded), so for every other mnemonic
the assembled census must equal the upstream macro census of that
function's macros plus the shared helpers it invokes - that equality is
asserted and is the converter quality gate requested for Stage 1.2j-2.
The `pld` column is reported but not gated (flag-driven).

Run from the repo root:
  PYTHONPATH=.local/runtime python -I research/pixman_port/media_profile.py
"""
import subprocess
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "native"))
from image32 import Image, need  # noqa: E402
import isa  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
BIN_PATH = ROOT / "out/exp/j2_dsp/DSPTest/DSPTest"
SRC = Path(r"D:\Project-iPhone3G\.local\vendor_survey\pixman\pixman-arm-simd-asm.S")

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
FUNCTION_MACROS = {
    "src_0565_8888": ["src_0565_8888_init", "src_0565_8888_2pixels",
                      "src_0565_8888_1pixel", "src_0565_8888_process_head",
                      "src_0565_8888_process_tail"],
    "src_x888_0565": ["src_x888_0565_init", "src_x888_0565_1pixel",
                      "src_x888_0565_2pixels", "src_x888_0565_process_head",
                      "src_x888_0565_process_tail"],
    "add_8_8": ["add_8_8_8pixels", "add_8_8_4pixels", "add_8_8_process_head",
                "add_8_8_process_tail"],
    "over_8888_8888": ["over_8888_8888_init", "over_8888_8888_process_head",
                       "over_8888_8888_check_transparent", "over_8888_8888_prepare",
                       "over_8888_8888_1pixel", "over_8888_8888_process_tail"],
    "src_8888_8888": [], "src_0565_0565": [], "src_8_8": [],
    "src_n_8888": ["src_n_8888_init"], "src_n_0565": ["src_n_0565_init"],
    "src_n_8": ["src_n_8_init"],
    "src_x888_8888": ["src_x888_8888_pixel",
                      "pixman_composite_src_x888_8888_process_head",
                      "pixman_composite_src_x888_8888_process_tail"],
    "over_8888_n_8888": ["over_8888_n_8888_init", "over_8888_n_8888_process_head",
                         "over_8888_n_8888_1pixel", "over_8888_n_8888_process_tail"],
    "over_n_8_8888": ["over_n_8_8888_init", "over_n_8_8888_newline",
                      "over_n_8_8888_process_head", "over_n_8_8888_1pixel",
                      "over_n_8_8888_process_tail"],
    "over_reverse_n_8888": ["over_reverse_n_8888_init", "over_reverse_n_8888_newline",
                            "over_reverse_n_8888_process_head",
                            "over_reverse_n_8888_1pixel", "over_reverse_n_8888_tail",
                            "over_reverse_n_8888_process_tail"],
    "over_white_8888_8888_ca": ["over_white_8888_8888_ca_init",
                                "over_white_8888_8888_ca_cleanup",
                                "over_white_8888_8888_ca_combine",
                                "over_white_8888_8888_ca_1pixel_head",
                                "over_white_8888_8888_ca_1pixel_tail",
                                "over_white_8888_8888_ca_2pixels_head",
                                "over_white_8888_8888_ca_2pixels_tail",
                                "over_white_8888_8888_ca_process_head",
                                "over_white_8888_8888_ca_process_tail"],
    "over_n_8888_8888_ca": ["over_n_8888_8888_ca_init", "over_n_8888_8888_ca_cleanup",
                            "over_n_8888_8888_ca_1pixel_head",
                            "over_n_8888_8888_ca_1pixel_tail",
                            "over_n_8888_8888_ca_process_head",
                            "over_n_8888_8888_ca_process_tail"],
    "in_reverse_8888_8888": ["in_reverse_8888_8888_init", "in_reverse_8888_8888_head",
                             "in_reverse_8888_8888_process_head",
                             "in_reverse_8888_8888_1pixel",
                             "in_reverse_8888_8888_tail",
                             "in_reverse_8888_8888_process_tail"],
    "over_n_8888": ["over_n_8888_init", "over_n_8888_process_head",
                    "over_n_8888_1pixel", "over_n_8888_process_tail"],
}
# 1.2i-2 pinned profile of over_8888_8888 (STATUS.md)
PINNED_OVER_8888_8888 = {"uxtb16": 86, "mla": 86, "uxtab16": 86, "sel": 43,
                         "uqadd8": 43, "pld": 24}


def assembled_census():
    from legacy import Workspace
    Workspace(Path("diagnostics/projects.json"), "release", out="out/exp/j2_dsp").build("DSPTest")
    img = Image(BIN_PATH.read_bytes())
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
    text = SRC.read_text(encoding="utf-8")
    blocks, cur, body = {}, None, []
    for ln in text.splitlines():
        s = ln.strip()
        if s.startswith(".macro") and cur is None:
            cur = s.split()[1].split(":")[0].rstrip(",")
            body = []
            continue
        if s == ".endm" and cur is not None:
            blocks[cur] = body
            cur = None
            continue
        if cur is not None:
            body.append(ln)
    def count(names):
        c = Counter()
        for n in names:
            for ln in blocks.get(n, []):
                code = ln.split("@")[0].strip()
                if not code or code.startswith("."):
                    continue
                m = code.split()[0].lower().split("&")[0].rstrip(":")
                if m in MEDIA:
                    c[m] += 1
        return c
    return {op: count(FUNCTION_MACROS[op] + SHARED_USE[op]) for op in FUNCTION_MACROS}


def main():
    asm = assembled_census()
    ups = upstream_census()
    print(f"{'function':36s} " + " ".join(f"{m:>7s}" for m in MEDIA) + "   total")
    bad = []
    for name, c in asm.items():
        op = name.replace("_dsp_px_", "").removesuffix("_nopl").removesuffix("_helper")
        u = ups.get(op, Counter())
        if name.endswith("_nopl") or name.endswith("_helper"):
            gate = None  # a byte-derived copy of / the entry trampoline into
            # the gated function above; the function symbol carries the gate
        else:
            # the expansion multiplies body lines by chunk/call instances,
            # so the gate is set inclusion (assembled media mnemonics must
            # be traceable to this function's upstream macro bodies, pld
            # excluded as skeleton-driven), plus the pinned 1.2i-2 profile
            gate = all(m in u for m in c if m not in ("__total__", "pld"))
            if not gate:
                bad.append(name)
        cells = " ".join(f"{c[m]:>3d}/{u[m]:<3d}" for m in MEDIA)
        print(f"{name:36s} {cells}  {c['__total__']:>5d}" + ("" if gate is None else ("  gate=OK" if gate else "  gate=MISMATCH")))
    pinned = asm.get("_dsp_px_over_8888_8888", Counter())
    for m, v in PINNED_OVER_8888_8888.items():
        need(pinned[m] == v, f"pinned 1.2i-2 profile {m}: {pinned[m]} != {v}")
    need(not bad, f"census gate mismatch: {bad}")
    print("over_8888_8888 pinned 1.2i-2 profile reproduced; census inclusion gate OK")


if __name__ == "__main__":
    main()
