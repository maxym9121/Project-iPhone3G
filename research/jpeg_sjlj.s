/* Stage 1.2j-3: minimal setjmp/longjmp for the freestanding ARMv6 guest.
 * A32 Mach-O, Apple ABI: callee-saved r4-r11 (r9 saved too, see the header
 * comment), then sp, then lr. 12 instructions total; no signal handling.
 * Symbols follow the Mach-O underscore convention of the other A32 modules
 * (research/memarm.s). Pure ARM state only: the guest pipeline is -marm,
 * so the restored return address never carries the Thumb bit; longjmp also
 * masks bit 0 defensively before the interworking branch. */

    .text
    .arm
    .align 2

    .globl _jpeg_setjmp
_jpeg_setjmp:
    /* r0 = jpeg_jmp_buf; return 0 on the direct return. */
    stmia   r0!, {r4-r11}
    str     sp, [r0], #4
    str     lr, [r0]
    mov     r0, #0
    bx      lr

    .globl _jpeg_longjmp
_jpeg_longjmp:
    /* r0 = jpeg_jmp_buf, r1 = value; restores r4-r11, sp, lr and returns
     * to the jpeg_setjmp caller with r0 = value. The ldm list touches
     * neither r0 nor r1, so the buffer pointer survives the load and the
     * value moves into r0 afterwards. */
    ldmia   r0, {r4-r11, sp, lr}
    bic     lr, lr, #1
    mov     r0, r1
    bx      lr
