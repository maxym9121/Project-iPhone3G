"""Paired ARM1176 Unicorn measurements, not cycles or phone results.
Run from root: PYTHONPATH=.local/runtime python native/tests_lz4_j5.py
The alternate TU replaces, never supplements, vendored lz4.c in memory.
"""
import unittest
from pathlib import Path

from guest_metrics import Meter
from legacy import Workspace
from tests_platform import run_diagnose

OUT = Path('out/exp/j5')
SRC, DST, STATE = 0x100000, 0x120000, 0x140000


def build(profile, variant):
    w = Workspace(Path('diagnostics/projects.json'), profile, out=OUT/profile/variant)
    sources = w.projects['LZ4Test']['sources']
    if variant == 'j5':
        sources[sources.index('../research/vendor/lz4/lz4.c')] = '../research/lz4_j5.c'
    return w.build('LZ4Test')


class Codec:
    def __init__(self, path):
        self.m = Meter(path)
        self.cpu = self.m.cpu
        for addr in (SRC, DST, STATE):
            self.cpu.mem_map(addr, 0x5000)
        self.ro = [(a, a+n, False) for (a, n), (_, _, _, prot) in
                   zip(self.m.img.vm, self.m.img.segs) if prot == 5]
        self.state = self.m.call('_LZ4_sizeofState', (), self.ro)[0]

    def call(self, encode, data, cap, i=0, j=0):
        src, dst = SRC+i, DST+j+4
        self.cpu.mem_write(src, data)
        self.cpu.mem_write(dst-1, b'\xa5'*(cap+2))
        bounds = self.ro + [(src, src+len(data), False), (dst, dst+cap, True)]
        args = (src, dst, len(data), cap)
        if encode:
            name = '_LZ4_compress_fast_extState'
            bounds.append((STATE, STATE+self.state, True))
            args = (STATE, *args, 1)
        else:
            name = '_LZ4_decompress_safe'
        rc = self.m.call(name, args, bounds)[0]
        if self.cpu.mem_read(dst-1, 1) != b'\xa5' or self.cpu.mem_read(dst+cap, 1) != b'\xa5':
            raise AssertionError("destination canary")
        if rc >= 2**31:
            rc -= 2**32
        return rc, bytes(self.cpu.mem_read(dst, max(rc, 0))), self.m.hooks


def corpus(n):
    x = 0x12345678
    buf = bytearray()
    for _ in range(n):
        x = (1664525*x+1013904223) & 0xffffffff
        buf.append(x >> 24)
    yield 'random', bytes(buf)
    yield 'ramp', bytes(i % 16 for i in range(n))
    yield 'zero', bytes(n)
    yield 'mixed', bytes(90 if i % 16 else b for i, b in enumerate(buf))


class HotLoops(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.pair = []
        for variant in ('base', 'j5'):
            path = build('release', variant)
            cls.pair.append(Codec(path))
            for p in (path, build('debug', variant)):
                if run_diagnose(p, 50000000) != 0:
                    raise AssertionError(str(p))

    def test_matrix(self):
        totals = [0]*4
        print('pattern n packed enc_base enc_j5 dec_base dec_j5')
        for n in (64, 512, 4096, 16384):
            for label, raw in corpus(n):
                enc = [c.call(True, raw, n+n//255+16) for c in self.pair]
                self.assertGreater(enc[0][0], 0)
                self.assertEqual(enc[0][:2], enc[1][:2])
                dec = [c.call(False, enc[0][1], n) for c in self.pair]
                for r in dec:
                    self.assertEqual(r[:2], (n, raw))
                counts = [r[2] for r in enc+dec]
                print(label, n, enc[0][0], *counts)
                totals = [a+b for a, b in zip(totals, counts)]
        print('total', *totals)
        self.assertTrue(all(totals))


    def test_in_place_literals(self):
        # Single final literal sequence, valid in-place decoding margin.
        c = self.pair[1]
        raw = bytes(range(128))
        block = bytes([0xf0, 113]) + raw
        src = DST + 32
        c.cpu.mem_write(src, block)
        rc, _ = c.m.call('_LZ4_decompress_safe', (src, DST, len(block), len(raw)),
                         c.ro + [(src, src+len(block), False), (DST, DST+len(raw), True)])
        self.assertEqual(rc, len(raw))
        self.assertEqual(c.cpu.mem_read(DST, rc), raw)

    def test_guards(self):
        c = self.pair[1]
        for k, n in enumerate((0, 1, 4, 7, 8, 12, 13, 14, 15, 16, 17, 31, 32, 63, 64, 65, 255, 270)):
            raw = next(corpus(n))[1]
            i, j = k % 4, k//4 % 4
            size, block, _ = c.call(True, raw, n+n//255+16, i, j)
            self.assertGreater(size, 0)
            self.assertEqual(c.call(True, raw, size, i, j)[:2], (size, block))
            self.assertEqual(c.call(True, raw, size-1, i, j)[0], 0)
            self.assertEqual(c.call(False, block, n, j, i)[:2], (n, raw))
            self.assertLess(c.call(False, block[:-1], n, j, i)[0], 0)
            if n:
                self.assertLess(c.call(False, block, n-1, j, i)[0], 0)
        for offset in range(1, 17):
            seed = bytes(range(offset))
            block = bytes([min(offset, 15)*16+15])
            if offset >= 15:
                block += bytes([offset-15])
            block += seed + bytes([offset, 0, 110]) + b'\x50abcde'
            raw = seed + (seed*129)[:129] + b'abcde'
            for codec in self.pair:
                self.assertEqual(codec.call(False, block, len(raw), offset%4, offset//4%4)[:2],
                                 (len(raw), raw))


if __name__ == '__main__':
    unittest.main()
