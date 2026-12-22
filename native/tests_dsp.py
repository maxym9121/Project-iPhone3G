"""Checked ARM1176 image/audio kernels and guest work counters.

Covers the research/dsp.c kernel set and the ported pixman ARMv6 composite
kernels (research/dspvfp_px.s, first pass: src_0565_8888, src_x888_0565,
add_8_8, over_8888_8888). Every variant is run in the guest under the
ISA-auditing Meter: the C reference ("c"), the A32 kernel ("a32") and the
inline path ("intrinsic") must all reproduce the Python model byte-exactly.
Counters are code/predicate/memory hooks in Unicorn ARM1176, not cycles and
not iPhone measurements.
"""
import argparse
import random
import sys
import unittest
from pathlib import Path
from struct import iter_unpack

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

PAGE = 4096
A, B, D = 0x6101000, 0x6111000, 0x6121000
VARIANTS = {"sad8": ("c", "intrinsic", "a32"),
            **dict.fromkeys(("blend_rgba", "swap_rb", "dot16", "rgb565", "sat8"), ("c", "a32")),
            **dict.fromkeys(("px_src_0565_8888", "px_src_x888_0565", "px_add_8_8", "px_over_8888_8888"), ("c", "a32"))}
UNIT = {"sad8": 1, "dot16": 2, "blend_rgba": 4, "swap_rb": 4, "rgb565": 2, "sat8": 1,
        "px_src_0565_8888": 2, "px_src_x888_0565": 4, "px_add_8_8": 1, "px_over_8888_8888": 4}
OUTPUT_UNIT = {"blend_rgba": 4, "swap_rb": 4, "rgb565": 4, "sat8": 1,
               "px_src_0565_8888": 4, "px_src_x888_0565": 2, "px_add_8_8": 1, "px_over_8888_8888": 4}
ONE_INPUT = {"swap_rb", "rgb565", "px_src_0565_8888", "px_src_x888_0565"}
PX_INPLACE = {"px_add_8_8", "px_over_8888_8888"}
CANON_OFF = {"px_src_0565_8888": (0, 4), "px_src_x888_0565": (0, 4),
             "px_add_8_8": (0, 1), "px_over_8888_8888": (0, 4)}
# element byte widths -> byte offsets that cover the alignment classes
SRC_OFF = {1: (0, 1, 2, 3), 2: (0, 2), 4: (0, 4)}
DST_OFF = {1: (0, 1, 2, 3), 2: (0, 2, 4, 6), 4: (0, 4, 8, 12, 16)}
# the A32 kernel symbols keep the pixman-style name (no variant suffix)
PX_SYMBOL = {"c": "_c", "a32": ""}


def px_expected(op, x, y, w, h, src_stride, dst_stride):
    """Python model of the four pixman kernels (exact rounding/saturation
    semantics, see research/dspvfp_px.c)."""
    unit, out_unit = UNIT[op], OUTPUT_UNIT[op]
    total = (h - 1) * dst_stride * out_unit + w * out_unit
    # the kernels write exactly w pixels per row; row padding keeps the
    # initial destination content
    d = bytearray(y[:total])
    for r in range(h):
        row = x[r * src_stride * unit:][:w * unit]
        base = r * dst_stride * out_unit
        for i in range(w):
            sb = row[i * unit:(i + 1) * unit]
            o = base + i * out_unit
            if op == "px_src_0565_8888":
                v = sb[0] | sb[1] << 8
                r8, g8, b8 = v >> 11, (v >> 5) & 63, v & 31
                d[o:o + 4] = (0xFF000000 | (r8 * 8 + r8 // 4) << 16 | (g8 * 4 + g8 // 16) << 8 | b8 * 8 + b8 // 4).to_bytes(4, "little")
            elif op == "px_src_x888_0565":
                v = int.from_bytes(sb, "little")
                d[o:o + 2] = ((v >> 19 & 31) << 11 | (v >> 10 & 63) << 5 | (v >> 3 & 31)).to_bytes(2, "little")
            elif op == "px_add_8_8":
                d[o] = min(255, d[o] + sb[0])
            else:  # px_over_8888_8888
                v = int.from_bytes(sb, "little")
                if v:
                    m = 255 - (v >> 24)
                    for j in range(4):
                        lane = d[o + j] * m + 128
                        d[o + j] = min(255, (v >> (8 * j) & 255) + (lane + (lane >> 8) >> 8))
    return bytes(d)


def px_input(op, n, extreme):
    rng = random.Random(90210 + n + len(op))
    x = rng.randbytes(n)
    if extreme:
        if op == "px_src_0565_8888":
            pat = b"\x00\x00\x1f\x00\xe0\x07\xff\xff"      # g/b min/max rows
        elif op == "px_add_8_8":
            pat = b"\xff\x00\x80\x7f"                      # saturating pairs
        else:  # x888/over: zero skip, opaque, luminous alpha 0, mixed alpha
            pat = b"\x00\x00\x00\x00\xff\xff\xff\xff\x30\x20\x10\x00\x01\x7f\xff\x80"
        x = pat * (n // len(pat)) + x[:n % len(pat)]
    return x


class DSPCalls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects.json"), config)
        w.verify("DSPTest")
        self.meter = Meter(w.dest("DSPTest"))
        self.cpu = self.meter.cpu
        for addr in (A, B, D):
            self.cpu.mem_map(addr, PAGE)

    def check(self, op, variant, n, offsets, *, alpha=128, extreme=False, in_place=False):
        unit = UNIT[op]
        length = n * unit
        output_length = n * OUTPUT_UNIT.get(op, 0)
        rng = random.Random(71243 + n)
        x, y = rng.randbytes(length), rng.randbytes(length)
        if extreme:
            x, y = (b"\x00\x80" * n, b"\x00\x80" * n) if op == "dot16" else (bytes(length), b"\xff" * length)
        s, t, d = (base + offset for base, offset in zip((A, B, D), offsets))
        buffer = b'\xa5' * PAGE
        self.cpu.mem_write(D, buffer)
        self.cpu.mem_write(s, x)
        if op not in ONE_INPUT:
            self.cpu.mem_write(t, y)
        if in_place:
            d = s
        bounds = [(s, s+length, in_place)]
        if op not in ONE_INPUT: bounds.append((t, t+length, False))
        if op == "sad8":
            args = (s, t, n)
            expected = sum(abs(a-b) for a,b in zip(x,y)) & 0xffffffff
        elif op == "dot16":
            args = (s, t, n)
            expected = sum(a*b for (a,), (b,) in zip(iter_unpack('<h', x), iter_unpack('<h', y))) & 0xffffffff
        else:
            if not in_place: bounds.append((d, d+output_length, True))
            if op == "blend_rgba":
                args = (d, s, t, n, alpha)
                a = alpha & 255
                output = bytes((p*a + q*(255-a) + 127)//255 for p,q in zip(x,y))
            elif op == "sat8":
                args = (d, s, t, n)
                output = bytes(min(p+q, 255) for p,q in zip(x,y))
            elif op == "rgb565":
                args = (d, s, n)
                output = bytearray()
                for (value,) in iter_unpack('<H', x):
                    r,g,b = value>>11, (value>>5)&63, value&31
                    output.extend((r*8+r//4, g*4+g//16, b*8+b//4, 255))
            else:
                args = (d, s, n)
                output = bytes(x[i^2] if not i&1 else x[i] for i in range(length))
            expected = d
        got, _ = self.meter.call(f"_dsp_{op}_{variant}", args, bounds)
        need(got == expected, f"{op}/{variant}: {got:#x} != {expected:#x}")
        if op in OUTPUT_UNIT:
            need(bytes(self.cpu.mem_read(d, output_length)) == output, f"{op}/{variant}: wrong bytes")
            if not in_place:
                p = d-D
                need(bytes(self.cpu.mem_read(D, PAGE)) == buffer[:p]+output+buffer[p+output_length:], "output canary")
        return self.meter.metrics()

    def check_px(self, op, variant, w, h, offsets, pads, *, extreme=False, in_place=False):
        """One 2D pixman case: (w, h, dst, dst_stride, src, src_stride) with
        independent source/destination byte offsets and row paddings."""
        unit, out_unit = UNIT[op], OUTPUT_UNIT[op]
        spad, dpad = pads
        src_stride, dst_stride = w + spad, w + dpad
        src_len = (h - 1) * src_stride * unit + w * unit
        dst_len = (h - 1) * dst_stride * out_unit + w * out_unit
        rng = random.Random(90210 + w + h * 1000 + spad + dpad * 10)
        x = px_input(op, src_len, extreme)
        y = rng.randbytes(dst_len)
        s = A + offsets[0]
        d = s if in_place else D + offsets[1]
        if in_place:
            y = x
        buffer = b'\xa5' * PAGE
        self.cpu.mem_write(D, buffer)
        self.cpu.mem_write(s, x)
        bounds = [(s, s + src_len, in_place)]
        if not in_place:
            self.cpu.mem_write(d, y)
            bounds.append((d, d + dst_len, True))
        suffix = PX_SYMBOL[variant]
        self.meter.call(f"_dsp_{op}{suffix}", (w, h, d, dst_stride, s, src_stride), bounds)
        expected = px_expected(op, x, y, w, h, src_stride, dst_stride)
        need(bytes(self.cpu.mem_read(d, dst_len)) == expected, f"{op}/{variant}: wrong bytes")
        if not in_place:
            p = d - D
            need(bytes(self.cpu.mem_read(D, PAGE)) == buffer[:p] + expected + buffer[p + dst_len:], "output canary")
        return self.meter.metrics()


class DSP(unittest.TestCase):
    def test_armv6_kernels(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = DSPCalls(config)
                for op, variants in VARIANTS.items():
                    if op.startswith("px_"):
                        continue  # 2D pixman matrix runs in test_pixman_kernels
                    unit = UNIT[op]
                    for variant in variants:
                        for n in (*range(10), 15, 16, 17, 63, 64, 255):
                            edge = PAGE - n*unit
                            out_edge = PAGE - n*OUTPUT_UNIT.get(op, unit)
                            shifted = (2,0,0) if op == "dot16" else (1,2,3)
                            cases = ((0,0,0), shifted, (edge,edge,out_edge))
                            for offsets in cases:
                                calls.check(op, variant, n, offsets)
                        for alpha in (0,1,127,128,254,255,511):
                            calls.check(op, variant, 9, (0,0,0), alpha=alpha, extreme=True)
                        if op == "swap_rb":
                            calls.check(op, variant, 9, (1,0,0), in_place=True)
                            calls.check(op, variant, 9, (0,0,0), in_place=True)

    def test_pixman_kernels(self):
        """Guard matrix for the ported pixman composites: widths around the
        narrow/medium/wide thresholds, multi-row strides, destination
        alignments, page-edge buffers, extreme pixels, in-place runs."""
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = DSPCalls(config)
                for op, variants in VARIANTS.items():
                    if not op.startswith("px_"):
                        continue
                    for variant in variants:
                        for w in (*range(10), 15, 16, 17, 63, 64, 255):
                            if w == 0 and op == "px_src_x888_0565":
                                # upstream precondition: pixman never invokes a
                                # fast path with an empty scanline; the narrow
                                # src_x888_0565 line-preload loop (src bpp >
                                # dst bpp) never terminates for w == 0
                                continue
                            for pads in ((0, 0), (1, 1), (3, 2)):
                                calls.check_px(op, variant, w, 1, CANON_OFF[op], pads)
                        for so in SRC_OFF[UNIT[op]]:
                            for do in DST_OFF[OUTPUT_UNIT[op]]:
                                calls.check_px(op, variant, 17, 1, (so, do), (0, 0))
                        for w in (7, 31, 63, 255):
                            for h in (2, 3):
                                for pads in ((0, 0), (3, 2)):
                                    calls.check_px(op, variant, w, h, CANON_OFF[op], pads)
                        calls.check_px(op, variant, 9, 2, CANON_OFF[op], (0, 0), extreme=True)
                        calls.check_px(op, variant, 16, 1, CANON_OFF[op], (0, 0), extreme=True)
                        edge = (PAGE - 64 * UNIT[op], PAGE - 64 * OUTPUT_UNIT[op])
                        if op in PX_INPLACE:
                            calls.check_px(op, variant, 64, 1, edge, (0, 0), extreme=True, in_place=True)
                            calls.check_px(op, variant, 17, 1, (1, 0), (0, 0), in_place=True)
                            calls.check_px(op, variant, 16, 2, (0, 0), (0, 0), in_place=True)
                        else:
                            calls.check_px(op, variant, 64, 1, edge, (0, 0), extreme=True)


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = DSPCalls("release")
    rows = []
    for op, variants in VARIANTS.items():
        if op.startswith("px_"):
            continue  # the 2D pixman branch below
        shifted = (2,0,0) if op == "dot16" else (1,2,3)
        for n in (0,1,4,16,64,256,1024):
            for mode, offsets in (("aligned", (0,0,0)), ("shifted", shifted)):
                if n == 1024 and OUTPUT_UNIT.get(op) == 4 and mode == "shifted": continue
                for variant in variants:
                    rows.append(dict(operation=op, elements=n, alignment=mode, implementation=variant,
                                     **calls.check(op, variant, n, offsets)))
    # pixman: same hook protocol over 2D launches (single row plus a
    # two-row padded case at the width where wide/medium switch)
    for op, variants in VARIANTS.items():
        if not op.startswith("px_"):
            continue
        for n in (0, 1, 4, 16, 64, 256, 1024):
            if n == 0 and op == "px_src_x888_0565":
                continue  # empty-scanline precondition, see test_pixman_kernels
            for mode, offsets in (("aligned", CANON_OFF[op]), ("shifted", (UNIT[op] % 4, OUTPUT_UNIT[op] % 16))):
                if n * max(UNIT[op], OUTPUT_UNIT[op]) + max(offsets) + 8 > PAGE:
                    continue
                for variant in variants:
                    rows.append(dict(operation=op, elements=n, alignment=mode, implementation=variant,
                                     **calls.check_px(op, variant, n, 1, offsets, (0, 0))))
        for variant in variants:
            rows.append(dict(operation=op, elements=64, alignment="rows2_pad3", implementation=variant,
                             **calls.check_px(op, variant, 64, 2, CANON_OFF[op], (3, 3))))
    write_report("dsp", dict(platform="unicorn_arm1176_not_iphone", profile="release_-Os",
                             metric="A32_hooks_predicates_and_memory_hooks_not_cycles"), rows)
    print(f"dsp: {len(rows)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
