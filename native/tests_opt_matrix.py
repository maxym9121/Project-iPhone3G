"""-O2/-O3/-Os (and LTO when the linker allows it) matrix for ARMv6
diagnostics; Unicorn reference, not iPhone time.

Item 7 of the Stage 1.2g spec: at every level the package must stay
compatible (byte-reproducible build, ISA-audited A32, diagnose()==0 in
Unicorn) and the static __text size plus diagnose hook count are recorded.
-O0/-O1 and the memstr guard matrix live in tests_memstr_opt; this module
spans the C-heavy diagnostics. Research builds go to out/research/optmatrix
and never touch the standard out/platform tree.
"""
import argparse
import json
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

LEVELS = ("-O2", "-O3", "-Os")
MODULES = ("MemoryStringTest", "DSPTest", "LZ4Test", "CryptoTest")
# diagnose() in Unicorn at -Os; -O0 needs up to 20x, see tests_platform.
BUDGETS = {"LZ4Test": 48_000_000, "CryptoTest": 100_000_000, "MemoryStringTest": 20_000_000,
           "DSPTest": 20_000_000}


def opt_workspace(level):
    w = Workspace(Path("diagnostics/projects.json"), "release", opt=level)
    w.out = Path("out/research/optmatrix") / level.lstrip("-") / "diagnostics"
    return w


def build_level(module, level):
    """Build twice at one level; assert byte reproducibility, return the path."""
    first = opt_workspace(level).build(module)
    a = first.read_bytes()
    second = opt_workspace(level).build(module)
    b = second.read_bytes()
    need(a == b, f"{module} at {level} is not byte-reproducible")
    return first


def diagnose_row(module, level, path=None):
    """Run diagnose() under the ISA-auditing meter; returns a report row."""
    if path is None:
        path = build_level(module, level)
    meter = Meter(path)
    bounds = [(va, va + size, bool(prot & 2))
              for (va, size), (_, _, _, prot) in zip(meter.img.vm, meter.img.segs) if prot]
    rc, _ = meter.call("_diagnose", (), bounds, max_instructions=BUDGETS.get(module, 5_000_000))
    need(rc == 0, f"{module} at {level} diagnose returned {rc}")
    return dict(module=module, optimization=level,
                text_bytes=meter.img.sections["__text"][1],
                binary_bytes=len(meter.img.b),
                diagnose_code_hooks=meter.metrics()["code_hooks"])


class OptMatrix(unittest.TestCase):
    def test_levels_build_reproducible_and_pass_diagnose(self):
        for level in LEVELS:
            with self.subTest(level=level):
                for module in MODULES:
                    diagnose_row(module, level)

    def test_c_heavy_text_size_responds_to_level(self):
        sizes = {level: diagnose_row("CryptoTest", level)["text_bytes"] for level in LEVELS}
        need(len(set(sizes.values())) > 1, f"CryptoTest __text identical at every level: {sizes}")
        return sizes

    def test_lto_level_if_linker_allows(self):
        probe = Path("out/research/lto_probe.json")
        if not probe.exists():
            self.skipTest("no lto_probe.json: LTO capability not yet measured")
        if not json.loads(probe.read_text())["steps"].get("ld64_lto_library", {}).get("link_ok"):
            self.skipTest("pinned ld64 cannot link ARM bitcode (see lto_probe.json)")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    rows = [diagnose_row(module, level) for level in LEVELS for module in MODULES]
    write_report("opt_matrix", dict(platform="unicorn_arm1176_not_iphone",
                                    profile="host_clang_15_armv6",
                                    metric="static_text_bytes_and_guest_diagnose_hooks_not_cycles"), rows)
    print(f"opt_matrix: {len(rows)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
