/* Hybrid memcpy width variants - project-own code (Stage 1.2i-1).

The family is kept as SEPARATE implementations for the future PHYSICAL
benchmark on the iPhone 3G: no winner is chosen by Unicorn hook counts
alone (hooks are executed-instruction counts, not cycles; pld is nearly
free on real hardware, so the 0/1/2-pld ranking measured in Unicorn does
not predict the device ranking).

Variants (64-byte iterations, pld step 32 bytes = ARM1176 cache line):
  _mem_copy_hyb64p0  no pld in the main loop (0 per 64B)
  _mem_copy_hyb64p1  one pld per iteration, aimed at the next 32B block
  _mem_copy_hyb64p2  two pld per iteration (Apple dyld scheme: each pld
                     targets one line ahead of the next load)
  _mem_copy_hyb128   128-byte iterations, pld per 32B line, cascade:
                     64-byte loop for the [64,128) range, arm-mem fallback
                     below 64

Shared contract: exact non-overlapping memcpy semantics (same as
research/memstr.h mem_copy_*), no overfetch (Apple-style pre-decrement
accounting with recovered remainder, one conditional 32B block plus a
byte tail for the remainder), every alignment class handled (32B-aligned
fast path, otherwise a branch to the arm-mem port _mem_copy_am, which is
byte-exact on all alignments), Apple ARMv6 ABI (r4-r8/r10-r11 preserved;
r9 volatile and never touched; r12 scratch).

Main loop register set matches the Apple dyld shape: data r3,r4,r5,r6,
r8,r10,r11,r12; pointers r0/r1; counter r2.
*/
    .text
    .arm

.macro HYB name, width, pld_mode
    .p2align 4
    .globl _mem_copy_\name
_mem_copy_\name:
    push    {r0, r4, r5, r6, r8, r10, r11}
    orr     r3, r0, r1
    ands    r3, r3, #31
    bne     9f
    cmp     r2, #\width
    blo     9f
    sub     r2, r2, #\width
.ifeq \width-64
1:  ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
  .ifeq \pld_mode-2
    pld     [r1, #32]
  .endif
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
    subs    r2, r2, #64
  .ifeq \pld_mode-1
    pld     [r1]
  .endif
  .ifeq \pld_mode-2
    pld     [r1, #32]
  .endif
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    bge     1b
.else
1:  ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
    pld     [r1, #32]
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
    pld     [r1, #32]
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
    pld     [r1, #32]
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
    subs    r2, r2, #128
    pld     [r1, #32]
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    bge     1b
.endif
    adds    r2, r2, #\width
    beq     8f
    cmp     r2, #32
    blo     2f
    ldm     r1!, {r3, r4, r5, r6, r8, r10, r11, ip}
  .ifeq \pld_mode-2
    pld     [r1, #32]
  .endif
    stm     r0!, {r3, r4, r5, r6, r8, r10, r11, ip}
    subs    r2, r2, #32
2:  cmp     r2, #0
    beq     8f
3:  ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    subs    r2, r2, #1
    bne     3b
8:  pop     {r0, r4, r5, r6, r8, r10, r11}
    bx      lr
9:  pop     {r0, r4, r5, r6, r8, r10, r11}
    b       _mem_copy_am
.endm

    HYB hyb64p0, 64, 0
    HYB hyb64p1, 64, 1
    HYB hyb64p2, 64, 2
    HYB hyb128, 128, 2
