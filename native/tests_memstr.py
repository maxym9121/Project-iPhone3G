"""A32 functional checks and guest instruction counts, not cycle estimates."""
import argparse
import json
import sys
import unittest
from pathlib import Path

from capstone.arm import ARM_INS_B, ARM_INS_BL, ARM_INS_BX, ARM_INS_PLD
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
    UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
    UC_ARM_REG_D8, UC_ARM_REG_D15, UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_SP)
from image32 import need
from legacy import Workspace
from tests_platform import guest

PAGE = 4096
LEFT = 0x6001000
RIGHT = 0x6011000
SAVED = (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
         UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11, *range(UC_ARM_REG_D8, UC_ARM_REG_D15+1))

# Keep builds isolated while sharing the canonical package manifest.
MANIFEST = Path('diagnostics/projects.json')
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
        w = workspace if workspace is not None else Workspace(MANIFEST, config, out=OUTDIR/config)
        path = w.build('MemoryStringTest')
        from isa import scan
        self.img, self.u, self.end = guest(path)
        self.listing = scan(w.verify('MemoryStringTest'))
        self.branches = {pc for pc, ins in self.listing.items()
                         if ins.id in (ARM_INS_B, ARM_INS_BL, ARM_INS_BX)}
        self.prefetches = {pc for pc, ins in self.listing.items() if ins.id == ARM_INS_PLD}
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
        self.branch_hooks += pc in self.branches
        self.pld_hooks += pc in self.prefetches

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
        self.data_hooks += 1

    def call_sym(self, symbol, args, bounds):
        self.bounds = bounds
        self.branch_hooks = self.pld_hooks = self.data_hooks = 0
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
        if operation == 'copy' and variant.startswith('vfp_'):
            return self.call_sym('_memopt_'+variant, args, bounds)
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
            # An equal prefix with no NUL must stop exactly at the bound.
            text = bytes((i * 19 + 128) % 255 + 1 for i in range(size))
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
            data = bytes((i % 255) + 1 for i in range(size))
            u.mem_write(s, data)
            need(self.call(op, variant, (s, 0, size), [(s, s+size, False)]) == 0,
                 'memchr absent -> NULL')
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
            # Permit only the containing aligned word/pair for word-at-a-time variants.
            n = next(i+1 for i, (x, y) in enumerate(zip(a, b)) if x != y)
            s, d = LEFT + PAGE - len(a), RIGHT + PAGE - len(b)
            self.u.mem_write(s, a)
            self.u.mem_write(d, b)
            gran = OVERREAD.get(('compare', variant), 1)
            need(self.call('compare', variant, (s, d, 0),
                           [(s, allow_hi(s, n, gran), False), (d, allow_hi(d, n, gran), False)]) ==
                 result & 0xffffffff, 'strcmp mismatch')

    def bounded(self):
        """strncmp/memcmp/memchr mismatch and boundary semantics."""
        u = self.u
        for x, y in ((0, 0), (1, 1), (2, 3), (0, 4), (7, 7)):
            s, d = LEFT+x, RIGHT+y
            for n in (0, 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 158, 159, 160, 191, 257):
                for i in sorted({0, 1, n//2, n-1, n}):
                    if not 0 <= i <= n: continue
                    a = bytearray(b'b' * (n+1))
                    a[i] = 255
                    b = bytearray(a)
                    b[i] = 1
                    if i > 1 and n % 2:
                        a[1] = b[1] = 0
                    a[-1] = b[-1] = 0
                    u.mem_write(s, bytes(a))
                    u.mem_write(d, bytes(b))
                    limit = min(next(k for k in range(n+1) if not a[k] or a[k]!=b[k])+1, n+1)
                    diff = a[limit-1]-b[limit-1]
                    for kind in ('strncmp', 'memcmp', 'memchr', 'compare'):
                        for v in OP_VARIANTS[kind]:
                            if kind == 'memchr':
                                expected = s+i if i < n else 0
                                got = self.call(kind, v, (s, -1, n), [(s, s+n, False)])
                            else:
                                expected = int(i < n) if kind == 'memcmp' else diff
                                count = limit if kind == 'compare' else n
                                gran = OVERREAD.get((kind, v), 1)
                                bounds = [(p, allow_hi(p, count, gran), False) for p in (s, d)]
                                got = self.call(kind, v, (s, d, n), bounds)
                            need(got == expected, f'{kind}/{v}: {x},{y},{n},{i}: {got} vs {expected}')


OPS = ('copy', 'fill', 'length', 'compare')  # 1.2g optimization-level matrix
VFP = tuple(f'vfp_{n}p{p}' for n in (32, 64, 128) for p in (0, 1))
VARIANTS = ('c', 'a32')
# Stage 1.2i-1/1.2j-4: per-operation implementation sets.
OP_VARIANTS = {
    'copy': ('c', 'a32', 'am', 'hyb64p0', 'hyb64p1', 'hyb64p2', 'hyb128') + VFP,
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
                for variant in OP_VARIANTS['compare']:
                    calls.mismatch(variant)
                calls.bounded()
                for op in OP_VARIANTS:
                    for variant in OP_VARIANTS[op]:
                        for n in (*range(18), 31, 32, 33, 63, 64, 65, 127, 128, 129, 159, 160, 255, 256, 257, 1024):
                            width = n + (op in ('length', 'compare'))
                            for x in (0, PAGE-width):
                                for y in (0, PAGE-width):
                                    calls.check(op, variant, n, x, y)
                        for x in range(5):
                            for y in range(5):
                                calls.check(op, variant, 129, x+4, y+4)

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
                    need(calls.u.reg_read(UC_ARM_REG_R1) == (num % den if den else num),
                         f'udiv remainder {num}/{den}')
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
                    if (num, den) in DIV_EDGES:
                        need(calls.call_sym('_memopt_udivmodsi4', (num, den, 0), []) == q,
                             'udivmod null remainder')
                        need(calls.call_sym('_memopt_divmodsi4', (num, den, 0), []) == ds,
                             'divmod null remainder')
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
        """MemoryStringTest diagnose: PASS and hook budget."""
        for config in ('release', 'debug'):
            with self.subTest(config=config):
                w = Workspace(MANIFEST, config, out=OUTDIR/config)
                img, u, end = guest(w.build('MemoryStringTest'))
                cell = [0]

                def hook(_t, _pc, _size, _):
                    cell[0] += 1
                u.hook_add(UC_HOOK_CODE, hook)
                u.reg_write(UC_ARM_REG_SP, end)
                u.reg_write(UC_ARM_REG_LR, end)
                u.emu_start(img.syms['_diagnose'][0], end, count=24000000)
                need(u.reg_read(UC_ARM_REG_PC) == end, 'diagnose returned')
                need(u.reg_read(UC_ARM_REG_R0) == 0, f'diagnose rc {u.reg_read(UC_ARM_REG_R0)}')
                need(cell[0] < 24000000, 'diagnose budget')
                print(f'diagnose[{config}]: {cell[0]} instruction hooks')


def division_stress():
    """Large direct guest sample against Python integers, outside the hook matrix."""
    from random import Random
    rand = Random(0x1176)
    w = Workspace(MANIFEST, 'release', out=OUTDIR/'stress')
    img, u, end = guest(w.build('MemoryStringTest'))
    rem = end - 1024
    mask = 0xffffffff
    def signed(n):
        return (n ^ 0x80000000) - 0x80000000

    for i in range(200000):
        a = rand.getrandbits(32)
        b = rand.getrandbits(i % 33) if i & 1 else rand.getrandbits(32)
        for prefix, x, y in (('u', a, b), ('', signed(a), signed(b))):
            q = abs(x) // abs(y) if y else 0
            if (x < 0) != (y < 0):
                q = -q
            r = x - q*y
            u.reg_write(UC_ARM_REG_R0, a)
            u.reg_write(UC_ARM_REG_R1, b)
            u.reg_write(UC_ARM_REG_R2, rem)
            u.reg_write(UC_ARM_REG_SP, end)
            u.reg_write(UC_ARM_REG_LR, end)
            u.mem_write(rem, ((~r) & mask).to_bytes(4, 'little'))
            u.emu_start(img.syms[f'_memopt_{prefix}divmodsi4'][0], end, count=512)
            need(u.reg_read(UC_ARM_REG_PC) == end and u.reg_read(UC_ARM_REG_SP) == end
                 and u.reg_read(UC_ARM_REG_R0) == q & mask
                 and int.from_bytes(u.mem_read(rem, 4), 'little') == r & mask,
                 f'{prefix}divmod stress case {i}: {x}/{y}')
    print('200000 signed and unsigned pairs passed the Python integer oracle')


def report():
    """Publish extended rows separately from the legacy 1.2i report."""
    OUTDIR.mkdir(parents=True, exist_ok=True)
    calls = Calls('release')
    rows = []
    offsets = {'copy': ((0, 0), (4, 4), (0, 4), (1, 1), (1, 2)), 'fill': ((0, 0), (0, 1)), 'length': ((0, 0), (1, 0)),
               'strncmp': ((0, 0), (1, 1)), 'memcmp': ((0, 0), (1, 1)),
               'memchr': ((0, 0), (1, 1))}
    for op in OP_VARIANTS:
        for n in (0, 1, 4, 16, 64, 256, 1024):
            for x, y in offsets.get(op, ((0, 0), (1, 1), (1, 2))):
                for variant in OP_VARIANTS[op]:
                    calls.check(op, variant, n, x, y)
                    rows.append(dict(operation=op, size=n, first_offset=None if op == 'fill' else x,
                                     second_offset=None if op == 'length' else y,
                                     implementation=variant, guest_code_hooks=calls.count,
                                     data_bytes=calls.data_bytes, stack_bytes=calls.stack_bytes,
                                     literal_bytes=calls.literal_bytes, branch_hooks=calls.branch_hooks,
                                     pld_hooks=calls.pld_hooks, data_hooks=calls.data_hooks))
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'research'))
    from report import write_report
    extra = {'branch_hooks', 'pld_hooks', 'data_hooks'}
    old = [{k: v for k, v in r.items() if k not in extra} for r in rows if r['operation'] in OPS and r['implementation'] not in VFP + ('opt',)
           and 4 not in (r['first_offset'], r['second_offset'])]
    write_report('memstr', dict(platform='unicorn_arm1176_not_iphone', profile='release_-Os',
                              metric='guest_instruction_hooks_and_memory_bytes_not_cycles'), old)
    # division hook samples: small / large / random divisors
    div_rows = []
    samples = ((7, 1), (7, 7), (100, 7), (3, 100), (1000000007, 7),
               (0x7fffffff, 0x2f), (0xdeadbeef, 12345), (0x80000000, 0xffffffff))
    for num, den in samples:
        row = dict(num=num, den=den)
        for name in ('___udivsi3', '_memopt_udivsi3', '___divsi3', '_memopt_divsi3',
                     '___umodsi3', '_memopt_umodsi3'):
            calls.call_sym(name, (num, den), [])
            row[name] = calls.count
        div_rows.append(row)
    # External symbol spans include alignment padding. Local .L labels are
    # interior branch destinations and must not truncate function bodies.
    syms = {}
    start, size, _, _ = calls.img.sections['__text']
    names = sorted((pc, name) for name, (pc, _, kind) in calls.img.syms.items()
                   if kind & 1 and start <= pc < start+size)
    for (addr, name), (nxt, _) in zip(names, names[1:] + [(start+size, '')]):
        if not name.startswith(('_mem_', '_memopt_', '___')):
            continue
        count = sum(1 for a in calls.listing if addr <= a < nxt)
        syms[name] = dict(address=addr, instructions=count, bytes=nxt-addr)
    payload = dict(stage='1.2j-4', platform='unicorn_arm1176_not_iphone',
                   metric='guest_instruction_hooks_and_memory_bytes_not_cycles',
                   rows=rows, division=div_rows,
                   sizes=syms)
    (OUTDIR / 'memopt_report.json').write_text(json.dumps(payload, indent=1))
    print(f'memopt: {len(rows)} comparisons, {len(div_rows)} division samples -> {OUTDIR}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--report', action='store_true')
    parser.add_argument('--division-stress', action='store_true')
    args = parser.parse_args()
    if args.division_stress:
        division_stress()
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    if not result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
