"""A32 functional checks and guest instruction counts, not cycle estimates."""
import argparse
import sys
import unittest
from pathlib import Path

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R4, UC_ARM_REG_R5,
    UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_SP)
from image32 import need
from legacy import Workspace
from tests_platform import guest

PAGE = 4096
LEFT = 0x6001000
RIGHT = 0x6011000
SAVED = (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
         UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11)


class Calls:
    def __init__(self, config, workspace=None):
        w = workspace if workspace is not None else Workspace(Path('diagnostics/projects.json'), config)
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

    def call(self, operation, variant, args, bounds):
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
        u.emu_start(self.img.syms[f'_mem_{operation}_{variant}'][0], self.end, count=100000)
        need(u.reg_read(UC_ARM_REG_PC) == self.end and u.reg_read(UC_ARM_REG_SP) == self.end, 'return/stack')
        need(all(u.reg_read(reg) == 0xbeef0000 + i for i, reg in enumerate(SAVED)), 'callee-saved registers')
        return u.reg_read(UC_ARM_REG_R0)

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
        else:
            text = bytes((i * 19 + 128) % 255 + 1 for i in range(size)) + b'\0'
            u.mem_write(s, text)
            bounds = [(s, s+len(text), False)]
            if op == 'length':
                need(self.call(op, variant, (s, 0, 0), bounds) == size, 'strlen result')
            else:
                u.mem_write(d, text)
                bounds.append((d, d+len(text), False))
                need(self.call(op, variant, (s, d, 0), bounds) == 0, 'strcmp equality')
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
            need(self.call('compare', variant, (s, d, 0), [(s,s+n,False), (d,d+n,False)]) ==
                 result & 0xffffffff, 'strcmp mismatch')


OPS = ('copy', 'fill', 'length', 'compare')
VARIANTS = ('c', 'a32')
# Stage 1.2i-1: per-operation implementation sets (arm-mem port and hybrid
# width variants implement copy/fill only).
OP_VARIANTS = {
    'copy': ('c', 'a32', 'am', 'hyb64p0', 'hyb64p1', 'hyb64p2', 'hyb128'),
    'fill': ('c', 'a32', 'am'),
    'length': ('c', 'a32'),
    'compare': ('c', 'a32'),
}


class MemoryStrings(unittest.TestCase):
    def test_guard_pages_and_access_bounds(self):
        for config in ('release', 'debug'):
            with self.subTest(config=config):
                calls = Calls(config)
                for variant in VARIANTS:
                    calls.mismatch(variant)
                for op in OPS:
                    for variant in OP_VARIANTS[op]:
                        for n in (*range(18), 31, 32, 33, 63, 64, 65, 255, 256, 257, 1024):
                            width = n + (op in ('length', 'compare'))
                            for x in (0, PAGE-width):
                                for y in (0, PAGE-width):
                                    calls.check(op, variant, n, x, y)
                        for x in range(4):
                            for y in range(4):
                                calls.check(op, variant, 65, x+4, y+4)


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'research'))
    from report import write_report
    calls = Calls('release')
    rows = []
    for op in OPS:
        offsets = {'fill': ((0,0), (0,1)), 'length': ((0,0), (1,0))}
        for n in (0, 1, 4, 16, 64, 256, 1024):
            for x, y in offsets.get(op, ((0,0), (1,1), (1,2))):
                for variant in OP_VARIANTS[op]:
                    calls.check(op, variant, n, x, y)
                    rows.append(dict(operation=op, size=n, first_offset=None if op == 'fill' else x,
                                     second_offset=None if op == 'length' else y,
                                     implementation=variant, guest_code_hooks=calls.count,
                                     data_bytes=calls.data_bytes, stack_bytes=calls.stack_bytes,
                                     literal_bytes=calls.literal_bytes))
    write_report('memstr', dict(platform='unicorn_arm1176_not_iphone', profile='release_-Os',
                              metric='guest_instruction_hooks_and_memory_bytes_not_cycles'), rows)
    print(f'memstr: {len(rows)} comparisons written to out/research')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--report', action='store_true')
    args = parser.parse_args()
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    if not result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
