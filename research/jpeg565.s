/* A32 ARM1176. Input planes and RGB565 output may start at any byte.
 * C's rounded Q16 clamp followed by truncation equals a single USAT
 * applied to the rounded sum shifted by 16+3 (green 16+2). All partial
 * products and sums fit signed 32 bits for the full input range.
 * r0=dst, r1=Y, r2=Cb, r3=Cr, [sp]=pixels. */
    .text
    .arm
    .align 2
    .globl _jpeg565_armv6
_jpeg565_armv6:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    cmp     r4, #0
    beq     Ldone565
    ldr     r5, =91881
    ldr     r6, =116130
    ldr     r7, =-22553
    ldr     r8, =-46802
Lpixel565:
    ldrb    r9, [r2], #1
    ldrb    r10, [r3], #1
    ldrb    r11, [r1], #1
    sub     r9, r9, #128
    sub     r10, r10, #128
    mov     r11, r11, lsl #16
    add     r11, r11, #32768
    mla     r12, r9, r6, r11
    mla     lr, r10, r5, r11
    mla     r11, r9, r7, r11
    usat    r12, #5, r12, asr #19
    mla     r11, r10, r8, r11
    usat    lr, #5, lr, asr #19
    usat    r11, #6, r11, asr #18
    orr     r12, r12, lr, lsl #11
    orr     r12, r12, r11, lsl #5
    strb    r12, [r0], #1
    mov     r12, r12, lsr #8
    strb    r12, [r0], #1
    subs    r4, r4, #1
    bne     Lpixel565
Ldone565:
    pop     {r4-r11, pc}
    .ltorg
