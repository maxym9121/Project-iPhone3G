"""Streaming guest counters on ARM1176: CRC chunks and LZ4 blocks vs whole."""
import argparse
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

CHUNKS = (64, 256, 1024, 4096)
INPUT_BYTES = 16384
METRICS = ("code_hooks", "predicate_passed", "data_reads", "data_read_bytes",
           "data_writes", "data_written_bytes")
# The 2M default cap fits the -Os profile; the -O0 profile needs ~20x more
# for the same calls, so the per-call budget follows the config.
BUDGETS = {"release": 2_000_000, "debug": 16_000_000}


class StreamCalls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects.json"), config)
        self.meter = Meter(w.build("StreamTest"))
        self.cpu = self.meter.cpu
        self.budget = BUDGETS[config]
        segs = [(va, va + size, bool(prot & 2))
                for (va, size), (_, _, _, prot) in zip(self.meter.img.vm, self.meter.img.segs)
                if prot]
        self.bounds = [(lo, hi, wr) for lo, hi, wr in segs]

    def __call__(self, name, args=()):
        return self.meter.call(name, args, self.bounds, max_instructions=self.budget)

    def rows(self):
        """Correctness gates plus one counter row per measured call."""
        need(self("__stream_prepare")[0] == INPUT_BYTES, "prepare")
        whole = self("__stream_crc_whole")[0]
        rows = []
        for chunk in CHUNKS:
            got = self("__stream_crc_chunk", (chunk,))[0]
            metrics = self.meter.metrics()
            need(got == whole, f"crc chunk {chunk} mismatch")
            rows.append(dict(operation=f"crc_chunk{chunk}", chunk=chunk,
                             elements=INPUT_BYTES, result=got, compressed=0,
                             **{f"crc_{k}": metrics[k] for k in METRICS}))
        csize = self("__stream_lz4_whole")[0]
        whole_lz4 = self.meter.metrics()
        need(csize > 0, "whole compress")
        need(self("__stream_lz4_verify_whole", (csize,))[0] == 0, "whole round trip")
        rows.append(dict(operation="lz4_whole", chunk=INPUT_BYTES, elements=INPUT_BYTES,
                         result=csize, compressed=csize,
                         **{f"lz4_{k}": whole_lz4[k] for k in METRICS}))
        total = self("__stream_lz4_blocks")[0]
        blocks = self.meter.metrics()
        need(total > 0, "block compress")
        need(self("__stream_lz4_verify_blocks")[0] == 0, "block round trip")
        need(total >= csize, "block-chunked LZ4 must not beat whole-buffer here")
        rows.append(dict(operation="lz4_blocks", chunk=512, elements=INPUT_BYTES,
                         result=total, compressed=total,
                         **{f"lz4_{k}": blocks[k] for k in METRICS}))
        return rows


class Stream(unittest.TestCase):
    def test_streaming_equals_whole_and_counts(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = StreamCalls(config)
                rows = calls.rows()
                need(len(rows) == 6, "row set")
                need(all(r[k] > 0 for r in rows for k in r if k.endswith("_code_hooks")),
                     "counters")

    def test_counter_matrix(self):
        calls = StreamCalls("release")
        rows = calls.rows()
        need(all(r["lz4_code_hooks"] > 0 for r in rows if r["operation"].startswith("lz4")),
             "lz4 counters")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = StreamCalls("release")
    rows = calls.rows()
    # write_report needs one key set per module: keep the row identity plus
    # generic metric names; the operation column says crc_chunk* or lz4_*.
    flat = []
    for r in rows:
        prefix = r["operation"].split("_")[0]
        flat.append({k: r[k] for k in ("operation", "chunk", "elements", "result", "compressed")} |
                    {k: r[f"{prefix}_{k}"] for k in METRICS})
    write_report("stream_guest", dict(platform="unicorn_arm1176_not_iphone",
                                      profile="release_-Os",
                                      metric="guest_instruction_hooks_and_memory_hooks_not_cycles"), flat)
    print(f"stream_guest: {len(flat)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
