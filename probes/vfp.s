.syntax unified
.arm
.text
.align 2
.globl _sum_vfp
_sum_vfp:
    vmov s0, r0
    vmov s1, r1
    vadd.f32 s0, s0, s1
    vmov r0, s0
    bx lr
