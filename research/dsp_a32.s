.text
.arm
.align 2
.globl _dsp_sad8_a32
_dsp_sad8_a32:
    push {r4, lr}
    mov r3, #0
    orr r12, r0, r1
    tst r12, #3
    bne 2f
1:  cmp r2, #4
    blo 2f
    ldr r12, [r0], #4
    ldr r4, [r1], #4
    usad8 r12, r12, r4
    add r3, r3, r12
    sub r2, r2, #4
    b 1b
2:  cmp r2, #0
    beq 3f
    ldrb r12, [r0], #1
    ldrb r4, [r1], #1
    cmp r12, r4
    subhi r12, r12, r4
    subls r12, r4, r12
    add r3, r3, r12
    subs r2, r2, #1
    bne 2b
3:  mov r0, r3
    pop {r4, pc}

.globl _dsp_blend_rgba_a32
_dsp_blend_rgba_a32:
    push {r4-r7, lr}
    mov r9, r0
    ldr r4, [sp, #20]
    and r4, r4, #255
    rsb r12, r4, #255
    mov r7, r3
1:  cmp r7, #0
    beq 3f
    mov r6, #4
2:  ldrb r5, [r1], #1
    ldrb r3, [r2], #1
    mul r5, r5, r4
    mul r3, r3, r12
    add r5, r5, r3
    add r5, r5, #128
    add r5, r5, r5, lsr #8
    lsr r5, r5, #8
    strb r5, [r0], #1
    subs r6, r6, #1
    bne 2b
    subs r7, r7, #1
    bne 1b
3:  mov r0, r9
    pop {r4-r7, pc}

.globl _dsp_swap_rb_a32
_dsp_swap_rb_a32:
    mov r3, r0
    orr r12, r0, r1
    tst r12, #3
    bne 2f
    cmp r2, #0
    bxeq lr
1:  ldr r12, [r1], #4
    eor r9, r12, r12, ror #16
    bic r9, r9, #0xff00
    bic r9, r9, #0xff000000
    eor r12, r12, r9
    str r12, [r3], #4
    subs r2, r2, #1
    bne 1b
    bx lr
2:  cmp r2, #0
    bxeq lr
    ldrb r12, [r1]
    ldrb r9, [r1, #2]
    strb r12, [r3, #2]
    strb r9, [r3]
    ldrb r12, [r1, #1]
    strb r12, [r3, #1]
    ldrb r12, [r1, #3]
    strb r12, [r3, #3]
    add r1, r1, #4
    add r3, r3, #4
    subs r2, r2, #1
    bne 2b
    bx lr

.globl _dsp_dot16_a32
_dsp_dot16_a32:
    push {r4, lr}
    mov r3, #0
    orr r12, r0, r1
    tst r12, #3
    bne 2f
    cmp r2, #2
    blo 2f
1:  ldr r12, [r0], #4
    ldr r4, [r1], #4
    smlad r3, r12, r4, r3
    sub r2, r2, #2
    cmp r2, #2
    bhs 1b
2:  cmp r2, #0
    beq 4f
3:  ldrsh r12, [r0], #2
    ldrsh r4, [r1], #2
    mla r3, r12, r4, r3
    subs r2, r2, #1
    bne 3b
4:  mov r0, r3
    pop {r4, pc}

.globl _dsp_rgb565_a32
_dsp_rgb565_a32:
    tst r1, #1
    bne _dsp_rgb565_c
    tst r0, #3
    bne _dsp_rgb565_c
    cmp r2, #0
    bxeq lr
    push {r4, lr}
    mov r3, r0
1:  ldrh r12, [r1], #2
    lsr r4, r12, #11
    orr r9, r4, r4, lsl #5
    lsr r9, r9, #2
    lsr r4, r12, #5
    and r4, r4, #63
    orr r4, r4, r4, lsl #6
    lsr r4, r4, #4
    orr r9, r9, r4, lsl #8
    and r4, r12, #31
    orr r4, r4, r4, lsl #5
    lsr r4, r4, #2
    orr r9, r9, r4, lsl #16
    orr r9, r9, #0xff000000
    str r9, [r3], #4
    subs r2, r2, #1
    bne 1b
    pop {r4, pc}

.globl _dsp_sat8_a32
_dsp_sat8_a32:
    orr r12, r0, r1
    orr r12, r12, r2
    tst r12, #3
    bne _dsp_sat8_c
    push {r4, lr}
    mov r4, r0
    cmp r3, #4
    blo 2f
1:  ldr lr, [r1], #4
    ldr r12, [r2], #4
    uqadd8 lr, lr, r12
    str lr, [r4], #4
    sub r3, r3, #4
    cmp r3, #4
    bhs 1b
2:  cmp r3, #0
    beq 4f
3:  ldrb lr, [r1], #1
    ldrb r12, [r2], #1
    uqadd8 lr, lr, r12
    strb lr, [r4], #1
    subs r3, r3, #1
    bne 3b
4:  pop {r4, pc}
