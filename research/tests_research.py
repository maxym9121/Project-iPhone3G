"""Stage 1.2g allocator correctness gate: run from the repository root.

    python research/tests_research.py

Builds and runs the allocator benchmark and asserts every reported
implementation passed its canary-overlap correctness check, and that the
JSON/CSV collector produced matching, well-formed output. This is a
correctness test, not a performance assertion: it deliberately does not
compare ns_per_op between allocators, because PC timing says nothing about
the physical device.
"""
import json
import unittest
from pathlib import Path

import collect  # same directory, run with repo root as cwd
import collect_frag

ROOT = Path(__file__).resolve().parent.parent
EXPECTED_ALLOCATORS = {"malloc", "arena", "pool", "tlsf"}
EXPECTED_SIZES = {16, 64, 256, 1024, 4096}


class AllocBenchCorrectness(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.payload = collect.main()

    def test_all_rows_correct(self):
        rows = self.payload["results"]
        self.assertTrue(rows, "no rows produced")
        for row in rows:
            self.assertTrue(row["correct"], f"canary mismatch: {row}")

    def test_covers_expected_matrix(self):
        rows = self.payload["results"]
        seen = {(r["allocator"], r["block_size"]) for r in rows}
        expected = {(a, s) for a in EXPECTED_ALLOCATORS for s in EXPECTED_SIZES}
        self.assertEqual(seen, expected)
        self.assertEqual(len(rows), len(expected))

    def test_tlsf_uses_same_operation_count(self):
        self.assertEqual({r["operations"] for r in self.payload["results"]}, {80000})

    def test_json_csv_outputs_match_row_count(self):
        out_dir = ROOT / "out" / "research"
        data = json.loads((out_dir / "alloc_bench.json").read_text())
        csv_lines = (out_dir / "alloc_bench.csv").read_text().strip().splitlines()
        self.assertEqual(len(data["results"]), len(csv_lines) - 1)  # minus header


class FragBenchCorrectness(unittest.TestCase):
    """Deterministic fragmentation study: identical streams, pinned numbers.

    The values below are pure algorithm outcomes (fixed LCG seeds, vendored
    TLSF, no timing), so they are stable across machines and act as a
    regression fixture. Host PC results only -- never device measurements.
    """

    @classmethod
    def setUpClass(cls):
        cls.first = collect_frag.main()
        cls.second = collect_frag.main()

    def test_deterministic_reruns_match(self):
        self.assertEqual(self.first["results"], self.second["results"])
        self.assertEqual(self.first["meta"], self.second["meta"])

    def test_covers_full_matrix_and_correctness(self):
        rows = self.first["results"]
        seen = {(r["allocator"], r["pattern"]) for r in rows}
        self.assertEqual(seen, {(a, p) for a in ("tlsf", "arena", "pool")
                                for p in ("mixed_random", "alternate_holes", "scatter")})
        for row in rows:
            self.assertTrue(row["correct"], f"canary mismatch: {row}")
            if row["allocator"] == "tlsf":
                self.assertTrue(row["tlsf_ok"], row)

    def test_pinned_tlsf_numbers(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        m = rows[("tlsf", "mixed_random")]
        self.assertEqual((m["live_blocks"], m["requested"], m["free_blocks"], m["internal_overhead"]),
                         (184, 46368, 23, 432))
        h = rows[("tlsf", "alternate_holes")]
        self.assertEqual((h["free_blocks"], h["largest_free"], h["refused"]), (64, 256, 0))
        s = rows[("tlsf", "scatter")]
        self.assertEqual((s["free_blocks"], s["largest_free"], s["free_bytes"]), (51, 712, 13416))

    def test_pinned_arena_pool_numbers(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        m = rows[("arena", "mixed_random")]
        self.assertEqual((m["refused"], m["internal_overhead"], m["free_bytes"]), (137, 52936, 0))
        h = rows[("arena", "alternate_holes")]
        self.assertEqual((h["live_blocks"], h["internal_overhead"]), (64, 16384))
        pm = rows[("pool", "mixed_random")]
        self.assertEqual((pm["refused"], pm["internal_overhead"]), (153, 55088))
        ph = rows[("pool", "alternate_holes")]
        self.assertEqual((ph["free_blocks"], ph["largest_free"]), (192, 256))
        ps = rows[("pool", "scatter")]
        self.assertEqual((ps["free_blocks"], ps["largest_free"]), (960, 64))

    def test_tlsf_holes_do_not_merge_and_scatter_coalesces(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        holes = rows[("tlsf", "alternate_holes")]
        self.assertLess(holes["largest_free"], 512)  # isolated by live neighbours
        scatter = rows[("tlsf", "scatter")]
        self.assertLess(scatter["free_blocks"], 192)  # adjacent holes coalesced


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    unittest.main()
