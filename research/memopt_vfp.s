/* ARMv6 VFPv2 copy candidates. d0-d7 volatile, r0 remains dst.
 * Use multi-register transfers only for word-aligned pointers. For any
 * other alignment, tail-call the existing byte-safe integer routine.
 * PLD is a hint, one cache line past the block, not a counted data load.
 */
    .text
    .arm

    .macro vfpcopy name, block, prefetch
    .p2align 4
    .globl _memopt_vfp_\name
_memopt_vfp_\name:
    orr     r3, r0, r1
    tst     r3, #3
    bne     _mem_copy_a32
    mov     r3, r0
    cmp     r2, #\block
    blo     2f
1:
 .if \prefetch
    pld     [r1, #(\block+32)]
 .endif
 .if \block == 32
    vldmia  r1!, {d0-d3}
    vstmia  r3!, {d0-d3}
 .else
 .rept \block/64
    vldmia  r1!, {d0-d7}
    vstmia  r3!, {d0-d7}
 .endr
 .endif
    sub     r2, r2, #\block
    cmp     r2, #\block
    bhs     1b
2:  cmp     r2, #4
    ldrhs   ip, [r1], #4
    strhs   ip, [r3], #4
    subhs   r2, r2, #4
    bhs     2b
3:  subs    r2, r2, #1
    ldrbhs  ip, [r1], #1
    strbhs  ip, [r3], #1
    bhs     3b
    bx      lr
    .endm

    vfpcopy 32p0, 32, 0
    vfpcopy 32p1, 32, 1
    vfpcopy 64p0, 64, 0
    vfpcopy 64p1, 64, 1
    vfpcopy 128p0, 128, 0
    vfpcopy 128p1, 128, 1
