"""ARMv6 allocator instruction counters and in-guest fragmentation probes."""
import argparse
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

TLSF, ARENA, POOL = 0, 1, 2
SIZES = (16, 64, 256, 1024, 4096)
PATTERN = 32


class AllocCalls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects.json"), config)
        self.meter = Meter(w.build("AllocProbeTest"))
        self.cpu = self.meter.cpu
        self.regions = {}
        for which in (TLSF, ARENA, POOL):
            lo = self("_probe_limit_lo", (which,))[0]
            hi = self("_probe_limit_hi", (which,))[0]
            need(lo and hi > lo, "probe limits")
            self.regions[which] = (lo, hi)
        # Probe state (control struct, free list, counters) lives in the image's
        # writable segments; buffers are statics inside them. Allowing writes
        # across writable segments but not into code/stack is the honest
        # envelope here; overlap between blocks is checked by canaries instead.
        writable = [(va, va + size)
                    for (va, size), (_, _, _, prot) in zip(self.meter.img.vm, self.meter.img.segs)
                    if prot & 2]
        self.bounds = [(lo, hi, True) for lo, hi in writable]
        self.bounds += [(lo, hi, True) for lo, hi in self.regions.values()]

    def __call__(self, name, args=()):
        """One metered guest call; returns (r0, r1); call metrics() after."""
        return self.meter.call(name, args, getattr(self, "bounds", []))

    def counters(self):
        """Instruction and memory cost of one alloc/free call per allocator."""
        rows = []
        for n in SIZES + (0,):
            self("_probe_tlsf_reset")
            p = self("_probe_tlsf_alloc", (n,))[0]
            alloc_row = None
            need((p != 0) == (n != 0), f"tlsf alloc({n}) unexpected {p:#x}")
            if not p:
                continue
            lo, hi = self.regions[TLSF]
            need(lo <= p < hi and p % 8 == 0, "tlsf pointer")
            q, _ = self("_probe_tlsf_alloc", (n,))
            need(q != p, "tlsf blocks must be distinct before free")
            first = bytes((i * 13 + 5) & 255 for i in range(n))
            second = bytes((i * 7 + 11) & 255 for i in range(n))
            self.cpu.mem_write(p, first)
            self.cpu.mem_write(q, second)
            need(bytes(self.cpu.mem_read(p, n)) == first and
                 bytes(self.cpu.mem_read(q, n)) == second, "tlsf block overlap")
            self("_probe_tlsf_free", (p,))
            free_row = self.meter.metrics()
            need(self("_probe_tlsf_free", (q,))[0] == 0, "tlsf free rc")
            need(self("_probe_tlsf_alloc", (n,))[0] != 0, "re-alloc after free")
            rows.append(dict(allocator="tlsf", operation="alloc", size=n, **(alloc_row or self.meter.metrics())))
            rows.append(dict(allocator="tlsf", operation="free", size=n, **free_row))
        base = self.regions[ARENA][0]
        for n in (16, 256, 1024):
            self("_probe_arena_reset")
            p = self("_probe_arena_alloc", (n,))[0]
            alloc_row = self.meter.metrics()
            need(p == base, "arena bump must rewind to base")
            rows.append(dict(allocator="arena", operation="alloc", size=n, **alloc_row))
            self("_probe_arena_reset")
            rows.append(dict(allocator="arena", operation="reset", size=0,
                             **self.meter.metrics()))
        self("_probe_pool_reset")
        slots = []
        alloc_row = None
        for i in range(4):
            p = self("_probe_pool_alloc")[0]
            alloc_row = self.meter.metrics()
            lo, hi = self.regions[POOL]
            need(p and p not in slots and p % 4 == 0 and
                 lo <= p < hi and (p - lo) % 32 == 0, "pool slot")
            slots.append(p)
        if alloc_row:
            rows.append(dict(allocator="pool", operation="alloc", size=32, **alloc_row))
        self("_probe_pool_free", (slots[0],))
        rows.append(dict(allocator="pool", operation="free", size=32,
                         **self.meter.metrics()))
        need(self("_probe_pool_free", (slots[1],))[0] == 0, "pool free rc")
        need(self("_probe_pool_alloc")[0] == slots[1], "pool LIFO reuse")
        self("_probe_pool_reset")
        rows.append(dict(allocator="pool", operation="reset", size=0,
                         **self.meter.metrics()))
        self("_probe_tlsf_reset")
        rows.append(dict(allocator="tlsf", operation="reset", size=0,
                         **self.meter.metrics()))
        return rows

    def fragmentation(self):
        """Free-run landscape around the alternating-hole pattern, in guest."""
        self("_probe_tlsf_reset")
        blocks = []
        for i in range(PATTERN):
            n = 16 + (i % 8) * 32
            p = self("_probe_tlsf_alloc", (n,))[0]
            need(p, "pattern block")
            self.cpu.mem_write(p, bytes([(0x41 + i) & 255] * n))
            blocks.append((p, n))
        tails = []
        while len(tails) < 8:
            m = self("_probe_tlsf_max", (16384,))[0]
            if m < 16:
                break
            t = self("_probe_tlsf_alloc", (m,))[0]
            need(t, "tail block")
            self.cpu.mem_write(t, bytes([0xB0 + len(tails)]) * m)
            tails.append((t, m))
        rows = [dict(stage="packed", largest=0, probe_hooks=0)]
        rows[-1]["largest"] = self("_probe_tlsf_max", (16384,))[0]
        rows[-1]["probe_hooks"] = self.meter.hooks
        need(rows[0]["largest"] < 16, "pool tail not consumed")
        for i in range(0, PATTERN, 2):
            need(self("_probe_tlsf_free", (blocks[i][0],))[0] == 0, "free even")
        for i in range(1, PATTERN, 2):
            p, n = blocks[i]
            need(bytes(self.cpu.mem_read(p, n)) == bytes([(0x41 + i) & 255] * n), "canary odd")
        rows.append(dict(stage="alternating_holes",
                         largest=self("_probe_tlsf_max", (16384,))[0],
                         probe_hooks=self.meter.hooks))
        for i in range(1, PATTERN, 2):
            need(self("_probe_tlsf_free", (blocks[i][0],))[0] == 0, "free odd")
        rows.append(dict(stage="coalesced_pattern",
                         largest=self("_probe_tlsf_max", (16384,))[0],
                         probe_hooks=self.meter.hooks))
        for t, _ in tails:
            need(self("_probe_tlsf_free", (t,))[0] == 0, "free tail")
        rows.append(dict(stage="all_freed",
                         largest=self("_probe_tlsf_max", (16384,))[0],
                         probe_hooks=self.meter.hooks))
        return rows


class AllocProbe(unittest.TestCase):
    def test_counters_and_fragmentation(self):
        frag = {}
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = AllocCalls(config)
                rows = calls.counters()
                need(all(r["code_hooks"] > 0 for r in rows), "counter rows")
                f = calls.fragmentation()
                by_stage = {r["stage"]: r["largest"] for r in f}
                need(by_stage["packed"] < 16, "packed")
                need(128 <= by_stage["alternating_holes"] <= 256, "holes isolated")
                need(by_stage["coalesced_pattern"] >= 4096, "pattern coalesced")
                need(by_stage["all_freed"] >= 8192, "whole pool coalesced")
                frag[config] = f
        stages = lambda rows: [{r["stage"]: r["largest"]} for r in rows]
        need(stages(frag["release"]) == stages(frag["debug"]),
             "fragmentation differs between builds")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = AllocCalls("release")
    counters = calls.counters()
    write_report("alloc_guest", dict(platform="unicorn_arm1176_not_iphone",
                                     profile="release_-Os",
                                     metric="guest_instruction_hooks_and_memory_hooks_not_cycles"),
                 counters)
    frag = calls.fragmentation()
    write_report("alloc_frag", dict(platform="unicorn_arm1176_not_iphone",
                                    profile="release_-Os",
                                    metric="largest_allocatable_bytes_by_probe_not_cycles"),
                 frag)
    print(f"alloc_guest: {len(counters)} rows, alloc_frag: {len(frag)} rows written to out/research")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
