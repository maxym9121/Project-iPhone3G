"""Checked ARM1176 image/audio kernels and guest work counters."""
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
VARIANTS = {"sad8": ("c", "intrinsic", "a32"), **dict.fromkeys(("blend_rgba", "swap_rb", "dot16", "rgb565", "sat8"), ("c", "a32"))}
UNIT = {"sad8": 1, "dot16": 2, "blend_rgba": 4, "swap_rb": 4, "rgb565": 2, "sat8": 1}
OUTPUT_UNIT = {"blend_rgba": 4, "swap_rb": 4, "rgb565": 4, "sat8": 1}
ONE_INPUT = {"swap_rb", "rgb565"}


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


class DSP(unittest.TestCase):
    def test_armv6_kernels(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = DSPCalls(config)
                for op, variants in VARIANTS.items():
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


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = DSPCalls("release")
    rows = []
    for op, variants in VARIANTS.items():
        shifted = (2,0,0) if op == "dot16" else (1,2,3)
        for n in (0,1,4,16,64,256,1024):
            for mode, offsets in (("aligned", (0,0,0)), ("shifted", shifted)):
                if n == 1024 and OUTPUT_UNIT.get(op) == 4 and mode == "shifted": continue
                for variant in variants:
                    rows.append(dict(operation=op, elements=n, alignment=mode, implementation=variant,
                                     **calls.check(op, variant, n, offsets)))
    write_report("dsp", dict(platform="unicorn_arm1176_not_iphone", profile="release_-Os",
                             metric="A32_hooks_predicates_and_memory_hooks_not_cycles"), rows)
    print(f"dsp: {len(rows)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
