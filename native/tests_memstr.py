"""A32 functional checks and guest instruction counts, not cycle estimates."""
import argparse
import json
import sys
import unittest
from pathlib import Path

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
    UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
    UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_SP)
from image32 import need
from legacy import Workspace
from tests_platform import guest

PAGE = 4096
LEFT = 0x6001000
RIGHT = 0x6011000
SAVED = (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
         UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11)

# Stage 1.2j-4: isolated workspace (parallel subagents own the standard
# out/platform tree) and a project-local manifest: diagnostics/projects.json
# is off limits here, so the MemoryStringTest entry is mirrored in
# research/mopt_manifest.json with the memopt_* sources and MEMOPT_SOURCES
# defined (the platform build compiles the guarded diagnose additions out).
MANIFEST = Path('research/memopt_manifest.json')
OUTDIR = Path('out/exp/j4_mem')

# Word-granularity overread allowance per (op, variant): word-at-a-time
# implementations may read the remainder of the word containing the
# terminating NUL, but no read can cross the NUL's page (forward reads
# from word-aligned addresses, see research/memopt_str.s). Everything not
# listed is byte-exact.
OVERREAD = {('length', 'opt'): 4, ('compare', 'opt'): 8}


def allow_hi(start, nbytes, gran):
    """Highest readable byte end for word-granularity overread policies."""
    if gran == 1:
        return start + nbytes
    return (start + nbytes + gran - 1) & ~(gran - 1)


class Calls:
    def __init__(self, config, workspace=None):
        w = workspace if workspace is not None else Workspace(MANIFEST, config, out=str(OUTDIR))
        path = w.dest('MemoryStringTest')
        from isa import scan
        self.img, self.u, self.end = guest(path)
        self.listing = scan(w.verify('MemoryStringTest'))
        self.literals = [(va + pos - off, va + pos - off + n)
                         for pos, n, _ in self.img.literals
                         for va, off, length, _ in self.img.segs if off <= pos and pos+n <= off+length]
        for addr in (LEFT, RIGHT):
            self.u.mem_map(addr, PAGE)
        self.u.hook_add(UC_HOOK_CODE, self.code)
        self.u.hook_add(UC_HOOK_MEM_READ, self.mem)
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.mem)

    def code(self, u, pc, size, _):
        need(pc in self.listing and size == 4 and not (u.reg_read(UC_ARM_REG_CPSR) & 32), 'not audited A32')
        self.count += 1

    def mem(self, u, access, addr, size, value, _):
        write = access == UC_MEM_WRITE
        if not write and any(lo <= addr and addr + size <= hi for lo, hi in self.literals):
            self.literal_bytes += size
            return
        if self.end - PAGE <= addr and addr + size <= self.end:
            self.stack_bytes += size
            return
        need(any(lo <= addr and addr + size <= hi and (not write or writable)
                 for lo, hi, writable in self.bounds), f'out of range {addr:#x}+{size}, write={write}')
        self.data_bytes += size

    def call_sym(self, symbol, args, bounds):
        self.bounds = bounds
        self.count = self.stack_bytes = self.data_bytes = self.literal_bytes = 0
        u = self.u
        u.reg_write(UC_ARM_REG_CPSR, 0x13)
        for i, reg in enumerate(SAVED):
            u.reg_write(reg, 0xbeef0000 + i)
        for reg, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2), args):
            u.reg_write(reg, value & 0xffffffff)
        u.reg_write(UC_ARM_REG_LR, self.end)
        u.reg_write(UC_ARM_REG_SP, self.end)
        u.emu_start(self.img.syms[symbol][0], self.end, count=100000)
        need(u.reg_read(UC_ARM_REG_PC) == self.end and u.reg_read(UC_ARM_REG_SP) == self.end, 'return/stack')
        need(all(u.reg_read(reg) == 0xbeef0000 + i for i, reg in enumerate(SAVED)), 'callee-saved registers')
        return u.reg_read(UC_ARM_REG_R0)

    def call(self, operation, variant, args, bounds):
        return self.call_sym(f'_mem_{operation}_{variant}', args, bounds)

    def check(self, op, variant, size, x, y):
        u = self.u
        guard = b'\xa5' * PAGE
        u.mem_write(LEFT, guard)
        u.mem_write(RIGHT, guard)
        s, d = LEFT + x, RIGHT + y
        src = bytes((i * 37 + 3) & 255 for i in range(size))
        if op == 'copy':
            if size: u.mem_write(s, src)
            result = self.call(op, variant, (d, s, size), [(s, s+size, False), (d, d+size, True)])
            expect = src
        elif op == 'fill':
            result = self.call(op, variant, (d, -257, size), [(d, d+size, True)])
            expect = b'\xff' * size
        elif op in ('length', 'compare'):
            text = bytes((i * 19 + 128) % 255 + 1 for i in range(size)) + b'\0'
            u.mem_write(s, text)
            gran = OVERREAD.get((op, variant), 1)
            bounds = [(s, allow_hi(s, len(text), gran), False)]
            if op == 'length':
                need(self.call(op, variant, (s, 0, 0), bounds) == size, 'strlen result')
            else:
                u.mem_write(d, text)
                bounds.append((d, allow_hi(d, len(text), gran), False))
                need(self.call(op, variant, (s, d, 0), bounds) == 0, 'strcmp equality')
            return
        elif op == 'strncmp':
            # Bounded compare of equal prefixes; the NUL sits at width-1,
            # one byte beyond the bound, and must not be read.
            text = bytes((i * 19 + 128) % 255 + 1 for i in range(size)) + b'\0'
            u.mem_write(s, text)
            u.mem_write(d, text)
            need(self.call(op, variant, (s, d, size), [(s, s+size, False), (d, d+size, False)]) == 0,
                 'strncmp equality')
            return
        elif op == 'memcmp':
            u.mem_write(s, src)
            u.mem_write(d, src)
            need(self.call(op, variant, (s, d, size), [(s, s+size, False), (d, d+size, False)]) == 0,
                 'memcmp equality')
            return
        else:  # memchr
            absent = 0  # the content formula never produces 0
            u.mem_write(s, src)
            need(self.call(op, variant, (s, absent, size), [(s, s+size, False)]) == 0,
                 'memchr absent -> NULL')
            for k in {0, 1, size // 2, size - 1}:
                if not 0 <= k < size: continue
                need(self.call(op, variant, (s, src[k], size), [(s, s+size, False)]) == s + k,
                     'memchr hit position')
            return
        need(result == d, 'wrong return pointer')
        destination = guard[:y] + expect + guard[y+size:]
        need(u.mem_read(RIGHT, PAGE) == destination, 'wrong bytes or overwritten canaries')
        source = guard[:x] + src + guard[x+size:] if op == 'copy' else guard
        need(u.mem_read(LEFT, PAGE) == source, 'source changed')

    def mismatch(self, variant):
        cases = [(b'\xff\0', b'\x01\0', 254), (b'aa\0', b'ab\0', -1),
                 (b'a\0', b'aa\0', -97), (b'aa\0', b'a\0', 97)]
        for i in (4, 15, 16, 63, 64, 255):
            cases.append((b'a' * i + b'\xff\0', b'a' * i + b'\x01z\0', 254))
        for a, b, result in cases:
            # Only bytes through the mismatch are allowed to be read.
            n = next(i+1 for i, (x, y) in enumerate(zip(a, b)) if x != y)
            s, d = LEFT + PAGE - len(a), RIGHT + PAGE - len(b)
            self.u.mem_write(s, a)
            self.u.mem_write(d, b)
            gran = OVERREAD.get(('compare', variant), 1)
            need(self.call('compare', variant, (s, d, 0),
                           [(s, allow_hi(s, n, gran), False), (d, allow_hi(d, n, gran), False)]) ==
                 result & 0xffffffff, 'strcmp mismatch')

    def bounded(self, variant_kind):
        """strncmp/memcmp/memchr mismatch and boundary semantics."""
        u = self.u
        cases = [
            # (a, b, n, kind, expected) - kind: strncmp/memcmp/memchr(c)
            (b'abc\0', b'abd\0', 0, ('strncmp', 0)),            # n = 0 -> 0
            (b'abc\0', b'abd\0', 2, ('strncmp', 0)),            # difference beyond n
            (b'abc\0', b'abd\0', 3, ('strncmp', -1)),           # mismatch at last byte
            (b'abc\0', b'abd\0', 4, ('strncmp', -1)),
            (b'a\0X', b'a\0Y', 4, ('strncmp', 0)),              # NUL stops the compare
            (b'a\0X', b'b\0Y', 4, ('strncmp', -1)),
            (b'', b'', 0, ('strncmp', 0)),
            (b'\0a', b'\0b', 2, ('strncmp', 0)),
            (b'abc\0', b'abd\0', 0, ('memcmp', 0)),
            (b'abc\0', b'abd\0', 3, ('memcmp', 0)),             # c vs c: not compared
            (b'abc\0', b'abd\0', 4, ('memcmp', -1)),            # \0 < d
            (b'a\0X', b'a\0Y', 4, ('memcmp', -1)),              # X < Y
            (b'a\0Y', b'a\0X', 4, ('memcmp', 1)),
            (b'\xffabc', b'\x01abc', 4, ('memcmp', 1)),         # unsigned compare
            (b'', b'', 0, ('memcmp', 0)),
            (b'aXc', b'aYc', 3, ('memcmp', 1)),
            (b'abc\0', b'abc\0', 0, ('memchr', ord('a'))),      # n = 0 -> NULL
            (b'abc\0', b'abc\0', 1, ('memchr', ord('d'))),      # absent -> NULL
            (b'a\0X', b'a\0X', 3, ('memchr', ord('X'))),        # memchr ignores NUL
            (b'a\0X', b'a\0X', 2, ('memchr', ord('X'))),        # beyond the bound
            (b'\0a\0', b'\0a\0', 3, ('memchr', 0)),             # hit the NUL itself
            (b'aaa', b'aaa', 3, ('memchr', ord('a'))),
        ]
        for a, b, n, (kind, probe) in cases:
            s, d = LEFT + PAGE - max(len(a), 1), RIGHT + PAGE - max(len(b), 1)
            u.mem_write(s, a)
            u.mem_write(d, b)
            bounds = [(s, s+n, False)] if kind == 'memchr' else [(s, s+n, False), (d, d+n, False)]
            if kind == 'strncmp':
                got = self.call('strncmp', variant_kind, (s, d, n), bounds)
                need(got == probe & 0xffffffff, f'strncmp {a!r}/{b!r}/{n} -> {got}')
            elif kind == 'memcmp':
                got = self.call('memcmp', variant_kind, (s, d, n), bounds)
                sign = (got > 0x7fffffff) and -1 or (got != 0 and 1 or 0)
                need(sign == probe, f'memcmp {a!r}/{b!r}/{n} -> {got}')
            else:
                got = self.call('memchr', variant_kind, (s, probe, n), bounds)
                index = a[:n].find(bytes((probe,)))
                want = s + index if index >= 0 else 0
                need(got == want, f'memchr {a!r}/{n}/{probe} -> {got:#x} want {want:#x}')
        # string funcs placed at page-start edges too
        for a, b, n in ((b'abcd\0', b'abce\0', 4), (b'a\0bcd', b'a\0bce', 6)):
            s, d = LEFT, RIGHT
            u.mem_write(s, a)
            u.mem_write(d, b)
            if variant_kind == 'opt':
                need(self.call('strncmp', 'opt', (s, d, n), [(s, s+n, False), (d, d+n, False)]) ==
                     0xffffffff & -1, 'strncmp page-start mismatch')
            else:
                need(self.call('memcmp', variant_kind, (s, d, n), [(s, s+n, False), (d, d+n, False)]) != 0,
                     'memcmp page-start mismatch')


OPS = ('copy', 'fill', 'length', 'compare', 'strncmp', 'memcmp', 'memchr')
VARIANTS = ('c', 'a32')
# Stage 1.2i-1/1.2j-4: per-operation implementation sets.
OP_VARIANTS = {
    'copy': ('c', 'a32', 'am', 'hyb64p0', 'hyb64p1', 'hyb64p2', 'hyb128'),
    'fill': ('c', 'a32', 'am'),
    'length': ('c', 'a32', 'opt'),
    'compare': ('c', 'a32', 'opt'),
    'strncmp': ('c', 'opt'),
    'memcmp': ('c', 'am'),
    'memchr': ('c', 'opt'),
}

DIV_EDGES = ((0, 0), (0, 1), (0, 7), (1, 0), (1, 1), (1, 7), (7, 0), (2, 2),
             (1000000007, 7), (0x7fffffff, 1), (0x7fffffff, 0x7fffffff),
             (0x7fffffff, 2), (0x80000000, 1), (0x80000000, 0x80000000),
             (0x80000000, 0xffffffff), (0xffffffff, 0xffffffff),
             (0xffffffff, 3), (0xffffffff, 0x10000), (0x80000000, 2),
             (0xfffffff0, 16), (0x55555556, 3), (0x10000, 0x100))


class MemoryStrings(unittest.TestCase):
    def test_guard_pages_and_access_bounds(self):
        for config in ('release', 'debug'):
            with self.subTest(config=config):
                calls = Calls(config)
                for variant in VARIANTS:
                    calls.mismatch(variant)
                for variant in ('opt',):
                    calls.mismatch(variant)
                for calls_bounded in (('opt', 'am')):
                    calls.bounded(calls_bounded)
                for op in OPS:
                    for variant in OP_VARIANTS[op]:
                        for n in (*range(18), 31, 32, 33, 63, 64, 65, 255, 256, 257, 1024):
                            width = n + (op in ('length', 'compare', 'strncmp'))
                            for x in (0, PAGE-width):
                                for y in (0, PAGE-width):
                                    calls.check(op, variant, n, x, y)
                        for x in range(4):
                            for y in range(4):
                                calls.check(op, variant, 65, x+4, y+4)

    def test_division_semantics(self):
        """divstd C vs memopt A32: edges plus a deterministic LCG sample."""
        pairs = list(DIV_EDGES)
        lcg = 0x12345678
        for _ in range(160):
            lcg = (lcg * 1664525 + 1013904223) & 0xffffffff
            num = lcg
            lcg = (lcg * 1664525 + 1013904223) & 0xffffffff
            den = lcg | 1
            pairs.append((num, den))
            pairs.append((num, lcg & 0xffff))
            pairs.append((num & 0xffff, lcg | 1))
        for config in ('release', 'debug'):
            with self.subTest(config=config):
                calls = Calls(config)
                rem = RIGHT + 256
                for num, den in pairs:
                    # C divstd symbols carry the compiler's Mach-O underscore:
                    # __udivsi3 -> ___udivsi3.
                    q = calls.call_sym('_memopt_udivsi3', (num, den), [])
                    qc = calls.call_sym('___udivsi3', (num, den), [])
                    need(q == qc, f'udiv {num}/{den}: {q} vs {qc}')
                    r = calls.call_sym('_memopt_umodsi3', (num, den), [])
                    rc = calls.call_sym('___umodsi3', (num, den), [])
                    need(r == rc, f'umod {num}/{den}')
                    ds = calls.call_sym('_memopt_divsi3', (num, den), [])
                    dsc = calls.call_sym('___divsi3', (num, den), [])
                    need(ds == dsc, f'div {num}/{den}')
                    ms = calls.call_sym('_memopt_modsi3', (num, den), [])
                    msc = calls.call_sym('___modsi3', (num, den), [])
                    need(ms == msc, f'mod {num}/{den}')
                    q4 = calls.call_sym('_memopt_udivmodsi4', (num, den, rem), [(rem, rem+4, True)])
                    q4c = calls.call_sym('___udivmodsi4', (num, den, rem+8), [(rem+8, rem+12, True)])
                    need(q4 == q4c, f'udivmod {num}/{den}')
                    need(int.from_bytes(calls.u.mem_read(rem, 4), 'little') ==
                         int.from_bytes(calls.u.mem_read(rem+8, 4), 'little'), 'udivmod rem')
                    dm = calls.call_sym('_memopt_divmodsi4', (num, den, rem+16), [(rem+16, rem+20, True)])
                    dmc = calls.call_sym('___divmodsi4', (num, den, rem+24), [(rem+24, rem+28, True)])
                    need(dm == dmc, f'divmod {num}/{den}')
                    need(int.from_bytes(calls.u.mem_read(rem+16, 4), 'little') ==
                         int.from_bytes(calls.u.mem_read(rem+24, 4), 'little'), 'divmod rem')

    def test_diagnose_hooks_and_result(self):
        """MemoryStringTest diagnose (own manifest): PASS and hook budget."""
        for config in ('release', 'debug'):
            with self.subTest(config=config):
                w = Workspace(MANIFEST, config, out=str(OUTDIR))
                img, u, end = guest(w.dest('MemoryStringTest'))
                cell = [0]

                def hook(_t, _pc, _size, _):
                    cell[0] += 1
                u.hook_add(UC_HOOK_CODE, hook)
                u.reg_write(UC_ARM_REG_SP, end)
                u.reg_write(UC_ARM_REG_LR, end)
                u.emu_start(img.syms['_diagnose'][0], end, count=20000000)
                need(u.reg_read(UC_ARM_REG_PC) == end, 'diagnose returned')
                need(u.reg_read(UC_ARM_REG_R0) == 0, f'diagnose rc {u.reg_read(UC_ARM_REG_R0)}')
                need(cell[0] < 20000000, 'diagnose budget')
                print(f'diagnose[{config}]: {cell[0]} instruction hooks')


def report():
    """Hook/data-byte tables into out/exp/j4_mem/ (fixed reports untouched)."""
    OUTDIR.mkdir(parents=True, exist_ok=True)
    calls = Calls('release')
    rows = []
    offsets = {'fill': ((0, 0), (0, 1)), 'length': ((0, 0), (1, 0)),
               'strncmp': ((0, 0), (1, 1)), 'memcmp': ((0, 0), (1, 1)),
               'memchr': ((0, 0), (1, 1))}
    for op in OPS:
        for n in (0, 1, 4, 16, 64, 256, 1024):
            for x, y in offsets.get(op, ((0, 0), (1, 1), (1, 2))):
                for variant in OP_VARIANTS[op]:
                    calls.check(op, variant, n, x, y)
                    rows.append(dict(operation=op, size=n, first_offset=None if op == 'fill' else x,
                                     second_offset=None if op == 'length' else y,
                                     implementation=variant, guest_code_hooks=calls.count,
                                     data_bytes=calls.data_bytes, stack_bytes=calls.stack_bytes,
                                     literal_bytes=calls.literal_bytes))
    # division hook samples: small / large / random divisors
    div_rows = []
    samples = ((7, 1), (7, 7), (100, 7), (3, 100), (1000000007, 7),
               (0x7fffffff, 0x2f), (0xdeadbeef, 12345), (0x80000000, 0xffffffff))
    for num, den in samples:
        row = dict(num=num, den=den)
        for name in ('__udivsi3', '_memopt_udivsi3', '__divsi3', '_memopt_divsi3',
                     '__umodsi3', '_memopt_umodsi3'):
            calls.call_sym(name, (num, den), [])
            row[name] = calls.count
        div_rows.append(row)
    # static code sizes per symbol of interest
    syms = {}
    text_addrs = sorted(a for a, (_, _, t) in calls.img.syms.items()
                        if a in calls.listing or True for a in [a])  # placeholder removed below
    names = sorted(calls.img.syms)
    for i, name in enumerate(names):
        addr = calls.img.syms[name][0]
        nxt = min((calls.img.syms[o][0] for o in names if calls.img.syms[o][0] > addr), default=None)
        if nxt is None:
            continue
        count = sum(1 for a in calls.listing if addr <= a < nxt)
        syms[name] = dict(address=addr, instructions=count, bytes=(nxt - addr))
    keep = [n for n in syms if any(k in n for k in
            ('length_opt', 'compare_opt', 'strncmp_opt', 'memchr_opt', 'memcmp_am',
             'memopt_udivsi3', 'memopt_divsi3', 'memopt_umodsi3', 'memopt_modsi3',
             'memopt_udivmodsi4', 'memopt_divmodsi4', 'udivsi3', 'divsi3',
             'memopt_vfp', 'length_a32', 'compare_a32'))]
    payload = dict(stage='1.2j-4', platform='unicorn_arm1176_not_iphone',
                   metric='guest_instruction_hooks_and_memory_bytes_not_cycles',
                   rows=rows, division=div_rows,
                   sizes={k: syms[k] for k in keep if k in syms})
    (OUTDIR / 'memopt_report.json').write_text(json.dumps(payload, indent=1))
    print(f'memopt: {len(rows)} comparisons, {len(div_rows)} division samples -> {OUTDIR}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--report', action='store_true')
    args = parser.parse_args()
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    if not result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
