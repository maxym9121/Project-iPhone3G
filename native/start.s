.syntax unified
.arm
.text
.align 2
.globl _start
_start:
    mov r7, #0
    ldr r0, [sp]
    add r1, sp, #4
    bic sp, sp, #7
    bl _main
    bl _exit
    b .
