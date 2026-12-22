"""Stage 1.2h-3: Apple's dyld libc implementations vs ours in Unicorn.

Loads /usr/lib/dyld (dyld-179.7, shipped in 8C148) at its fixed
addresses and calls its _memcpy/_memset/_strlen/_strcmp directly, then
measures the project's own implementations from the built
MemoryStringTest diagnostic -- both sides through the SAME thin runner:
code hooks on ARM1176 plus classified memory bytes (stack window
excluded). These are Unicorn instruction-hook counts, never cycles and
never an iPhone measurement.

Correctness of every Apple call is asserted against the same reference
values the project's own tests use, before any number is recorded.

Requires the standard suite tree (out/platform/release) for the ours
side; skips cleanly when absent. Requires the extracted .local tree for
the Apple side.
"""
import argparse
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "native"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, \
    UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn.arm_const import (UC_CPU_ARM_1176, UC_ARM_REG_CPSR,
    UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1,
    UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)
from image32 import Image, need

PAGE = 4096
LEFT = 0x6001000
RIGHT = 0x6011000
STACK = 0x7000000


class Side:
    """Thin symmetric runner: hook counting without any ISA audit."""

    def __init__(self):
        self.u = u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_1176)
        for addr in (LEFT, RIGHT):
            u.mem_map(addr, PAGE)
        u.mem_map(STACK, 0x10000)
        self.end = STACK + 0xF000
        self.count = self.stack_bytes = self.data_bytes = 0
        u.hook_add(UC_HOOK_CODE, self.code)
        u.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self.mem)

    def code(self, u, pc, size, _):
        self.count += 1

    def mem(self, u, access, addr, size, value, _):
        write = access == UC_MEM_WRITE
        if self.end - PAGE <= addr and addr + size <= self.end:
            self.stack_bytes += size
            return
        self.data_bytes += size

    def call(self, sym, args, bounds):
        self.bounds = bounds
        self.count = self.stack_bytes = self.data_bytes = 0
        u = self.u
        u.reg_write(UC_ARM_REG_CPSR, 0x13)
        for reg, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1,
                               UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            u.reg_write(reg, value & 0xFFFFFFFF)
        u.reg_write(UC_ARM_REG_LR, self.end)
        u.reg_write(UC_ARM_REG_SP, self.end)
        u.emu_start(sym, self.end, count=200000)
        need(u.reg_read(UC_ARM_REG_PC) == self.end, "clean return")
        return u.reg_read(UC_ARM_REG_R0), u.reg_read(UC_ARM_REG_R1)

    def metrics(self):
        return dict(code_hooks=self.count, data_bytes=self.data_bytes,
                    stack_bytes=self.stack_bytes)


class AppleSide(Side):
    """dyld mapped at its linked addresses; static libc subset."""

    def __init__(self, dyld_path):
        super().__init__()
        self.img = img = Image(dyld_path.read_bytes())
        need(img.kind == 7, "expected the dyld linker image")
        for (addr, size), (_, off, length, prot) in zip(img.vm, img.segs):
            if not prot or not size:
                continue
            self.u.mem_map(addr, (size + 4095) & ~4095)
            if length:
                self.u.mem_write(addr, img.b[off:off + length])
        self.syms = {n: v for n, (v, d, t) in img.syms.items()}

    def call_fn(self, name, args, bounds):
        return self.call(self.syms[name], args, bounds)


class OurSide(Side):
    """MemoryStringTest release build, mapped without the ISA audit so
    both sides are counted by the same loose rules."""

    PROBE = {"copy": ("_mem_copy_c", "_mem_copy_a32"),
             "fill": ("_mem_fill_c", "_mem_fill_a32"),
             "length": ("_mem_length_c", "_mem_length_a32"),
             "compare": ("_mem_compare_c", "_mem_compare_a32")}

    def __init__(self, image_path):
        super().__init__()
        self.img = img = Image(image_path.read_bytes())
        for (addr, size), (_, off, length, prot) in zip(img.vm, img.segs):
            if not prot or not size:
                continue
            self.u.mem_map(addr, (size + 4095) & ~4095)
            if length:
                self.u.mem_write(addr, img.b[off:off + length])
        self.syms = {n: v for n, (v, d, t) in img.syms.items()}

    def call_fn(self, name, args, bounds):
        return self.call(self.syms[name], args, bounds)


def measure(apple, ours, size):
    """One input pattern, every implementation; reference-checked."""
    rows = []
    src = bytes((i * 37 + 3) & 255 for i in range(size))
    text = bytes((i * 19 + 128) % 255 + 1 for i in range(size)) + b"\0"

    def pad(page_addr, guard):
        apple.u.mem_write(page_addr, guard)
        ours.u.mem_write(page_addr, guard)

    guard = b"\xa5" * PAGE
    # copy: (dst, src, n) -> dst; bytes verified on both sides
    for side, fns, tag in ((apple, {"apple": "_memcpy"}, "apple"),
                           (ours, dict(zip(("ours_c", "ours_a32"),
                                           OurSide.PROBE["copy"])), "ours")):
        for label, fn in fns.items():
            pad(LEFT, guard)
            pad(RIGHT, guard)
            side.u.mem_write(LEFT, src)
            r0, _ = side.call_fn(fn, (RIGHT, LEFT, size),
                                 [(LEFT, LEFT + size, False),
                                  (RIGHT, RIGHT + size, True)])
            need(r0 == RIGHT, f"{label} copy return")
            if size:
                need(side.u.mem_read(RIGHT, size) == src[:size],
                     f"{label} copy bytes")
            rows.append(dict(operation="copy", size=size,
                             implementation=label, **side.metrics()))
    # fill: (dst, c, n); memset semantic c = 0xff (same bytes as -257)
    for side, fns, tag in ((apple, {"apple": "_memset"}, "apple"),
                           (ours, dict(zip(("ours_c", "ours_a32"),
                                           OurSide.PROBE["fill"])), "ours")):
        for label, fn in fns.items():
            pad(RIGHT, guard)
            r0, _ = side.call_fn(fn, (RIGHT, 0xFFFFFEFF, size),
                                 [(RIGHT, RIGHT + size, True)])
            need(r0 == RIGHT, f"{label} fill return")
            need(side.u.mem_read(RIGHT, size) == b"\xff" * size,
                 f"{label} fill bytes")
            rows.append(dict(operation="fill", size=size,
                             implementation=label, **side.metrics()))
    # length: (s,0,0) -> n
    for side, fns in ((apple, {"apple": "_strlen"}),
                      (ours, dict(zip(("ours_c", "ours_a32"),
                                      OurSide.PROBE["length"])))):
        for label, fn in fns.items():
            pad(LEFT, guard)
            side.u.mem_write(LEFT, text)
            r0, _ = side.call_fn(fn, (LEFT, 0, 0),
                                 [(LEFT, LEFT + len(text), False)])
            need(r0 == size, f"{label} strlen value")
            rows.append(dict(operation="length", size=size,
                             implementation=label, **side.metrics()))
    # compare: (s,d,0) == 0 on identical strings
    for side, fns in ((apple, {"apple": "_strcmp"}),
                      (ours, dict(zip(("ours_c", "ours_a32"),
                                      OurSide.PROBE["compare"])))):
        for label, fn in fns.items():
            pad(LEFT, guard)
            pad(RIGHT, guard)
            side.u.mem_write(LEFT, text)
            side.u.mem_write(RIGHT, text)
            r0, _ = side.call_fn(fn, (LEFT, RIGHT, 0),
                                 [(LEFT, LEFT + len(text), False),
                                  (RIGHT, RIGHT + len(text), False)])
            need(r0 & 0xFFFFFFFF == 0, f"{label} strcmp equality")
            rows.append(dict(operation="compare", size=size,
                             implementation=label, **side.metrics()))
    return rows


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--dyld", type=Path, default=Path(".local/root/usr/lib/dyld"))
    cli.add_argument("--ours", type=Path,
                     default=Path("out/platform/release/diagnostics/"
                                  "MemoryStringTest/MemoryStringTest"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/apple_vs_ours.json"))
    args = cli.parse_args()
    if not args.dyld.is_file():
        raise SystemExit("extracted dyld not present (run hfsx_extract first)")
    if not args.ours.is_file():
        raise SystemExit("suite tree missing (run native/suite.py first)")
    apple = AppleSide(args.dyld)
    ours = OurSide(args.ours)
    rows = []
    for size in (64, 256, 1024):
        rows.extend(measure(apple, ours, size))
    payload = dict(
        stage="1.2h-3",
        platform="unicorn_arm1176_instruction_hooks_not_iphone",
        generated_at=datetime.now(timezone.utc).isoformat(),
        apple=dict(source="dyld-179.7 static libc (8C148 /usr/lib/dyld)",
                   memcpy_address=apple.syms["_memcpy"],
                   memset_address=apple.syms["_memset"],
                   strlen_address=apple.syms["_strlen"],
                   strcmp_address=apple.syms["_strcmp"]),
        ours=dict(source=str(args.ours)),
        results=rows,
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, indent=2))
    for size in (64, 256, 1024):
        line = {r["implementation"]: r["code_hooks"]
                for r in rows if r["size"] == size and r["operation"] == "copy"}
        print(f"copy n={size}: {line}")
    print(f"wrote {args.out} ({len(rows)} rows)")


if __name__ == "__main__":
    main()
