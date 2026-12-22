"""Streaming guest counters on ARM1176: CRC chunks and LZ4 blocks vs whole.

Stage 1.2i-4 adds the persistent-state LZ4 feed (research/stream_state: one
LZ4_initStream, then LZ4_compress_fast_continue per block) against the old
independent extState feed (stage 1.2g-8, ~104.7 hooks/byte at 512-byte
blocks against ~9.1 for the whole buffer). Correctness closes in the binary:
streamed round trip, streamed digest equal to the whole-input digest, tight
per-block capacity, corruption never a false match. The dictionary
continuity of the stream feed moves the ratio toward the whole-buffer
reference -- pinned here against the whole mode, not assumed.
"""
import argparse
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

CHUNKS = (64, 256, 1024, 4096)
FEEDS = (512, 1024, 4096)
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
        for feed in FEEDS:
            indep = self("__stream_lz4_blocks_at", (feed,))[0]
            indep_m = self.meter.metrics()
            need(indep > 0, f"independent compress {feed}")
            need(self("__stream_lz4_verify_at")[0] == 0, f"independent round trip {feed}")
            total = self("__stream_lz4_stream", (feed,))[0]
            stream_m = self.meter.metrics()
            need(total > 0, f"stream compress {feed}")
            need(self("__stream_lz4_verify_stream", (total,))[0] == 0,
                 f"stream round trip {feed}")
            tight = self("__stream_lz4_tight")[0]
            need(tight == total, f"tight capacity reproduces sizes at {feed}")
            need(self("__stream_lz4_verify_stream", (total,))[0] == 0,
                 f"tight stream round trip {feed}")
            need(total >= csize, f"stream feed must not beat whole-buffer at {feed}")
            need(total <= indep, f"dictionary continuity must not cost bytes at {feed}")
            rows.append(dict(operation=f"lz4_blocks{feed}", chunk=feed,
                             elements=INPUT_BYTES, result=indep, compressed=indep,
                             **{f"lz4_{k}": indep_m[k] for k in METRICS}))
            rows.append(dict(operation=f"lz4_stream{feed}", chunk=feed,
                             elements=INPUT_BYTES, result=total, compressed=total,
                             **{f"lz4_{k}": stream_m[k] for k in METRICS}))
        # Last feed state (stream, tight-rerun) feeds the corruption probe:
        # a flipped byte must break the stream, never fake a match.
        need(self("__stream_lz4_corrupt")[0] == 0, "corrupt stream detected")
        return rows


class Stream(unittest.TestCase):
    def test_streaming_equals_whole_and_counts(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = StreamCalls(config)
                rows = calls.rows()
                need(len(rows) == 11, "row set")
                need(all(r[k] > 0 for r in rows for k in r if k.endswith("_code_hooks")),
                     "counters")

    def test_counter_matrix(self):
        calls = StreamCalls("release")
        rows = calls.rows()
        need(all(r["lz4_code_hooks"] > 0 for r in rows if r["operation"].startswith("lz4")),
             "lz4 counters")
        stream = {r["operation"]: r for r in rows}
        # The 1.2g-8 measurement this stage removes: independent 512-byte
        # blocks were ~22x the whole-buffer cost; the persistent-state feed
        # must land within a small factor of the whole mode.
        before = stream["lz4_blocks512"]["lz4_code_hooks"] / INPUT_BYTES
        after = stream["lz4_stream512"]["lz4_code_hooks"] / INPUT_BYTES
        whole = stream["lz4_whole"]["lz4_code_hooks"] / INPUT_BYTES
        need(after < before / 2, f"stream feed must clear the 512-byte reset ({before} -> {after})")
        need(after < 2 * whole, f"stream feed must approach whole-buffer cost ({after} vs {whole})")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = StreamCalls("release")
    rows = calls.rows()
    peak = calls("__stream_peak_buffers")[0]
    # write_report needs one key set per module: keep the row identity plus
    # generic metric names; the operation column says crc_chunk*, lz4_blocks*
    # (independent, before) or lz4_stream* (persistent state, after).
    flat = []
    for r in rows:
        prefix = r["operation"].split("_")[0]
        flat.append({k: r[k] for k in ("operation", "chunk", "elements", "result", "compressed")} |
                    {k: r[f"{prefix}_{k}"] for k in METRICS})
    write_report("stream_guest", dict(platform="unicorn_arm1176_not_iphone",
                                      profile="release_-Os",
                                      metric="guest_instruction_hooks_and_memory_hooks_not_cycles",
                                      peak_static_buffers_bytes=peak), flat)
    per_byte = {r["operation"]: r["code_hooks"] / INPUT_BYTES for r in flat
                if r["operation"].startswith("lz4")}
    print(f"stream_guest: {len(flat)} rows written to out/research")
    print(f"peak static buffers: {peak} bytes (sum of live buffers)")
    print("lz4 code hooks/byte (16384-byte input, unicorn ARM1176, not iPhone):")
    print(f"  whole {INPUT_BYTES:>5}: {per_byte['lz4_whole']:7.1f}")
    for feed in FEEDS:
        print(f"  feed {feed:>5}: independent {per_byte[f'lz4_blocks{feed}']:7.1f}"
              f" -> stream {per_byte[f'lz4_stream{feed}']:7.1f}")
    ratios = {r["operation"]: r["compressed"] * 1000 // INPUT_BYTES for r in flat
              if r["operation"].startswith("lz4")}
    print("lz4 compressed size (permille of input):")
    print(f"  whole {ratios['lz4_whole']}", end="")
    for feed in FEEDS:
        print(f" | feed {feed}: indep {ratios[f'lz4_blocks{feed}']}"
              f" stream {ratios[f'lz4_stream{feed}']}", end="")
    print()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
