"""Stage 1.2g-1 correctness gate: run from the repository root.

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

ROOT = Path(__file__).resolve().parent.parent
EXPECTED_ALLOCATORS = {"malloc", "arena", "pool"}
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

    def test_tlsf_explicitly_pending_not_faked(self):
        notes = " ".join(self.payload["meta"].get("notes", []))
        self.assertIn("tlsf", notes.lower())
        self.assertIn("not_implemented", notes.lower())

    def test_json_csv_outputs_match_row_count(self):
        out_dir = ROOT / "out" / "research"
        data = json.loads((out_dir / "alloc_bench.json").read_text())
        csv_lines = (out_dir / "alloc_bench.csv").read_text().strip().splitlines()
        self.assertEqual(len(data["results"]), len(csv_lines) - 1)  # minus header


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    unittest.main()
