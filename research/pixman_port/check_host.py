"""Check all 18 C reference kernels with GCC and the Python pixel model.

Run from the root with PYTHONPATH=.local/runtime, after native/setup.py.
The host build deliberately uses byte offsets that are valid only for C.
"""
import ctypes as ct
from pathlib import Path
import random
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "native"))
from tests_dsp import MASK_UNIT, OUTPUT_UNIT, UNIT, px_expected
from image32 import need


def check(lib, op, w, h, color, rng):
    stride, dstride, mstride = w + 3, w + 5, w + 1
    su, du, mu = UNIT[op], OUTPUT_UNIT[op], MASK_UNIT.get(op, 0)
    src = rng.randbytes(h * stride * su)
    dst = rng.randbytes(h * dstride * du)
    mask = rng.randbytes(h * mstride * mu)
    expected = px_expected(op, src, dst, w, h, stride, dstride, mask=mask,
                           mstride=mstride, color=color, mask_color=color)
    guard = b"\xa5" * 17
    s, d, m = [ct.create_string_buffer(guard + data + guard) for data in (src, dst, mask)]
    args = [w, h, ct.byref(d, len(guard)), dstride]
    types = [ct.c_uint, ct.c_uint, ct.c_void_p, ct.c_uint]
    if su:
        args.extend([ct.byref(s, len(guard)), stride])
        types.extend([ct.c_void_p, ct.c_uint])
    else:
        args.append(color)
        types.append(ct.c_uint)
    if mu:
        args.extend([0, ct.byref(m, len(guard)), mstride])
        types.extend([ct.c_uint, ct.c_void_p, ct.c_uint])
    elif op == "px_over_8888_n_8888":
        args.append(color)
        types.append(ct.c_uint)
    fn = getattr(lib, "dsp_" + op + "_c")
    fn.argtypes, fn.restype = types, None
    fn(*args)
    for buf, data in ((s, src), (m, mask), (d, expected + dst[len(expected):])):
        need(buf.raw == guard + data + guard + b"\0", f"{op} {w}x{h} {color:#x}")


def main():
    dll = Path("out/exp/j2_dsp/host/px.dll").resolve()
    dll.parent.mkdir(exist_ok=True, parents=True)
    subprocess.run(["gcc", "-std=c99", "-Os", "-Wall", "-Wextra", "-Werror",
                    "-shared", "research/dspvfp_px.c", "-o", dll], check=True)
    lib = ct.CDLL(str(dll))
    rng = random.Random(1176)
    n = 0
    for op in UNIT:
        if op.startswith("px_"):
            for width in (0, 1, 2, 3, 7, 16, 17, 63, 64, 255, 320):
                for color in (0, 0xffffffff, 0x80552c13, rng.getrandbits(32)):
                    check(lib, op, width, 3, color, rng)
                    n += 1
    print(f"Host C Pixman references: {n} cases passed")


if __name__ == "__main__":
    main()
