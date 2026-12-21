"""LZ4 guest instruction counters on ARM1176; Unicorn reference, not iPhone."""
import argparse
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

SIZES = (64, 256, 1024, 4096)
REPORT_SIZES = (64, 256, 1024, 4096, 16384)
PATTERNS = ("random", "ramp", "zeros", "mixed")
METRICS = ("code_hooks", "predicate_passed", "data_reads", "data_read_bytes",
           "data_writes", "data_written_bytes")


class LZ4Calls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects.json"), config)
        self.meter = Meter(w.build("LZ4Test"))
        self.cpu = self.meter.cpu
        # Reads anywhere in mapped segments (constants, jump tables) and
        # writes only into writable segments; envelope reasoning as in
        # tests_alloc, extended for the r-x const pools LZ4 reads.
        segs = [(va, va + size, bool(prot & 2))
                for (va, size), (_, _, _, prot) in zip(self.meter.img.vm, self.meter.img.segs)
                if prot]
        self.bounds = [(lo, hi, wr) for lo, hi, wr in segs]

    def __call__(self, name, args=()):
        """One metered guest call; returns (r0, r1); call metrics() after."""
        return self.meter.call(name, args, self.bounds)

    def case(self, pattern, n):
        """Prepare, compress, verify the round trip in guest; return a row."""
        need(self("__lz4_prepare", (pattern, n))[0] == n, "prepare")
        prepare = self.meter.metrics()
        csize = self("__lz4_compress", (n,))[0]
        compress = self.meter.metrics()
        need(csize > 0, "compress")
        bound = self("__lz4_bound", (n,))[0]
        need(csize <= bound, "bound")
        rc = self("__lz4_decompress", (csize, n))[0]
        decompress = self.meter.metrics()
        need(rc == 0, f"decompress rc {rc}")
        checksum = self("__lz4_checksum", (n,))[0]
        row = dict(pattern=PATTERNS[pattern], elements=n, compressed_size=csize,
                   bound=bound, checksum=checksum, prepare_code_hooks=prepare["code_hooks"])
        for key in METRICS:
            row[f"compress_{key}"] = compress[key]
            row[f"decompress_{key}"] = decompress[key]
        return row


class LZ4(unittest.TestCase):
    def test_guest_round_trip_and_tight_capacity(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = LZ4Calls(config)
                calls.case(0, 64)  # smoke
                # Incompressible input with capacity == input must be refused.
                need(calls("__lz4_prepare", (0, 4096))[0] == 4096, "prepare")
                need(calls("__lz4_compress", (4096,))[0] > 0, "compress")
                need(calls("__lz4_tight", (4096,))[0] == 0, "tight capacity refused")
                # A corrupt stream must not silently reproduce the input.
                csize = calls("__lz4_compress", (1024,))[0]
                need(csize > 0, "compress")
                need(calls("__lz4_clobber", (csize, csize // 2))[0] == 0, "clobber")
                need(calls("__lz4_decompress", (csize, 1024))[0] != 0, "corrupt detected")

    def test_counter_matrix(self):
        calls = LZ4Calls("release")
        for pattern in range(len(PATTERNS)):
            for n in SIZES:
                row = calls.case(pattern, n)
                need(row["compress_code_hooks"] > 0 and row["decompress_code_hooks"] > 0, "counters")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = LZ4Calls("release")
    rows = []
    for pattern in range(len(PATTERNS)):
        for n in REPORT_SIZES:
            rows.append(calls.case(pattern, n))
    write_report("lz4_guest", dict(platform="unicorn_arm1176_not_iphone",
                                   profile="release_-Os",
                                   metric="guest_instruction_hooks_and_memory_hooks_not_cycles"), rows)
    print(f"lz4_guest: {len(rows)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
