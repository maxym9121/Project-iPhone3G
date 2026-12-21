.text
.arm
.align 2
.globl _mem_copy_a32
_mem_copy_a32:
    mov r3, r0
    cmp r2, #4
    blo 4f
    eor r12, r1, r3
    tst r12, #3
    bne 4f
1:  tst r3, #3
    beq 2f
    ldrb r12, [r1], #1
    strb r12, [r3], #1
    sub r2, r2, #1
    b 1b
2:  cmp r2, #16
    blo 3f
    push {r4-r6, lr}
5:  ldmia r1!, {r4-r6, r12}
    stmia r3!, {r4-r6, r12}
    sub r2, r2, #16
    cmp r2, #16
    bhs 5b
    pop {r4-r6, lr}
3:  cmp r2, #4
    ldrhs r12, [r1], #4
    strhs r12, [r3], #4
    subhs r2, r2, #4
    bhs 3b
4:  subs r2, r2, #1
    ldrbhs r12, [r1], #1
    strbhs r12, [r3], #1
    bhs 4b
    bx lr

.globl _mem_fill_a32
_mem_fill_a32:
    mov r3, r0
    cmp r2, #4
    blo 4f
1:  tst r3, #3
    beq 2f
    strb r1, [r3], #1
    sub r2, r2, #1
    b 1b
2:  uxtb r1, r1
    orr r1, r1, r1, lsl #8
    orr r1, r1, r1, lsl #16
3:  cmp r2, #16
    strhs r1, [r3], #4
    strhs r1, [r3], #4
    strhs r1, [r3], #4
    strhs r1, [r3], #4
    subhs r2, r2, #16
    bhs 3b
5:  cmp r2, #4
    strhs r1, [r3], #4
    subhs r2, r2, #4
    bhs 5b
4:  subs r2, r2, #1
    strbhs r1, [r3], #1
    bhs 4b
    bx lr

.globl _mem_length_a32
_mem_length_a32:
    mov r1, r0
1:  ldrb r2, [r1], #1
    cmp r2, #0
    ldrbne r2, [r1], #1
    cmpne r2, #0
    ldrbne r2, [r1], #1
    cmpne r2, #0
    ldrbne r2, [r1], #1
    cmpne r2, #0
    bne 1b
    sub r0, r1, r0
    sub r0, r0, #1
    bx lr

.globl _mem_compare_a32
_mem_compare_a32:
1:  ldrb r2, [r0], #1
    ldrb r3, [r1], #1
    cmp r2, r3
    bne 2f
    cmp r2, #0
    bne 1b
2:  sub r0, r2, r3
    bx lr
