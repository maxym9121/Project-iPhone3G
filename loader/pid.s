.syntax unified
.arm
.text
.align 2
.globl _test_pid
_test_pid:
    mov r12,#20
    svc #0x80
    bx lr
