"""LZ4 1.10.0 ARM1176 experiments. Rebuild the same diagnostic with isolated flags."""
from pathlib import Path
import sys
import random

from guest_metrics import Meter
from image32 import need
from legacy import Workspace
from tests_platform import run_diagnose

N = 16384
PROFILES = (("base", 14, "-Os", False), ("a32", 14, "-Os", True),
            ("small", 12, "-Os", True), ("speed", 14, "-O3", True),
            ("rev", 14, "-Os", True), ("sw", 14, "-Os", True),
            ("j5", 14, "-Os", False))


def guard(m):
    base = 0x810000
    m.cpu.mem_map(base, 4096)
    for shift in (-7, -1, 0, 1, 7):
        for n in (0, 1, 7, 16, 63, 128):
            src = base + 4096 - n - 7
            dst = src + shift
            data = bytearray(range(160))
            m.cpu.mem_write(base+4096-160, bytes(data))
            bounds = [(src, src+n, False), (dst, dst+n, True)]
            need(m.call("_memmove", (dst, src, n), bounds)[0] == dst, "move return")
            data[153-n+shift:153+shift] = data[153-n:153]
            need(m.cpu.mem_read(base+4096-160, 160) == data, "overlap/canary")


def rows(profiles=PROFILES):
    results = []
    sizes = {}
    for name, log, opt, a32 in profiles:
        w = Workspace(Path("diagnostics/projects.json"), opt=opt, out="out/exp/lz4/"+name)
        p = w.projects["StreamTest"]
        p["defines"].append(f"LZ4_MEMORY_USAGE={log}")
        if a32:
            p["defines"].append("STREAM_A32")
            p["sources"].append("../research/memstr_a32.s")
        if name == "j5":
            idx = p["sources"].index("../research/vendor/lz4/lz4.c")
            p["sources"][idx] = "../research/lz4_j5.c"
        if name == "sw":
            p["defines"].append("LZ4_FORCE_SW_BITCOUNT")
        if name == "rev":
            # 32-bit LE, nonzero XOR. Only the number of whole equal
            # bytes matters. REV followed by CLZ avoids a bit reversal.
            idx = p["sources"].index("../research/vendor/lz4/lz4.c")
            source = (w.root/p["sources"][idx]).read_text()
            old = "__builtin_ctz((U32)val) >> 3"
            need(source.count(old) == 1, "unexpected upstream bit count")
            temp = w.out/"lz4_rev.c"
            temp.write_text(source.replace(old, "__builtin_clz(__builtin_bswap32((U32)val)) >> 3"))
            p["sources"][idx] = str(temp.resolve())
            p["include_dirs"].append("../research/vendor/lz4")
        path = w.build("StreamTest")
        need(run_diagnose(path, 64000000) == 0, name)
        m = Meter(path)
        guard(m)
        package = w.package("StreamTest").read_bytes()
        repeat = Workspace(Path("diagnostics/projects.json"), opt=opt, out=w.out)
        repeat.projects["StreamTest"] = p
        repeat.build("StreamTest")
        need(repeat.package("StreamTest").read_bytes() == package, "profile reproducibility")
        bounds = [(a, a+n, bool(prot & 2)) for (a,n), (_,_,_,prot)
                  in zip(m.img.vm, m.img.segs) if prot]

        def call(fn, *args):
            return m.call("__stream_"+fn, args, bounds, max_instructions=4000000)[0]

        need(call("prepare") == N, "prepare")
        peak = call("peak_buffers")
        addr = m.img.syms["_in_buf"][0]
        cases = {"text": bytes(m.cpu.mem_read(addr, N)),
                 "random": random.Random(1176).randbytes(N),
                 "zeros": bytes(N), "ramp": bytes(range(256))*64}
        for pattern, data in cases.items():
            m.cpu.mem_write(addr, data)
            for chunk in (512, 1024, 4096, N):
                for mode in (("whole",) if chunk == N else ("blocks_at", "fast", "stream")):
                    size = call("lz4_"+mode, *(() if chunk == N else (chunk,)))
                    stats = m.metrics()
                    need(size > 0, mode)
                    if mode in ("stream", "whole"):
                        rc = call("lz4_verify_"+mode, size)
                    else:
                        rc = call("lz4_verify_at")
                    need(rc == 0, "round trip "+name+mode)
                    key = (log, pattern, chunk, mode)
                    need(size == sizes.setdefault(key, size), "size drift")
                    results.append(dict(profile=name, pattern=pattern, chunk=chunk, operation=mode, compressed=size,
                                        elements=N, peak=peak, text_bytes=m.img.sections["__text"][1],
                                        verify_hooks=m.hooks, **stats))
                    print(name, pattern, chunk, mode, size, stats["code_hooks"], stats["data_written_bytes"])
    return results


def report():
    sys.path.insert(0, "research")
    from report import write_report
    write_report("lz4_hot", dict(platform="unicorn_arm1176_not_iphone"), rows())


if __name__ == "__main__":
    report()
