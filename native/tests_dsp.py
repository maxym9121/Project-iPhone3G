"""Checked ARM1176 image/audio kernels and guest work counters.

Covers the research/dsp.c kernel set and the ported pixman ARMv6 composite
kernels (research/dspvfp_px.s, all eighteen functions: the four of Stage
1.2i-2 plus the fourteen of Stage 1.2j-2). Every variant is run in the
guest under the ISA-auditing Meter: the C reference ("c") and the A32
kernel ("a32") must both reproduce the Python model byte-exactly.
Counters are code/predicate/memory hooks in Unicorn ARM1176, not cycles
and not iPhone measurements.
"""
import argparse
import csv
import json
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
            **dict.fromkeys(("px_src_0565_8888", "px_src_x888_0565", "px_add_8_8",
                             "px_over_8888_8888", "px_src_8888_8888", "px_src_0565_0565",
                             "px_src_8_8", "px_src_n_8888", "px_src_n_0565", "px_src_n_8",
                             "px_src_x888_8888", "px_over_8888_n_8888", "px_over_n_8_8888",
                             "px_over_reverse_n_8888", "px_over_white_8888_8888_ca",
                             "px_over_n_8888_8888_ca", "px_in_reverse_8888_8888",
                             "px_over_n_8888"), ("c", "a32"))}
# element byte widths; 0 = solid color passed as an argument (pixman "n")
UNIT = {"sad8": 1, "dot16": 2, "blend_rgba": 4, "swap_rb": 4, "rgb565": 2, "sat8": 1,
        "px_src_0565_8888": 2, "px_src_x888_0565": 4, "px_add_8_8": 1, "px_over_8888_8888": 4,
        "px_src_8888_8888": 4, "px_src_0565_0565": 2, "px_src_8_8": 1,
        "px_src_n_8888": 0, "px_src_n_0565": 0, "px_src_n_8": 0,
        "px_src_x888_8888": 4, "px_over_8888_n_8888": 4, "px_over_n_8_8888": 0,
        "px_over_reverse_n_8888": 0, "px_over_white_8888_8888_ca": 0,
        "px_over_n_8888_8888_ca": 0, "px_in_reverse_8888_8888": 4, "px_over_n_8888": 0}
OUTPUT_UNIT = {"blend_rgba": 4, "swap_rb": 4, "rgb565": 4, "sat8": 1,
               "px_src_0565_8888": 4, "px_src_x888_0565": 2, "px_add_8_8": 1,
               "px_over_8888_8888": 4, "px_src_8888_8888": 4, "px_src_0565_0565": 2,
               "px_src_8_8": 1, "px_src_n_8888": 4, "px_src_n_0565": 2, "px_src_n_8": 1,
               "px_src_x888_8888": 4, "px_over_8888_n_8888": 4, "px_over_n_8_8888": 4,
               "px_over_reverse_n_8888": 4, "px_over_white_8888_8888_ca": 4,
               "px_over_n_8888_8888_ca": 4, "px_in_reverse_8888_8888": 4,
               "px_over_n_8888": 4}
MASK_UNIT = {"px_over_n_8_8888": 1, "px_over_white_8888_8888_ca": 4,
             "px_over_n_8888_8888_ca": 4}
# byte width of the scalar color argument ("n" source or solid mask)
COLOR_BYTES = {"px_src_n_8888": 4, "px_src_n_0565": 2, "px_src_n_8": 1,
               "px_over_8888_n_8888": 4, "px_over_n_8_8888": 4,
               "px_over_reverse_n_8888": 4, "px_over_white_8888_8888_ca": 4,
               "px_over_n_8888_8888_ca": 4, "px_over_n_8888": 4}
ONE_INPUT = {"swap_rb", "rgb565", "px_src_0565_8888", "px_src_x888_0565",
             "px_src_8888_8888", "px_src_0565_0565", "px_src_8_8",
             "px_src_x888_8888", "px_in_reverse_8888_8888"}
PX_INPLACE = {"px_add_8_8", "px_over_8888_8888", "px_in_reverse_8888_8888",
              "px_over_8888_n_8888"}
CANON_OFF = {"px_src_0565_8888": (0, 4), "px_src_x888_0565": (0, 4),
             "px_add_8_8": (0, 1), "px_over_8888_8888": (0, 4),
             "px_src_8888_8888": (0, 4), "px_src_0565_0565": (0, 2),
             "px_src_8_8": (0, 1), "px_src_n_8888": (0, 4), "px_src_n_0565": (0, 2),
             "px_src_n_8": (0, 1), "px_src_x888_8888": (0, 4),
             "px_over_8888_n_8888": (0, 4), "px_over_n_8_8888": (0, 4),
             "px_over_reverse_n_8888": (0, 4), "px_over_white_8888_8888_ca": (0, 4),
             "px_over_n_8888_8888_ca": (0, 4), "px_in_reverse_8888_8888": (0, 4),
             "px_over_n_8888": (0, 4)}
# element byte widths -> byte offsets that cover the alignment classes
SRC_OFF = {1: (0, 1, 2, 3), 2: (0, 2), 4: (0, 4)}
DST_OFF = {1: (0, 1, 2, 3), 2: (0, 2, 4, 6), 4: (0, 4, 8, 12, 16)}
MOFF = {1: (0, 1, 2, 3), 4: (0, 4, 8, 12)}
# the A32 kernel symbols keep the pixman-style name (no variant suffix)
PX_SYMBOL = {"c": "_c", "a32": "", "a32_nopl": "_nopl"}
# kernels ported twice for the Stage 1.3 physical benchmark: the standard
# 3-phase pld skeleton and a prefetch_distance-0 (_nopl) copy. Unicorn
# hook counts cannot choose between them (no cache model).
NOPL_OPS = {"px_over_8888_8888", "px_over_n_8_8888", "px_over_reverse_n_8888",
            "px_over_n_8888"}


def mul_round(v, m):
    """Exact model of the uxtab16 257/256 rounding used by upstream:
    per lane ((v*m + 128) * 257) >> 16."""
    x = v * m + 128
    return (x + (x >> 8)) >> 8


def px_expected(op, x, y, w, h, src_stride, dst_stride, *, mask=b"", mstride=0,
                color=0, mask_color=0):
    """Python model of the pixman kernels (exact rounding/saturation
    semantics, see research/dspvfp_px.c). Branch-free where the upstream
    per-chunk shortcuts are exact identities (mul_round(x,255)==x,
    mul_round(x,0)==0)."""
    unit, out_unit = UNIT[op], OUTPUT_UNIT[op]
    mu = MASK_UNIT.get(op, 0)
    total = (h - 1) * dst_stride * out_unit + w * out_unit
    # the kernels write exactly w pixels per row; row padding keeps the
    # initial destination content
    d = bytearray(y[:total])
    for r in range(h):
        row = x[r * src_stride * unit:][:w * unit] if unit else b""
        mrow = mask[r * mstride * mu:][:w * mu] if mu else b""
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
            elif op == "px_over_8888_8888":
                v = int.from_bytes(sb, "little")
                if v:
                    m = 255 - (v >> 24)
                    for j in range(4):
                        d[o + j] = min(255, (v >> (8 * j) & 255) + mul_round(d[o + j], m))
            elif op == "px_src_8888_8888":
                d[o:o + 4] = sb
            elif op == "px_src_0565_0565":
                d[o:o + 2] = sb
            elif op == "px_src_8_8":
                d[o] = sb[0]
            elif op == "px_src_n_8888":
                d[o:o + 4] = (color & 0xFFFFFFFF).to_bytes(4, "little")
            elif op == "px_src_n_0565":
                d[o:o + 2] = (color & 0xFFFF).to_bytes(2, "little")
            elif op == "px_src_n_8":
                d[o] = color & 0xFF
            elif op == "px_src_x888_8888":
                d[o:o + 4] = (int.from_bytes(sb, "little") | 0xFF000000).to_bytes(4, "little")
            elif op == "px_over_8888_n_8888":
                v = int.from_bytes(sb, "little")
                ma = mask_color >> 24
                ia = 255 - mul_round(v >> 24, ma)
                for j in range(4):
                    d[o + j] = min(255, mul_round(v >> (8 * j) & 255, ma) + mul_round(d[o + j], ia))
            elif op == "px_over_n_8_8888":
                mb = mrow[i]
                ia = 255 - mul_round(color >> 24, mb)
                for j in range(4):
                    d[o + j] = min(255, mul_round(color >> (8 * j) & 255, mb) + mul_round(d[o + j], ia))
            elif op == "px_over_reverse_n_8888":
                ia = d[o + 3] ^ 255
                for j in range(4):
                    d[o + j] = min(255, d[o + j] + mul_round(color >> (8 * j) & 255, ia))
            elif op == "px_over_white_8888_8888_ca":
                ma = int.from_bytes(mrow4(mrow, i), "little")
                for j in range(4):
                    lane = ma >> (8 * j) & 255
                    d[o + j] = min(255, lane + mul_round(d[o + j], 255 - lane))
            elif op == "px_over_n_8888_8888_ca":
                ma = int.from_bytes(mrow4(mrow, i), "little")
                src_a = color >> 24
                for j in range(4):
                    lane = ma >> (8 * j) & 255
                    se = mul_round(color >> (8 * j) & 255, lane)
                    ia = 255 - mul_round(lane, src_a)
                    d[o + j] = min(255, se + mul_round(d[o + j], ia))
            elif op == "px_in_reverse_8888_8888":
                a = sb[3]
                for j in range(4):
                    d[o + j] = mul_round(d[o + j], a)
            else:  # px_over_n_8888
                ia = 255 - (color >> 24)
                for j in range(4):
                    d[o + j] = min(255, (color >> (8 * j) & 255) + mul_round(d[o + j], ia))
    return bytes(d)


def mrow4(mrow, i):
    return mrow[i * 4:(i + 1) * 4]


def px_input(op, n, extreme):
    rng = random.Random(90210 + n + len(op))
    x = rng.randbytes(n)
    if extreme:
        if op == "px_src_0565_8888":
            pat = b"\x00\x00\x1f\x00\xe0\x07\xff\xff"      # g/b min/max rows
        elif op == "px_add_8_8":
            pat = b"\xff\x00\x80\x7f"                      # saturating pairs
        elif op in ("px_in_reverse_8888_8888", "px_over_8888_8888",
                    "px_src_x888_0565", "px_src_x888_8888", "px_over_8888_n_8888"):
            pat = b"\x00\x00\x00\x00\xff\xff\xff\xff\x30\x20\x10\x00\x01\x7f\xff\x80"
        elif op == "px_over_n_8_8888":
            pat = b"\x00\xff\x80\x7f\x01\xfe"              # a8 mask extremes
        else:  # image copies and 0565 copies carry arbitrary bytes
            pat = b"\x00\xff\x80\x7f\xe0\x07\x1f\x00"
        x = pat * (n // len(pat)) + x[:n % len(pat)]
    return x


def px_mask_input(mu, n, extreme):
    rng = random.Random(4242 + n + mu)
    x = rng.randbytes(n)
    if extreme:
        if mu == 1:
            pat = b"\x00\xff\x80\x7f\x01\xfe"
        else:
            pat = (b"\x00\x00\x00\x00\xff\xff\xff\xff\x80\xff\x20\x01"
                   b"\x01\x00\xff\x80")
        x = pat * (n // len(pat)) + x[:n % len(pat)]
    return x


class DSPCalls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects.json"), config, out="out/exp/j2_dsp")
        w.build("DSPTest")  # build implies verify; the isolated out dir starts empty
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

    def check_px(self, op, variant, w, h, offsets, pads, *, extreme=False,
                 in_place=False, color=None, mask_color=None):
        """One 2D pixman case: (w, h, dst, dst_stride, src[, color], src_stride
        [, mask, mask_stride]) with independent source/destination/mask byte
        offsets and row paddings. Solid sources (UNIT==0) pass the color as
        the 5th argument (pixman ABI); masked kernels pass mask/stride as
        arguments 7-8 (a solid mask color for over_8888_n_8888)."""
        unit, out_unit = UNIT[op], OUTPUT_UNIT[op]
        mu = MASK_UNIT.get(op, 0)
        cb = COLOR_BYTES.get(op, 0)
        solid = unit == 0
        has_mask_color = op == "px_over_8888_n_8888"
        spad, dpad = pads
        src_stride, dst_stride = w + spad, w + dpad
        mask_stride = w + spad
        src_len = ((h - 1) * src_stride * unit + w * unit) if unit else 0
        mask_len = ((h - 1) * mask_stride * mu + w * mu) if mu else 0
        dst_len = (h - 1) * dst_stride * out_unit + w * out_unit
        rng = random.Random(90210 + w + h * 1000 + spad + dpad * 10 + len(op))
        if solid:
            x = b""
            if color is None:
                color = int.from_bytes(rng.randbytes(cb or 4), "little")
        else:
            x = px_input(op, src_len, extreme)
        y = rng.randbytes(dst_len)
        if extreme and op == "px_over_reverse_n_8888":
            # shape the destination: zero words (dst = src) and opaque
            # words (unchanged) exercise both shortcuts
            pat = b"\x00\x00\x00\x00\xff\xff\xff\xff\x30\x20\x10\x00"
            y = pat * (dst_len // len(pat)) + y[:dst_len % len(pat)]
        s = A + offsets[0] if unit else 0
        m = B + offsets[2] if len(offsets) > 2 else B
        d = D + offsets[1]
        if in_place:
            d = s
            y = x
        buffer = b'\xa5' * PAGE
        self.cpu.mem_write(D, buffer)
        if unit:
            self.cpu.mem_write(s, x)
        if mu:
            self.cpu.mem_write(m, px_mask_input(mu, mask_len, extreme))
        bounds = []
        if unit:
            bounds.append((s, s + src_len, in_place))
        if mu:
            bounds.append((m, m + mask_len, False))
        if not in_place:
            self.cpu.mem_write(d, y)
        bounds.append((d, d + dst_len, True))
        if has_mask_color and mask_color is None:
            mask_color = int.from_bytes(rng.randbytes(cb or 4), "little")
        args = (w, h, d, dst_stride,
                s if unit else (color or 0), src_stride if unit else 0,
                m if mu else ((mask_color or 0) if has_mask_color else 0),
                mask_stride if mu else 0)
        suffix = PX_SYMBOL[variant]
        self.meter.call(f"_dsp_{op}{suffix}", args, bounds)
        expected = px_expected(op, x, y, w, h, src_stride, dst_stride,
                               mask=bytes(self.cpu.mem_read(m, mask_len)) if mu else b"",
                               mstride=mask_stride,
                               color=color or 0,
                               mask_color=mask_color or 0)
        need(bytes(self.cpu.mem_read(d, dst_len)) == expected, f"{op}/{variant}: wrong bytes")
        if not in_place:
            p = d - D
            need(bytes(self.cpu.mem_read(D, PAGE)) == buffer[:p] + expected + buffer[p + dst_len:], "output canary")
        return self.meter.metrics()


def px_matrix(calls, op, variant):
    """Guard matrix for one pixman op: widths around the narrow/medium/wide
    thresholds, multi-row strides, destination/source/mask alignments,
    page-edge buffers, extreme pixels and colors, in-place runs."""
    unit, out_unit = UNIT[op], OUTPUT_UNIT[op]
    mu = MASK_UNIT.get(op, 0)
    for w in (*range(10), 15, 16, 17, 63, 64, 255):
        if w == 0 and op == "px_src_x888_0565":
            # upstream precondition: pixman never invokes a fast path with
            # an empty scanline; the narrow src_x888_0565 line-preload loop
            # (src bpp > dst bpp) never terminates for w == 0
            continue
        for pads in ((0, 0), (1, 1), (3, 2)):
            calls.check_px(op, variant, w, 1, CANON_OFF[op], pads)
    if unit:
        for so in SRC_OFF[unit]:
            for do in DST_OFF[out_unit]:
                calls.check_px(op, variant, 17, 1, (so, do), (0, 0))
    if mu:
        for mo in MOFF[mu]:
            for do in DST_OFF[out_unit]:
                calls.check_px(op, variant, 17, 1, (0, do, mo), (0, 0))
    if not unit and not mu:
        for do in DST_OFF[out_unit]:
            calls.check_px(op, variant, 17, 1, (0, do), (0, 0))
    for w in (7, 31, 63, 255):
        for h in (2, 3):
            for pads in ((0, 0), (3, 2)):
                calls.check_px(op, variant, w, h, CANON_OFF[op], pads)
    for c in ((0, 0xFFFFFFFF, 0x80FF1000) if op in COLOR_BYTES else (None,)):
        kw = {"color": c} if op != "px_over_8888_n_8888" else {"mask_color": c}
        calls.check_px(op, variant, 9, 2, CANON_OFF[op], (0, 0), extreme=True, **kw)
        calls.check_px(op, variant, 16, 1, CANON_OFF[op], (0, 0), extreme=True, **kw)
    if unit:
        edge = (PAGE - 64 * unit, PAGE - 64 * out_unit)
    else:
        edge = (0, PAGE - 64 * out_unit)
    if mu:
        edge = edge + (PAGE - 64 * mu,)
    if op in PX_INPLACE:
        calls.check_px(op, variant, 64, 1, edge, (0, 0), extreme=True, in_place=True)
        calls.check_px(op, variant, 17, 1, (1, 0), (0, 0), in_place=True)
        calls.check_px(op, variant, 16, 2, (0, 0), (0, 0), in_place=True)
    else:
        calls.check_px(op, variant, 64, 1, edge, (0, 0), extreme=True)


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
        """Guard matrix for the ported pixman composites (all eighteen
        kernels, release and debug)."""
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = DSPCalls(config)
                for op, variants in VARIANTS.items():
                    if not op.startswith("px_"):
                        continue
                    for variant in variants:
                        px_matrix(calls, op, variant)


def write_report(module, metadata, rows, outdir):
    """Local copy of research/report.py::write_report with a caller-chosen
    directory; the default call path below keeps out/research (the pinned
    1.2g-4/1.2i-2 dsp.json) unless --report-dir says otherwise."""
    out = Path(outdir)
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{module}.json").write_text(json.dumps({"module": module, **metadata, "results": rows}, indent=2) + "\n", encoding="utf-8")
    with (out / f"{module}.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=tuple(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def report(outdir="out/research"):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    import report  # noqa: F401  (kept importable; path handled locally)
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
    # two-row padded case at the width where wide/medium switch), plus
    # the _nopl copies of the four cache-resident kernels (same inputs,
    # prefetch distance 0; Unicorn cannot arbitrate pld variants)
    for op, variants in VARIANTS.items():
        if not op.startswith("px_"):
            continue
        for n in (0, 1, 4, 16, 64, 256, 1024):
            if n == 0 and op == "px_src_x888_0565":
                continue  # empty-scanline precondition, see test_pixman_kernels
            for mode, offsets in (("aligned", CANON_OFF[op]),
                                  ("shifted", (UNIT[op] % 4, OUTPUT_UNIT[op] % 16))):
                width = max(UNIT[op], OUTPUT_UNIT[op], MASK_UNIT.get(op, 0))
                if n * max(width, 1) + max(offsets) + 8 > PAGE:
                    continue
                impls = list(variants)
                if op in NOPL_OPS and n in (64, 256) and mode == "aligned":
                    impls.append("a32_nopl")
                for variant in impls:
                    rows.append(dict(operation=op, elements=n, alignment=mode, implementation=variant,
                                     **calls.check_px(op, variant, n, 1, offsets, (0, 0))))
        for variant in variants:
            rows.append(dict(operation=op, elements=64, alignment="rows2_pad3", implementation=variant,
                             **calls.check_px(op, variant, 64, 2, CANON_OFF[op], (3, 3))))
    # plain C (-O0 debug build) reference points for every pixman kernel
    calls_dbg = DSPCalls("debug")
    for op in VARIANTS:
        if not op.startswith("px_"):
            continue
        n = 256
        if n * max(UNIT[op], OUTPUT_UNIT[op], 1) + max(CANON_OFF[op]) + 8 > PAGE:
            n = 64
        rows.append(dict(operation=op, elements=n, alignment="aligned", implementation="c_O0",
                         **calls_dbg.check_px(op, "c", n, 1, CANON_OFF[op], (0, 0))))
    metadata = dict(platform="unicorn_arm1176_not_iphone", profile="release_-Os",
                    metric="A32_hooks_predicates_and_memory_hooks_not_cycles")
    if outdir == "out/research":
        from report import write_report as repo_write
        repo_write("dsp", metadata, rows)
    else:
        write_report("dsp", metadata, rows, outdir)
    print(f"dsp: {len(rows)} rows written to {outdir}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    parser.add_argument("--report-dir", default="out/research",
                        help="report directory; the default keeps the pinned out/research/dsp.json")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report(args.report_dir)
