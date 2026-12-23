"""Optional host-only acceleration. Pinned Unicorn 2 Python binding, x64 Windows."""
import ctypes as c
import subprocess
import tempfile
from functools import lru_cache
from pathlib import Path
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_CPSR
from unicorn.unicorn_py3.unicorn import uclib
from image32 import need

U = c.c_uint64


@lru_cache(None)
def callbacks():
    need(c.sizeof(c.c_void_p) == 8, "meter requires x64")
    root = Path(tempfile.mkdtemp(dir="out")).resolve()
    dll = root / "meter.dll"
    subprocess.run(["gcc", "-O2", "-shared", "-Wall", "-Werror",
                    Path(__file__).with_name("meter_hooks.c"), "-o", dll], check=True)
    return c.CDLL(str(dll))


class State(c.Structure):
    _fields_ = [(k, c.c_void_p) for k in ("read_reg", "stop", "conds", "pred", "ranges")] + [
        (k, U) for k in ("limit", "cpsr", "write", "end", "arg_bytes", "nr", "error",
                         "address", "hooks", "passed")] + [("mem", U*12)]

    def __init__(self, meter, predicates):
        super().__init__()
        self.limit = max(meter.conds)+1
        self.table = (c.c_ubyte*self.limit)()
        c.memset(self.table, 255, self.limit)
        for pc, cond in meter.conds.items():
            self.table[pc] = cond
        self.lookup = (c.c_ubyte*256)(*(int(x) for row in predicates for x in row))
        self.conds, self.pred = c.addressof(self.table), c.addressof(self.lookup)
        self.cpsr, self.write, self.end = UC_ARM_REG_CPSR, UC_MEM_WRITE, meter.end
        self.read_reg = c.cast(uclib.uc_reg_read, c.c_void_p)
        self.stop = c.cast(uclib.uc_emu_stop, c.c_void_p)
        lib = callbacks()
        meter.cpu.meter_state = self
        for kind, hook in ((UC_HOOK_CODE, lib.on_code),
                           (UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, lib.on_memory)):
            need(uclib.uc_hook_add(meter.cpu._uch, c.byref(c.c_size_t()), kind,
                                   hook, c.byref(self), 1, 0) == 0, "hook registration")

    def start(self, meter):
        self.arg_bytes = meter.arg_bytes
        ranges = [(lo, hi, 0, 8) for lo, hi in meter.literals]
        ranges.extend((lo, hi, wr, 0) for lo, hi, wr in meter.bounds)
        self.nr = len(ranges)
        self.buffer = (U*(4*self.nr))(*(x for row in ranges for x in row))
        self.ranges = c.addressof(self.buffer)
        self.error = self.hooks = self.passed = 0
        self.mem = (U*12)()

    def finish(self, meter):
        need(not self.error, f"unaudited instruction or out of bounds at {self.address:#x}")
        meter.hooks, meter.passed = self.hooks, self.passed
        for i, key in enumerate(("data", "stack", "literal")):
            meter.memory_counts[key] = self.mem[4*i:4*i+4]
