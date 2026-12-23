"""Counters for audited A32 on ARM1176; no cycle or cache model."""
import os
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
    UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6,
    UC_ARM_REG_R7, UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_SP)
from image32 import need
from isa import scan
from tests_platform import guest

SAVED = (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
         UC_ARM_REG_R8, UC_ARM_REG_R10, UC_ARM_REG_R11)
ARGS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


def predicate(cond, cpsr):
    n, z, c, v = ((cpsr >> b) & 1 for b in (31, 30, 29, 28))
    if cond >= 14:  # AL or the unconditional encoding space, after the ISA audit.
        return True
    return bool((z, c, n, v, c and not z, n == v, not z and n == v)[cond >> 1] ^ (cond & 1))


# Look up predicate outcome using NZCV; cheaper than decoding on every callback.
PREDICATES = tuple(tuple(predicate(cond, flags << 28) for flags in range(16)) for cond in range(16))


class Meter:
    def __init__(self, path):
        self.img, self.cpu, self.end = guest(path)
        self.conds = {pc: self.img.b[self.img.offset(pc) + 3] >> 4 for pc in scan(self.img)}
        self.literals = [(va + pos - off, va + pos - off + length)
                         for pos, length, _ in self.img.literals
                         for va, off, size, _ in self.img.segs if off <= pos and pos + length <= off + size]
        self.fast = None
        if os.getenv("FAST_METER") == "1":
            from fast_meter import State
            self.fast = State(self, PREDICATES)
            return
        self.cpu.hook_add(UC_HOOK_CODE, self.code)
        self.cpu.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self.memory)

    def code(self, cpu, pc, size, _):
        cpsr = cpu.reg_read(UC_ARM_REG_CPSR)
        cond = self.conds.get(pc)
        need(cond is not None and size == 4 and not cpsr & 32, f"non-audited A32 at {pc:#x}")
        self.hooks += 1
        self.passed += PREDICATES[cond][cpsr >> 28]

    def memory(self, cpu, access, address, size, value, _):
        write = access == UC_MEM_WRITE
        end = address + size
        # 64 KiB frame window: freestanding -O0 builds may push far below the
        # entry SP; accesses within it still count as stack, never data.
        if self.end - 65536 <= address and end <= self.end:
            kind = "stack"
        elif self.end <= address and end <= self.end + self.arg_bytes:
            kind = "stack"
        elif not write and any(lo <= address and end <= hi for lo, hi in self.literals):
            kind = "literal"
        else:
            need(any(lo <= address and end <= hi and (not write or writable)
                     for lo, hi, writable in self.bounds), f"access outside bounds: {address:#x}+{size} write={write}")
            kind = "data"
        row = self.memory_counts[kind]
        idx = 2 if write else 0
        row[idx] += 1
        row[idx+1] += size

    def call(self, name, args, bounds, *, max_instructions=2_000_000):
        self.bounds = bounds
        self.hooks = self.passed = 0
        self.memory_counts = {key: [0, 0, 0, 0] for key in ("data", "stack", "literal")}
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_CPSR, 0x10)
        cpu.reg_write(UC_ARM_REG_R9, 0)
        for i, reg in enumerate(SAVED):
            cpu.reg_write(reg, 0xabc00000 + i)
        for i, reg in enumerate(ARGS):
            cpu.reg_write(reg, (args[i] if i < len(args) else 0) & 0xffffffff)
        for i, arg in enumerate(args[4:]):
            cpu.mem_write(self.end + 4*i, (arg & 0xffffffff).to_bytes(4, "little"))
        self.arg_bytes = 4 * max(0, len(args) - 4)
        cpu.reg_write(UC_ARM_REG_SP, self.end)
        cpu.reg_write(UC_ARM_REG_LR, self.end)
        if self.fast: self.fast.start(self)
        cpu.emu_start(self.img.syms[name][0], self.end, count=max_instructions)
        if self.fast: self.fast.finish(self)
        need(cpu.reg_read(UC_ARM_REG_PC) == self.end and cpu.reg_read(UC_ARM_REG_SP) == self.end,
             f"{name} did not return cleanly")
        need(all(cpu.reg_read(reg) == 0xabc00000 + i for i, reg in enumerate(SAVED)),
             f"{name} clobbered callee-saved register")
        return cpu.reg_read(UC_ARM_REG_R0), cpu.reg_read(UC_ARM_REG_R1)

    def metrics(self):
        row = dict(code_hooks=self.hooks, predicate_passed=self.passed)
        for key, counts in self.memory_counts.items():
            row.update((f"{key}_{metric}", value) for metric, value in zip(
                ("reads", "read_bytes", "writes", "written_bytes"), counts))
        return row
