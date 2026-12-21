"""memstr guest counts across -O levels; Unicorn reference, not iPhone time.

Builds MemoryStringTest at -O0/-O1/-O2/-O3/-Os with the same ARMv6 target and
audits, re-runs the guard matrix from tests_memstr on every level and reports
dynamic guest code hooks plus static text size. The A32 assembly must be
byte-for-byte independent of the level; any drift means the harness or the
linker changed under us.
"""
import argparse
import sys
import unittest
from pathlib import Path

from image32 import need
from legacy import Workspace
from tests_memstr import Calls, OPS, PAGE, VARIANTS

LEVELS = ("-O0", "-O1", "-O2", "-O3", "-Os")
SIZES = (*range(10), 15, 16, 17, 63, 64, 255, 256, 1023, 1024)


def opt_calls(level):
    """Build MemoryStringTest at one -O level outside the standard tree."""
    w = Workspace(Path("diagnostics/projects.json"), "release", opt=level)
    w.out = Path("out/research/opt") / level.lstrip("-") / "diagnostics"
    w.build("MemoryStringTest")
    return Calls("release", workspace=w)


def run_matrix(calls):
    """Guard matrix per level; returns hooks keyed by operation and offsets."""
    seen = {}
    for variant in VARIANTS:
        calls.mismatch(variant)
        for op in OPS:
            for n in SIZES:
                width = n + (op in ("length", "compare"))
                edge = max(PAGE - width, 0)
                for x, y in ((0, 0), (1, 2), (edge, edge)):
                    calls.check(op, variant, n, x, y)
                    seen.setdefault((op, n, x, y), {})[variant] = calls.count
    return seen


class MemstrOpt(unittest.TestCase):
    def test_levels_pass_guard_matrix(self):
        counts = {}
        for level in LEVELS:
            with self.subTest(level=level):
                counts[level] = run_matrix(opt_calls(level))
        a32 = {key: {counts[l][key]["a32"] for l in LEVELS} for key in next(iter(counts.values()))}
        need(all(len(v) == 1 for v in a32.values()),
             "A32 hooks depend on -O level: " +
             str({k: v for k, v in a32.items() if len(v) > 1}))
        c = {key: [counts[l][key]["c"] for l in LEVELS] for key in next(iter(counts.values()))}
        need(any(v[0] != v[1] for v in c.values()),
             "C hook counts are identical at every -O level; counts look wrong")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    rows = []
    for level in LEVELS:
        calls = opt_calls(level)
        text_bytes = calls.img.sections["__text"][1]
        binary_bytes = len(calls.img.b)
        for op in OPS:
            offsets = {"fill": ((0, 0), (0, 1)), "length": ((0, 0), (1, 0))}.get(
                op, ((0, 0), (1, 1), (1, 2)))
            for n in (0, 1, 4, 16, 64, 256, 1024):
                for x, y in offsets:
                    for variant in VARIANTS:
                        calls.check(op, variant, n, x, y)
                        rows.append(dict(operation=op, size=n,
                                         first_offset=None if op == "fill" else x,
                                         second_offset=None if op == "length" else y,
                                         optimization=level, implementation=variant,
                                         guest_code_hooks=calls.count,
                                         data_bytes=calls.data_bytes,
                                         stack_bytes=calls.stack_bytes,
                                         literal_bytes=calls.literal_bytes,
                                         text_bytes=text_bytes, binary_bytes=binary_bytes))
    write_report("memstr_opt", dict(platform="unicorn_arm1176_not_iphone", profile="host_clang_15_armv6",
                                    metric="guest_instruction_hooks_and_static_bytes_not_cycles"), rows)
    print(f"memstr_opt: {len(rows)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
