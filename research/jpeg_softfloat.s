/* Stage 1.2j-3: the three floating-point runtime helpers the guest build
 * references. They come from ONE dead branch of the vendored jddctmgr.c -
 * the JDCT_FLOAT dispatch case and its multiplier-table setup (guarded by
 * the library's own DCT_FLOAT_SUPPORTED, which jmorecfg.h hard-defines).
 * The project decode always selects JDCT_ISLOW (research/jpeg_decode.c),
 * so these helpers are never reached at runtime; they exist so the
 * blx-free ARMv4T codegen of jddctmgr (research/jpeg_gen/jddctmgr.s, see
 * gen_jpeg_guest.py) links without a soft-float library.
 *
 * Implementations are VFPv2 (ARM1176JZF-S hardware, ISA-audit group vfp
 * like the dspvfp modules), moving the soft-float integer-register ABI
 * (a = r0(lo),r1(hi); b = r2(lo),r3(hi); result r0,r1) through the VFP
 * registers. Semantics are exact IEEE-754 double/float conversions and
 * multiplication, delegated to the hardware.
 *
 * Symbol spellings follow the Mach-O underscore convention as emitted by
 * the toolchain (___muldf3 in the object file). */

    .text
    .arm
    .align 2

    .globl ___muldf3
___muldf3:
    /* double multiply: (r0:r1) * (r2:r3) -> r0:r1 */
    vmov    d0, r0, r1
    vmov    d1, r2, r3
    vmul.f64 d0, d0, d1
    vmov    r0, r1, d0
    bx      lr

    .globl ___truncdfsf2
___truncdfsf2:
    /* double -> float: (r0:r1) -> r0 */
    vmov    d0, r0, r1
    vcvt.f32.f64 s0, d0
    vmov    r0, s0
    bx      lr

    .globl ___floatunsidf
___floatunsidf:
    /* unsigned int -> double: r0 -> r0:r1 */
    vmov    s0, r0
    vcvt.f64.u32 d0, s0
    vmov    r0, r1, d0
    bx      lr
