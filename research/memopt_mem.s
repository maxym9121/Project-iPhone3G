/*
Copyright (c) 2013, Raspberry Pi Foundation
Copyright (c) 2013, RISC OS Open Ltd
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/* Stage 1.2j-4: arm-mem v6l memcmp ported to the project Mach-O pipeline.

Provenance (BSD-3-Clause, see notice above):
  upstream: https://github.com/bavison/arm-mem by Ben Avison
            (RISC OS Open Ltd / Raspberry Pi Foundation, 2013)
  file:     memcmp-v6l.S, original SHA-256
            413a87bf9f30122e59f9a5122cfb8ab0824d4745ee25d14879bea86912a1cd0e
            (gitignored mirror: .local/vendor_survey/rpi/arm-mem/memcmp-v6l.S)

Adaptations (same style as the 1.2i-1 memcpymove/memset port in
research/memarm.s, plus):
  - ELF-only directives dropped (.note.GNU-stack, .arch/.object_arch/
    .altmacro, myfunc/.func/.endfunc/.type/.size, .unreq, the #include of
    arm-mem.h); preload macros copied from the already-adapted forms in
    research/memarm.s;
  - combined GNU mnemonics split: ldrmib->ldrbmi, ldrcsh->ldrhcs,
    ldmcsia->ldmcs, adceqs->adcseq;
  - APCS aliases (a1..a4, v1..v6, ip) resolved to r-numbers at file scope;
  - GNU "movlo a1, #-1" written as mvnlo r0, #0 (LLVM immediate rules);
  - entry symbol renamed to _mem_memcmp_am;
  - prefetch_distance kept at the upstream 2 (64-byte lookahead).

Overread policy: none - the upstream accounting is read-exact. Every ldr/
ldrh/ldrb/ldm in the leading, inner, trailing and short paths consumes only
bytes counted against N, so all reads lie within [s1, s1+n) and
[s2, s2+n); no read can cross the page containing s+n. Returns the standard
memcmp sign (-1/0/1), not the byte difference.
*/

    .text
    .arm
    .p2align 2

    .set prefetch_distance, 2

S_1     .req    r0
S_2     .req    r1
N       .req    r2
DAT0    .req    r3
DAT1    .req    r4
DAT2    .req    r5
DAT3    .req    r6
DAT4    .req    r7
DAT5    .req    r8
DAT6    .req    r9
DAT7    .req    r12
OFF     .req    r14

.macro preload_leading_step1  backwards, ptr, base, log2cl
 .if \backwards
        sub     \ptr, \base, #1
        bic     \ptr, \ptr, #(1<<\log2cl)-1
 .else
        bic     \ptr, \base, #(1<<\log2cl)-1
 .endif
 .set OFFSET, 0
 .rept prefetch_distance+1
        pld     [\ptr, #OFFSET]
  .if \backwards
   .set OFFSET, OFFSET-(1<<\log2cl)
  .else
   .set OFFSET, OFFSET+(1<<\log2cl)
  .endif
 .endr
.endm

.macro preload_leading_step2  backwards, ptr, base, log2cl, leading_bytes, tmp
 .if \backwards
        mov     \tmp, \base, lsl #32-(2*\log2cl)
        sbc     \tmp, \tmp, \leading_bytes, lsl #32-\log2cl
        adds    \tmp, \tmp, \leading_bytes, lsl #32-\log2cl
        bcc     61f
        pld     [\ptr, #-(1<<\log2cl)*(prefetch_distance+1)]
 .else
        mov     \tmp, \base, lsl #32-\log2cl
        add     \tmp, \tmp, \leading_bytes, lsl #32-\log2cl
        rsbs    \tmp, \tmp, \leading_bytes, lsl #32-\log2cl
        bls     61f
        pld     [\ptr, #(1<<\log2cl)*(prefetch_distance+1)]
 .endif
61:
.endm

.macro preload_trailing  backwards, base, log2cl, remain, tmp
        /* We need either 0, 1 or 2 extra preloads */
 .if \backwards
        rsb     \tmp, \base, #0
        mov     \tmp, \tmp, lsl #32-\log2cl
 .else
        mov     \tmp, \base, lsl #32-\log2cl
 .endif
        adds    \tmp, \tmp, \remain, lsl #32-\log2cl
        adcseq  \tmp, \tmp, #0
        beq     82f
 .if \backwards
        sub     \tmp, \base, #1
        bic     \tmp, \tmp, #(1<<\log2cl)-1
 .else
        bic     \tmp, \base, #(1<<\log2cl)-1
 .endif
        bcc     81f
 .if \backwards
        pld     [\tmp, #-(1<<\log2cl)*(prefetch_distance+1)]
81:
        pld     [\tmp, #-(1<<\log2cl)*prefetch_distance]
 .else
        pld     [\tmp, #(1<<\log2cl)*(prefetch_distance+2)]
81:
        pld     [\tmp, #(1<<\log2cl)*(prefetch_distance+1)]
 .endif
82:
.endm

.macro preload_all    backwards, narrow_case, shift, base, log2cl, remain, tmp0, tmp1
 .if \backwards
        sub     \tmp0, \base, #1
        bic     \tmp0, \tmp0, #(1<<\log2cl)-1
        pld     [\tmp0]
        sub     \tmp1, \base, \remain, lsl #\shift
 .else
        bic     \tmp0, \base, #(1<<\log2cl)-1
        pld     [\tmp0]
        add     \tmp1, \base, \remain, lsl #\shift
        sub     \tmp1, \tmp1, #1
 .endif
        bic     \tmp1, \tmp1, #(1<<\log2cl)-1
        cmp     \tmp1, \tmp0
        beq     92f
 .if \narrow_case
        pld     [\tmp1]
 .else
91:
  .if \backwards
        sub     \tmp0, \tmp0, #1<<\log2cl
  .else
        add     \tmp0, \tmp0, #1<<\log2cl
  .endif
        cmp     \tmp0, \tmp1
        pld     [\tmp0]
        bne     91b
 .endif
92:
.endm

.macro memcmp_process_head  unaligned
 .if \unaligned
        ldr     DAT0, [S_1], #4
        ldr     DAT1, [S_1], #4
        ldr     DAT2, [S_1], #4
        ldr     DAT3, [S_1], #4
 .else
        ldmia   S_1!, {DAT0, DAT1, DAT2, DAT3}
 .endif
        ldmia   S_2!, {DAT4, DAT5, DAT6, DAT7}
.endm

.macro memcmp_process_tail
        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        cmpeq   DAT2, DAT6
        cmpeq   DAT3, DAT7
        bne     200f
.endm

.macro memcmp_leading_31bytes
        movs    DAT0, OFF, lsl #31
        ldrbmi  DAT0, [S_1], #1
        ldrhcs  DAT1, [S_1], #2
        ldrbmi  DAT4, [S_2], #1
        ldrhcs  DAT5, [S_2], #2
        movpl   DAT0, #0
        movcc   DAT1, #0
        movpl   DAT4, #0
        movcc   DAT5, #0
        submi   N, N, #1
        subcs   N, N, #2
        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        bne     200f
        movs    DAT0, OFF, lsl #29
        ldrmi   DAT0, [S_1], #4
        ldrcs   DAT1, [S_1], #4
        ldrcs   DAT2, [S_1], #4
        ldrmi   DAT4, [S_2], #4
        ldmcs   S_2!, {DAT5, DAT6}
        movpl   DAT0, #0
        movcc   DAT1, #0
        movcc   DAT2, #0
        movpl   DAT4, #0
        movcc   DAT5, #0
        movcc   DAT6, #0
        submi   N, N, #4
        subcs   N, N, #8
        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        cmpeq   DAT2, DAT6
        bne     200f
        tst     OFF, #16
        beq     105f
        memcmp_process_head  1
        sub     N, N, #16
        memcmp_process_tail
105:
.endm

.macro memcmp_trailing_15bytes  unaligned
        movs    N, N, lsl #29
 .if \unaligned
        ldrcs   DAT0, [S_1], #4
        ldrcs   DAT1, [S_1], #4
 .else
        ldmcs   S_1!, {DAT0, DAT1}
 .endif
        ldrmi   DAT2, [S_1], #4
        ldmcs   S_2!, {DAT4, DAT5}
        ldrmi   DAT6, [S_2], #4
        movcc   DAT0, #0
        movcc   DAT1, #0
        movpl   DAT2, #0
        movcc   DAT4, #0
        movcc   DAT5, #0
        movpl   DAT6, #0
        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        cmpeq   DAT2, DAT6
        bne     200f
        movs    N, N, lsl #2
        ldrhcs  DAT0, [S_1], #2
        ldrbmi  DAT1, [S_1]
        ldrhcs  DAT4, [S_2], #2
        ldrbmi  DAT5, [S_2]
        movcc   DAT0, #0
        movpl   DAT1, #0
        movcc   DAT4, #0
        movpl   DAT5, #0
        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        bne     200f
.endm

.macro memcmp_long_inner_loop  unaligned
110:
        memcmp_process_head  \unaligned
        pld     [S_2, #(prefetch_distance*32 + 16)]
        memcmp_process_tail
        memcmp_process_head  \unaligned
        pld     [S_1, OFF]
        memcmp_process_tail
        subs    N, N, #32
        bhs     110b
        /* Just before the final (prefetch_distance+1) 32-byte blocks,
         * deal with final preloads */
        preload_trailing  0, S_1, 5, N, DAT0
        preload_trailing  0, S_2, 5, N, DAT0
        add     N, N, #(prefetch_distance+2)*32 - 16
120:
        memcmp_process_head  \unaligned
        memcmp_process_tail
        subs    N, N, #16
        bhs     120b
        /* Trailing words and bytes */
        tst     N, #15
        beq     199f
        memcmp_trailing_15bytes  \unaligned
199:    /* Reached end without detecting a difference */
        mov     r0, #0
        pop     {r4, r5, r6, r7, r8, r9, pc}
.endm

.macro memcmp_short_inner_loop  unaligned
        subs    N, N, #16     /* simplifies inner loop termination */
        blo     122f
120:
        memcmp_process_head  \unaligned
        memcmp_process_tail
        subs    N, N, #16
        bhs     120b
122:    /* Trailing words and bytes */
        tst     N, #15
        beq     199f
        memcmp_trailing_15bytes  \unaligned
199:    /* Reached end without detecting a difference */
        mov     r0, #0
        pop     {r4, r5, r6, r7, r8, r9, pc}
.endm

/* int memcmp(const void *s1, const void *s2, size_t n);
 * a1 = buffer 1, a2 = buffer 2, a3 = byte count;
 * a1 = >0/=0/<0 if s1 >/=/< s2 (sign only, standard memcmp). */
    .p2align 4
    .globl _mem_memcmp_am
_mem_memcmp_am:
        push    {r4, r5, r6, r7, r8, r9, lr}

        /* To preload ahead as we go, we need at least
         * (prefetch_distance+2) 32-byte blocks */
        cmp     N, #(prefetch_distance+3)*32 - 1
        blo     170f

        /* Long case: adjust N so that the decrement instruction can also
         * test for inner loop termination - it must stop when there are
         * (prefetch_distance+1) complete blocks to go. */
        sub     N, N, #(prefetch_distance+2)*32
        preload_leading_step1  0, DAT0, S_1, 5
        preload_leading_step1  0, DAT1, S_2, 5
        tst     S_2, #31
        beq     154f
        rsb     OFF, S_2, #0 /* no need to AND with 31 here */
        preload_leading_step2  0, DAT0, S_1, 5, OFF, DAT2
        preload_leading_step2  0, DAT1, S_2, 5, OFF, DAT2
        memcmp_leading_31bytes
154:    /* Second source now cacheline (32-byte) aligned. */
        /* Prefetch offset is best selected such that it lies in the
         * first 8 of each 32 bytes. */
        and     OFF, S_1, #31
        rsb     OFF, OFF, #32*prefetch_distance
        tst     S_1, #3
        bne     140f
        memcmp_long_inner_loop  0
140:    memcmp_long_inner_loop  1

170:    /* Short case */
        teq     N, #0
        beq     199f
        preload_all 0, 0, 0, S_1, 5, N, DAT0, DAT1
        preload_all 0, 0, 0, S_2, 5, N, DAT0, DAT1
        tst     S_2, #3
        beq     174f
172:    subs    N, N, #1
        blo     199f
        ldrb    DAT0, [S_1], #1
        ldrb    DAT4, [S_2], #1
        cmp     DAT0, DAT4
        bne     200f
        tst     S_2, #3
        bne     172b
174:    /* Second source now 4-byte aligned */
        tst     S_1, #3
        bne     140f
        memcmp_short_inner_loop  0
140:    memcmp_short_inner_loop  1

200:    /* Difference found: determine sign. */
        rev     DAT0, DAT0
        rev     DAT4, DAT4
        rev     DAT1, DAT1
        rev     DAT5, DAT5
        rev     DAT2, DAT2
        rev     DAT6, DAT6
        rev     DAT3, DAT3
        rev     DAT7, DAT7

        cmp     DAT0, DAT4
        cmpeq   DAT1, DAT5
        cmpeq   DAT2, DAT6
        cmpeq   DAT3, DAT7

        movhi   r0, #1
        mvnlo   r0, #0
        pop     {r4, r5, r6, r7, r8, r9, pc}
