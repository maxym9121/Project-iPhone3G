/* Stage 1.2j-4: CLZ-normalized binary long division for ARMv6 A32.

Project-own implementation of the classic normalize-then-shift-subtract
scheme (same family as compiler-rt's ARM udivsi3 asm, written from the
algorithm description, not transcribed): both magnitudes are aligned with
clz so the loop runs exactly k+1 quotient-bit iterations, where
k = clz(den) - clz(num) - magnitude-adaptive, few iterations for small
operands and never more than 32.

The research/divstd.c semantics are preserved exactly:
  - division by zero: quotient 0; modulo returns the dividend;
  - INT_MIN / -1 wraps to INT_MIN without trapping;
  - truncating division/modulo (remainder takes the dividend's sign).

Symbols (Mach-O underscore prefix added by the assembler):
  _memopt_udivsi3   r0=num, r1=den -> r0=quotient, r1=remainder
  _memopt_divsi3    r0=a,   r1=b   -> r0=quotient
  _memopt_umodsi3   r0=a,   r1=b   -> r0=remainder
  _memopt_modsi3    r0=a,   r1=b   -> r0=remainder
  _memopt_udivmodsi4 r0=num, r1=den, r2=rem_ptr -> r0=quotient, *rem_ptr=rem
  _memopt_divmodsi4  r0=a,   r1=b,   r2=rem_ptr -> r0=quotient, *rem_ptr=rem

ABI: r0-r3/ip/lr volatile, r4 pushed where used; no r9 use.

    .text
    .arm
    .p2align 2

    .globl _memopt_udivsi3
_memopt_udivsi3:
    cmp     r1, #0
    bxeq    lr                  /* den == 0: quotient 0 (r0), rem a (r1) */
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3          /* k = clz(den) - clz(num) */
    movmi   r0, #0              /* num < den: q = 0, r1 = num already */
    bxmi    lr
    mov     r1, r1, lsl r2      /* align magnitudes */
    mov     r3, #0              /* q */
1:  cmp     r0, r1
    subhs   r0, r0, r1          /* does not touch flags */
    adc     r3, r3, r3          /* q = 2*q + (num >= den) */
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     1b
    mov     r1, r0              /* remainder */
    mov     r0, r3              /* quotient */
    bx      lr

    .p2align 2
    .globl _memopt_divsi3
_memopt_divsi3:
    cmp     r1, #0
    moveq   r0, #0
    bxeq    lr                  /* b == 0 -> 0, divstd semantics */
    and     ip, r0, #0x80000000
    eor     lr, r0, r1
    and     lr, lr, #0x80000000 /* result sign */
    cmp     r0, #0
    rsbmi   r0, r0, #0
    cmp     r1, #0
    rsbmi   r1, r1, #0
    push    {r4, lr}
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3
    mov     r3, #0              /* q = 0 (also the num < den answer) */
    bmi     2f
    mov     r1, r1, lsl r2
3:  cmp     r0, r1
    subhs   r0, r0, r1
    adc     r3, r3, r3
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     3b
2:  /* |rem| in r0 (unused here), q in r3 */
    tst     lr, #0x80000000
    rsbmi   r3, r3, #0
    mov     r0, r3
    pop     {r4, pc}

    .p2align 2
    .globl _memopt_umodsi3
_memopt_umodsi3:
    cmp     r1, #0
    bxeq    lr                  /* den == 0: rem = dividend (divstd) */
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3
    bxmi    lr                  /* num < den: rem = num already in r0 */
    push    {r4, lr}
    mov     r4, r1
    mov     r1, r1, lsl r2
1:  cmp     r0, r1
    subhs   r0, r0, r1
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     1b
    mov     r0, r0              /* remainder in r0 */
    pop     {r4, pc}

    .p2align 2
    .globl _memopt_modsi3
_memopt_modsi3:
    cmp     r1, #0
    bxeq    lr                  /* den == 0: rem = dividend */
    and     ip, r0, #0x80000000 /* remainder takes the dividend's sign */
    cmp     r0, #0
    rsbmi   r0, r0, #0
    cmp     r1, #0
    rsbmi   r1, r1, #0
    push    {r4, lr}
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3
    bmi     2f                  /* |a| < |b|: rem = |a| */
    mov     r4, r1
    mov     r1, r1, lsl r2
1:  cmp     r0, r1
    subhs   r0, r0, r1
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     1b
2:  /* |rem| in r0 */
    tst     ip, #0x80000000
    rsbmi   r0, r0, #0
    pop     {r4, pc}

    .p2align 2
    .globl _memopt_udivmodsi4
_memopt_udivmodsi4:
    /* r0 = num, r1 = den, r2 = rem pointer (may be NULL), r0 = quotient. */
    cmp     r1, #0
    bne     1f
    mov     r3, r0              /* den == 0: *rem = num, return 0 */
    mov     r0, #0
    cmp     r2, #0
    strne   r3, [r2]
    bx      lr
1:  push    {r4, lr}
    mov     r4, r2
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3
    mov     r3, #0              /* q = 0 (also the num < den answer) */
    bmi     2f                  /* num < den: q = 0, rem = num */
    mov     r1, r1, lsl r2
3:  cmp     r0, r1
    subhs   r0, r0, r1
    adc     r3, r3, r3
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     3b
2:  /* q in r3, rem in r0 */
    cmp     r4, #0
    strne   r0, [r4]
    mov     r0, r3
    pop     {r4, pc}

    .p2align 2
    .globl _memopt_divmodsi4
_memopt_divmodsi4:
    /* r0 = a, r1 = b, r2 = rem pointer (may be NULL), r0 = quotient. */
    cmp     r1, #0
    bne     1f
    mov     r3, r0              /* b == 0: *rem = a, return 0 */
    mov     r0, #0
    cmp     r2, #0
    strne   r3, [r2]
    bx      lr
1:  and     ip, r0, #0x80000000 /* remainder sign = dividend sign */
    eor     lr, r0, r1
    and     lr, lr, #0x80000000 /* quotient sign */
    cmp     r0, #0
    rsbmi   r0, r0, #0
    cmp     r1, #0
    rsbmi   r1, r1, #0
    push    {r4, lr}
    mov     r4, r2
    clz     r2, r1
    clz     r3, r0
    subs    r2, r2, r3
    mov     r3, #0              /* q = 0 (also the |a| < |b| answer) */
    bmi     2f
    mov     r1, r1, lsl r2
3:  cmp     r0, r1
    subhs   r0, r0, r1
    adc     r3, r3, r3
    mov     r1, r1, lsr #1
    subs    r2, r2, #1
    bhs     3b
2:  /* |q| in r3, |rem| in r0 */
    tst     lr, #0x80000000
    rsbmi   r3, r3, #0
    tst     ip, #0x80000000
    rsbmi   r0, r0, #0
    cmp     r4, #0
    strne   r0, [r4]
    mov     r0, r3
    pop     {r4, pc}
