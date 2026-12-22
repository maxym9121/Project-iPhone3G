"""Stage 1.2g-10: measure LTO capability of the pinned ARMv6 toolchain.

Writes out/research/lto_probe.json with the exact outcome of each step; every
recorded line is the tool's own output, no proxy:
  compile            clang -flto for armv6-apple-ios4.2.1: works, produces an
                     LLVM bitcode wrapper object. This alone does not make LTO
                     usable.
  ld64_default       the pinned apple ld64 linking that object via its default
                     libLTO path bin/../lib/llvm/libLTO.so: fails, the pinned
                     distribution ships no libLTO.
  ld64_lto_library   the same link with -lto_library pointing at a real
                     LLVM 15.0.7 LTO.dll when one is available (checked at
                     env LTO_DLL or %TEMP%/llvm_lto/LTO.dll): the library
                     loads, but ld64's LTO arch mapping has no arm entry
                     (binary strings contain x86_64/i386/arm64 only), so
                     32-bit ARM bitcode is rejected with "unknown bitcode
                     architecture". Measured 2026-12-22.
  ziglld             zig 0.11 as an alternative linker: "LTO is not yet
                     supported with the Mach-O object format" (zig issue
                     8680). Replacing the pinned linker is outside the
                     verified pipeline, so LTO is recorded as unavailable.
"""
import json
import os
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / ".local" / "cross" / "bin" / "all-apple" / "bin"
ZIG = ROOT / ".local" / "runtime" / "ziglang" / "zig.exe"
WORK = ROOT / "out" / "research" / "lto_probe"
OUT = ROOT / "out" / "research" / "lto_probe.json"

SOURCE = "int add(int a, int b) { return a + b; }\nint main(void) { return add(2, 3) == 5 ? 0 : 1; }\n"


def run(cmd, cwd=None):
    proc = sp.run([str(x) for x in cmd], cwd=cwd, capture_output=True, text=True)
    return {"cmd": [str(x) for x in cmd], "rc": proc.returncode,
            "link_ok": proc.returncode == 0,
            "stdout": proc.stdout[-2000:], "stderr": proc.stderr[-2000:]}


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    src = WORK / "t.c"
    src.write_text(SOURCE)
    steps = {}

    clang = [BIN / "clang.exe", "-target", "armv6-apple-ios4.2.1",
             "-mcpu=arm1176jzf-s", "-marm", "-Os", "-flto", "-c",
             src, "-o", WORK / "t_lto.o"]
    steps["compile"] = run(clang, cwd=WORK)
    steps["compile"]["object_magic"] = (WORK / "t_lto.o").read_bytes()[:16].hex() \
        if (WORK / "t_lto.o").exists() else None

    ld = [BIN / "ld.exe", "-arch", "armv6", "-iphoneos_version_min", "4.2.1",
          "-Z", "-o", WORK / "t_lto", "-e", "_start", "-no_pie", WORK / "t_lto.o"]
    steps["ld64_default"] = run(ld, cwd=WORK)

    candidates = [os.environ.get("LTO_DLL"),
                  str(Path(os.environ.get("TEMP", "/tmp")) / "llvm_lto" / "LTO.dll")]
    dll = next((c for c in candidates if c and Path(c).exists()), None)
    steps["ld64_lto_library"] = run(ld + ["-lto_library", dll], cwd=WORK) if dll \
        else {"skipped": "no libLTO DLL found (checked LTO_DLL and %TEMP%/llvm_lto/LTO.dll)"}

    if ZIG.exists():
        steps["ziglld"] = run([ZIG, "cc", "-target", "arm-ios-none",
                               "-mcpu=arm1176jzf_s", "-flto", "-nostdlib",
                               "-static", "-Wl,-e,_start", "-o", "t_zig", "t.c"],
                              cwd=WORK)
    else:
        steps["ziglld"] = {"available": False}

    payload = {
        "stage": "1.2g-10",
        "module": "lto_probe",
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "platform": "pc_host_toolchain_capability_probe_not_iphone",
        "steps": steps,
    }
    OUT.write_text(json.dumps(payload, indent=2))
    print(f"lto_probe: wrote {OUT}")
    return payload


if __name__ == "__main__":
    main()
