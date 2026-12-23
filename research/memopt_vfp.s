/* Stage 1.2j-4: VFPv2 double-width copy variants (research, Stage 1.3
 * physical-benchmark candidates). Project-own.
 *
 * Rationale (see the task and research/vendor_survey/memstr_catalog.md
 * section 2.9): libcofi measured "copies via VFP were slower at peak by
 * ~25%" on this same ARM1176 core, but no open-source VFP copy variant
 * exists for direct measurement, so the variants are kept here for the
 * Stage 1.3 device benchmark regardless of the Unicorn hook verdict.
 *
 * Registers: only d0-d7 (AAPCS volatile); d8-d15 are callee-saved under
 * AAPCS and are not touched. VLDR/VSTR (double) require only word
 * alignment architecturally, but the fast path additionally expects
 * 8-byte-aligned pointers (variants are measured at 4- and 8-byte input
 * alignments); the integer tail is byte-exact, so any pointer/n works.
 * pld variants prefetch one block+half ahead.
 *
 * Symbols: _memopt_vfp_<block>p<0|1>, block in {32,64,128} bytes,
 * p1 = pld in the loop. Returns dst. ABI: r4/lr pushed, d0-d7 volatile.

    .text
    .arm
    .p2align 2

    .macro vfpcopy name, regs, pld
    .p2align 4
    .globl _memopt_vfp_\name
_memopt_vfp_\name:
    push    {r4, lr}
110:
    cmp     r2, #(8*\regs)
    blo     120f
 .if \pld
    pld     [r1, #(8*\regs) + 32]
 .endif
    vldr    d0, [r1]
    vldr    d1, [r1, #8]
 .if \regs >= 4
    vldr    d2, [r1, #16]
    vldr    d3, [r1, #24]
 .endif
 .if \regs >= 8
    vldr    d4, [r1, #32]
    vldr    d5, [r1, #40]
    vldr    d6, [r1, #48]
    vldr    d7, [r1, #56]
 .endif
    add     r1, r1, #(8*\regs)
    vstr    d0, [r0]
    vstr    d1, [r0, #8]
 .if \regs >= 4
    vstr    d2, [r0, #16]
    vstr    d3, [r0, #24]
 .endif
 .if \regs >= 8
    vstr    d4, [r0, #32]
    vstr    d5, [r0, #40]
    vstr    d6, [r0, #48]
    vstr    d7, [r0, #56]
 .endif
    add     r0, r0, #(8*\regs)
    subs    r2, r2, #(8*\regs)
    bhs     110b
120:    /* exact integer tail: whole words, then bytes */
    subs    r2, r2, #4
    ldrhs   r3, [r1], #4
    strhs   r3, [r0], #4
    bhs     120b
121:    subs    r2, r2, #1
    ldrbhs  r3, [r1], #1
    strbhs  r3, [r0], #1
    bhs     121b
    pop     {r4, pc}
    .endm

    vfpcopy 32p0, 4, 0
    vfpcopy 32p1, 4, 1
    vfpcopy 64p0, 8, 0
    vfpcopy 64p1, 8, 1

/* 128-byte block: two back-to-back 64-byte halves, d0-d7 only. */
    .p2align 4
    .globl _memopt_vfp_128p0
_memopt_vfp_128p0:
    push    {r4, lr}
110:
    cmp     r2, #128
    blo     120f
    vldr    d0, [r1]
    vldr    d1, [r1, #8]
    vldr    d2, [r1, #16]
    vldr    d3, [r1, #24]
    vldr    d4, [r1, #32]
    vldr    d5, [r1, #40]
    vldr    d6, [r1, #48]
    vldr    d7, [r1, #56]
    add     r1, r1, #64
    vstr    d0, [r0]
    vstr    d1, [r0, #8]
    vstr    d2, [r0, #16]
    vstr    d3, [r0, #24]
    vstr    d4, [r0, #32]
    vstr    d5, [r0, #40]
    vstr    d6, [r0, #48]
    vstr    d7, [r0, #56]
    add     r0, r0, #64
    vldr    d0, [r1]
    vldr    d1, [r1, #8]
    vldr    d2, [r1, #16]
    vldr    d3, [r1, #24]
    vldr    d4, [r1, #32]
    vldr    d5, [r1, #40]
    vldr    d6, [r1, #48]
    vldr    d7, [r1, #56]
    add     r1, r1, #64
    vstr    d0, [r0]
    vstr    d1, [r0, #8]
    vstr    d2, [r0, #16]
    vstr    d3, [r0, #24]
    vstr    d4, [r0, #32]
    vstr    d5, [r0, #40]
    vstr    d6, [r0, #48]
    vstr    d7, [r0, #56]
    add     r0, r0, #64
    subs    r2, r2, #128
    bhs     110b
120:    subs    r2, r2, #4
    ldrhs   r3, [r1], #4
    strhs   r3, [r0], #4
    bhs     120b
121:    subs    r2, r2, #1
    ldrbhs  r3, [r1], #1
    strbhs  r3, [r0], #1
    bhs     121b
    pop     {r4, pc}

    .p2align 4
    .globl _memopt_vfp_128p1
_memopt_vfp_128p1:
    push    {r4, lr}
110:
    cmp     r2, #128
    blo     120f
    pld     [r1, #160]
    vldr    d0, [r1]
    vldr    d1, [r1, #8]
    vldr    d2, [r1, #16]
    vldr    d3, [r1, #24]
    vldr    d4, [r1, #32]
    vldr    d5, [r1, #40]
    vldr    d6, [r1, #48]
    vldr    d7, [r1, #56]
    add     r1, r1, #64
    vstr    d0, [r0]
    vstr    d1, [r0, #8]
    vstr    d2, [r0, #16]
    vstr    d3, [r0, #24]
    vstr    d4, [r0, #32]
    vstr    d5, [r0, #40]
    vstr    d6, [r0, #48]
    vstr    d7, [r0, #56]
    add     r0, r0, #64
    vldr    d0, [r1]
    vldr    d1, [r1, #8]
    vldr    d2, [r1, #16]
    vldr    d3, [r1, #24]
    vldr    d4, [r1, #32]
    vldr    d5, [r1, #40]
    vldr    d6, [r1, #48]
    vldr    d7, [r1, #56]
    add     r1, r1, #64
    vstr    d0, [r0]
    vstr    d1, [r0, #8]
    vstr    d2, [r0, #16]
    vstr    d3, [r0, #24]
    vstr    d4, [r0, #32]
    vstr    d5, [r0, #40]
    vstr    d6, [r0, #48]
    vstr    d7, [r0, #56]
    add     r0, r0, #64
    subs    r2, r2, #128
    bhs     110b
120:    subs    r2, r2, #4
    ldrhs   r3, [r1], #4
    strhs   r3, [r0], #4
    bhs     120b
121:    subs    r2, r2, #1
    ldrbhs  r3, [r1], #1
    strbhs  r3, [r0], #1
    bhs     121b
    pop     {r4, pc}
