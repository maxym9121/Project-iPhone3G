/* Stage 1.2j-3: minimal setjmp/longjmp for the freestanding ARMv6 guest.
 *
 * libjpeg's error handling requires setjmp/longjmp; the guest has no libc,
 * so research/jpeg_sjlj.s implements both for the Apple ARMv6 (A32) ABI.
 * The buffer saves the caller's callee-saved registers, stack pointer and
 * return address exactly as the Apple setjmp would for our purposes:
 *
 *   jpeg_jmp_buf word 0..7 : r4 r5 r6 r7 r8 r9 r10 r11
 *   word 8                 : sp at the jpeg_setjmp call site
 *   word 9                 : lr (return address into the caller)
 *
 * jpeg_longjmp restores that state and returns to the caller of
 * jpeg_setjmp with the requested value, exactly like a second return of
 * setjmp. r9 is saved although the project ABI marks it call-clobbered:
 * restoring all eight saves four instructions and keeps the buffer
 * self-describing. No signal-mask variant (freestanding guest has none).
 *
 * The guest build (diagnostics/JpegTest.c, projects manifest) compiles
 * jpeg_sjlj.s and calls these directly; jpeg_decode.c goes through the
 * macros below so the setjmp semantics (returns_twice on the declaration)
 * stay visible to the optimizer. Host benchmarks define JPEG_HOST_SETJMP
 * and use the C library setjmp/longjmp instead - identical decode logic,
 * standard host facilities (research/collect_jpeg.py build).
 */
#ifndef JPEG_SJLJ_H
#define JPEG_SJLJ_H

#ifdef JPEG_HOST_SETJMP
#include <setjmp.h>
typedef jmp_buf jpeg_jmp_buf;
#define jpeg_setjmp(env) setjmp(env)
#define jpeg_longjmp(env, val) longjmp((env), (val))
#else
typedef unsigned long jpeg_jmp_buf[10];
int jpeg_setjmp(jpeg_jmp_buf env) __attribute__((returns_twice));
void jpeg_longjmp(jpeg_jmp_buf env, int val) __attribute__((noreturn));
#endif

#endif /* JPEG_SJLJ_H */
