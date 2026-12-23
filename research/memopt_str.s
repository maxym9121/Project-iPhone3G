/*-
 * Copyright (c) 2012 The NetBSD Foundation, Inc.
 * All rights reserved.
 *
 * This code is derived from software contributed to The NetBSD Foundation
 * by Matt Thomas of 3am Software Foundry.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * Copyright (c) 2012-2014 ARM Ltd
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the company may not be used to endorse or promote
 *    products derived from this software without specific prior written
 *    permission.
 *
 * THIS SOFTWARE IS PROVIDED BY ARM LTD ``AS IS'' AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL ARM LTD BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 * TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/* Stage 1.2j-4: word-at-a-time string primitives for ARMv6 A32.

Symbols:
  _mem_length_opt    strlen, ported from NetBSD strlen_arm.S (BSD-2)
  _mem_compare_opt   strcmp, adapted from newlib strcmp-armv6.S (BSD-3 ARM Ltd)
  _mem_strncmp_opt   strncmp, project-own word-at-a-time by the strcmp pattern
  _mem_memchr_opt    memchr(n), project-own word-at-a-time (uqsub8 pattern)

Provenance:
  - strlen upstream: NetBSD src trunk common/lib/libc/arch/arm/string/
    strlen_arm.S v1.11 (Matt Thomas, 3am Software Foundry, 2012; skrll 2023),
    The NetBSD Foundation, BSD-2-Clause. Original SHA-256
    aa0467dadef16d7e277d8a3b48b37cf389f732bd389d3a33b7b370ba4d46d038,
    mirrored gitignored at .local/vendor_survey/netbsd/src/strlen_arm.S.
  - strcmp upstream: newlib newlib/libc/machine/arm/strcmp-armv6.S
    (Copyright (c) 2012-2014 ARM Ltd, BSD-3-Clause). Original SHA-256
    f20751cfc4f9dd85a2ddb056128a22fd73a3551434137df6b03d87f7f5fa8fd4,
    mirrored at .local/vendor_survey/newlib/src/strcmp-armv6.S.
    (Picolibc main carries the same file under the same header.)

Adaptations (everything this port differs from upstream by):
  strlen:
  1. machine/asm.h removed: own entry label, plain bx lr returns; RCSID,
     STRNLEN blocks, Thumb/EABI/UNWIND conditionals and .cfi/.fnstart all
     dropped; only the ARMv6 (_ARM_ARCH_6) little-endian path is kept.
  2. Symbol renamed to the project convention; register use r0-r3 only.
  strcmp:
  3. Upstream mutual-misalignment path (down-align both pointers with bic,
     mask loaded bytes, ldrd reads possibly BEFORE the string start) is
     replaced by a joint byte head that advances both pointers forward to
     word alignment. This avoids reading any byte before the string. After the head the upstream aligned4 loop runs
     (unrolled x2, ldr #8 with a -4 re-read).
  4. Upstream different-offset paths (.Lmisaligned4/.Loverlap1/2/3 byte
     funnel with down-aligned ldr of src2) are replaced by a byte-exact
     byte loop. This also avoids reads before the start of the buffer.
  5. arm_asm.h prologue/epilogue and all .cfi directives dropped; plain
     push/pop. STRCMP_NO_PRECHECK not defined: the first-byte precheck is
     kept (early exit on the common first-byte mismatch).
  6. Return value is the full signed byte difference (as upstream), not a
     saturation.
  strncmp / memchr: project-own (no upstream file).

Overread policy (word-at-a-time granularity):
  - _mem_length_opt / _mem_compare_opt: forward reads only, always starting
    at word- (or double-word-) aligned addresses, so no read can cross a
    4096-byte page boundary (4096 is a multiple of 4/8; an aligned forward
    read lies entirely in one page). The last word/pair may inspect up to 3
    (strlen) / 7 (strcmp) bytes past the terminating NUL byte but never
    beyond the NUL's page. This is the standard word-at-a-time strlen/strcmp
    contract; buffers must not rely on bytes after the NUL staying unread.
  - _mem_strncmp_opt / _mem_memchr_opt: bounded - every read lies within
    [s, s+n). Word loads happen only while n >= 4 and consume exactly the
    4 counted bytes; no byte past the bound is ever touched. Byte-exact and
    page-safe by construction.
  All four functions read only forward; ABI r4-r8/r10-r11 preserved
  (r4/r5 or r4-r7 pushed), r9/r12 scratch per Apple ARMv6 ABI.
*/

    .text
    .arm
    .p2align 2

    .globl _mem_length_opt
_mem_length_opt:
    /* r0 = s, returns r0 = strlen(s). Upstream v6 path: byte-align head,
     * then 4B/iteration uqadd8/mvns word loop, clz for the NUL lane. */
    adds    r2, r0, #4
.Lsl_head:
    tst     r0, #3
    beq     .Lsl_loop
    ldrb    r3, [r0], #1
    cmp     r3, #0
    bne     .Lsl_head
    /* NUL found in the head: r2 was start+4, now subtract 3+the NUL. */
    subs    r2, r2, #3
    subs    r0, r0, r2
    bx      lr
.Lsl_loop:
    mov     r1, #254
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
.Lsl_word:
    ldr     r3, [r0], #4
    uqadd8  r3, r3, r1
    mvns    r3, r3
    beq     .Lsl_word
    rev     r3, r3
    clz     r3, r3
    add     r0, r0, r3, lsr #3
    subs    r0, r0, r2
    bx      lr

    .p2align 2
    .globl _mem_compare_opt
_mem_compare_opt:
    /* r0 = s1, r1 = s2, returns r0 = sign+magnitude byte difference.
     * Upstream registers: src1=r0, src2=r1, data1a/b=r2/r3, data2a/b=r6/r7,
     * syndrome_a=r4, syndrome_b=r5, const_m1=r12. */
    ldrb    r2, [r0]
    ldrb    r3, [r1]
    cmp     r2, #1
    cmpcs   r2, r3
    bne     .Lcp_exit
    push    {r4, r5, r6, r7, lr}
    mvn     r12, #0
    orr     r2, r0, r1
    tst     r2, #7
    bne     .Lcp_class
.Lcp_loop8:
    /* Both 8-byte aligned: upstream unrolled x2 ldrd loop. */
    ldrd    r2, r3, [r0], #16
    ldrd    r6, r7, [r1], #16
    uadd8   r5, r2, r12
    eor     r4, r2, r6
    sel     r4, r4, r12
    uadd8   r5, r3, r12
    eor     r5, r3, r7
    sel     r5, r5, r12
    orrs    r5, r5, r4
    bne     .Lcp_diff8
    ldrd    r2, r3, [r0, #-8]
    ldrd    r6, r7, [r1, #-8]
    uadd8   r5, r2, r12
    eor     r4, r2, r6
    sel     r4, r4, r12
    uadd8   r5, r3, r12
    eor     r5, r3, r7
    sel     r5, r5, r12
    orrs    r5, r5, r4
    beq     .Lcp_loop8
.Lcp_diff8:
    cmp     r4, #0
    bne     .Lcp_extract
    mov     r4, r5
    mov     r2, r3
    mov     r6, r7
.Lcp_extract:
    rev     r4, r4
    clz     r4, r4
    bic     r4, r4, #7
    lsr     r1, r6, r4
    lsr     r2, r2, r4
    and     r0, r2, #255
    and     r1, r1, #255
    sub     r0, r0, r1
    pop     {r4, r5, r6, r7, pc}
.Lcp_class:
    eor     r2, r0, r1
    tst     r2, #3
    bne     .Lcp_byte
    /* Same alignment class. Joint byte head advances both pointers forward
     * to word alignment (project-own; replaces the upstream down-align +
     * mask, which reads before the strings). */
.Lcp_head:
    tst     r0, #3
    beq     .Lcp_loop4
    ldrb    r2, [r0], #1
    ldrb    r3, [r1], #1
    cmp     r2, r3
    bne     .Lcp_ret
    cmp     r2, #0
    beq     .Lcp_zero
    b       .Lcp_head
.Lcp_loop4:
    /* Both word aligned: upstream aligned4 loop, unrolled x2. */
    ldr     r2, [r0], #8
    ldr     r6, [r1], #8
    uadd8   r5, r2, r12
    eor     r4, r2, r6
    sel     r4, r4, r12
    cmp     r4, #0
    bne     .Lcp_extract
    ldr     r2, [r0, #-4]
    ldr     r6, [r1, #-4]
    uadd8   r5, r2, r12
    eor     r4, r2, r6
    sel     r4, r4, r12
    cmp     r4, #0
    beq     .Lcp_loop4
    b       .Lcp_extract
.Lcp_byte:
    /* Different alignment classes: byte-exact loop (project-own). */
    ldrb    r2, [r0], #1
    ldrb    r3, [r1], #1
    cmp     r2, r3
    bne     .Lcp_ret
    cmp     r2, #0
    bne     .Lcp_byte
.Lcp_zero:
    mov     r0, #0
    pop     {r4, r5, r6, r7, pc}
.Lcp_ret:
    subs    r0, r2, r3
    pop     {r4, r5, r6, r7, pc}
.Lcp_exit:
    sub     r0, r2, r3
    bx      lr

    .p2align 2
    .globl _mem_strncmp_opt
_mem_strncmp_opt:
    /* r0 = s1, r1 = s2, r2 = n, returns r0. Project-own bounded word
     * compare: joint byte head to word alignment, then exact 4-byte word
     * loop with the strcmp syndrome (sel picks 0xff lanes where s1 has a
     * NUL, so the shared extract yields 0 for equal-through-NUL, negative
     * when s1 ends first, else the byte difference), then a byte tail.
     * Every read stays within [s, s+n). */
    cmp     r2, #0
    moveq   r0, #0
    bxeq    lr
    push    {r4, r5, lr}
    mvn     r5, #0
.Lsn_head:
    cmp     r2, #0
    beq     .Lsn_zero
    orr     r3, r0, r1
    tst     r3, #3
    bne     .Lsn_byte
    cmp     r2, #4
    blo     .Lsn_byte
.Lsn_word:
    ldr     r3, [r0], #4
    ldr     ip, [r1], #4
    subs    r2, r2, #4
    uadd8   r4, r3, r5
    eor     r4, r3, ip
    sel     r4, r4, r5
    cmp     r4, #0
    bne     .Lsn_diff
    cmp     r2, #4
    bhs     .Lsn_word
.Lsn_byte:
    subs    r2, r2, #1
    blo     .Lsn_zero
    ldrb    r3, [r0], #1
    ldrb    ip, [r1], #1
    cmp     r3, ip
    bne     .Lsn_diffb
    cmp     r3, #0
    beq     .Lsn_zero
    b       .Lsn_head
.Lsn_zero:
    mov     r0, #0
    pop     {r4, r5, pc}
.Lsn_diffb:
    subs    r0, r3, ip
    pop     {r4, r5, pc}
.Lsn_diff:
    rev     r4, r4
    clz     r4, r4
    bic     r4, r4, #7
    lsr     r3, r3, r4
    lsr     ip, ip, r4
    and     r0, r3, #255
    and     r1, ip, #255
    subs    r0, r0, r1
    pop     {r4, r5, pc}

    .p2align 2
    .globl _mem_memchr_opt
_mem_memchr_opt:
    /* XOR against the replicated target, then saturated 1 - lane.
     * Each match yields 1, every other lane yields 0. */
    uxtb    r1, r1
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
    mov     ip, #1
    orr     ip, ip, ip, lsl #8
    orr     ip, ip, ip, lsl #16
.Lmc_head:
    cmp     r2, #4
    blo     .Lmc_tail
    tst     r0, #3
    bne     .Lmc_byte
.Lmc_word:
    ldr     r3, [r0], #4
    sub     r2, r2, #4
    eor     r3, r3, r1
    uqsub8  r3, ip, r3
    cmp     r3, #0
    bne     .Lmc_found
    cmp     r2, #4
    bhs     .Lmc_word
.Lmc_tail:
    cmp     r2, #0
    moveq   r0, #0
    bxeq    lr
.Lmc_byte:
    ldrb    r3, [r0]
    eor     r3, r3, r1
    tst     r3, #255
    bxeq    lr
    add     r0, r0, #1
    sub     r2, r2, #1
    b       .Lmc_head
.Lmc_found:
    rev     r3, r3
    clz     r3, r3
    sub     r0, r0, #4
    add     r0, r0, r3, lsr #3
    bx      lr
