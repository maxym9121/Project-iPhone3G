/* Stage 1.2j-5, optional replacement TU for vendor/lz4/lz4.c (not both).
 * Upstream v1.10.0 ebb370ca83af193212df4dcbadcc5d87bc0de2f0, BSD-2;
 * see vendor/lz4/{LICENSE,README.md}. Local freestanding hooks only.
 * ARM1176, normal RAM, unaligned single-word accesses as in memstr.
 * No widened tail reads, no alignment promises about compressed data. */
#include <stddef.h>

static void j5_copy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n >= 16) {
        __builtin_memcpy(d, s, 16);
        d += 16;
        s += 16;
        n -= 16;
    }
    while (n--) *d++ = *s++;
}

static void j5_move(void *dst, const void *src, size_t n)
{
    size_t a = (size_t)dst, b = (size_t)src;
    if ((a < b ? b - a : a - b) >= n) {
        j5_copy(dst, src, n);
    } else {
        /* In-place final literals can overlap in either direction. */
        unsigned char *d = dst;
        const unsigned char *s = src;
        if (a < b) {
            while (n--) *d++ = *s++;
        } else {
            while (n) { --n; d[n] = s[n]; }
        }
    }
}

static void j5_zero(void *dst, size_t n)
{
    unsigned char *d = dst;
    while (n >= 32) {
        __builtin_memset(d, 0, 32);
        d += 32;
        n -= 32;
    }
    __builtin_memset(d, 0, n);
}

#undef LZ4_memcpy
#undef LZ4_memmove
#undef LZ4_memset
#define LZ4_memcpy(d,s,n) (__builtin_constant_p(n) ? \
    (void)__builtin_memcpy((d),(s),(n)) : j5_copy((d),(s),(n)))
#define LZ4_memmove j5_move
#define LZ4_memset(d,c,n) ((__builtin_constant_p(c) && (c)==0 && (n)>=32) ? \
    j5_zero((d),(n)) : (void)__builtin_memset((d),(c),(n)))
/* Avoid upstream ARMv6 method 2 (typed unaligned pointer dereference). */
#define LZ4_FORCE_MEMORY_ACCESS 0
#include "vendor/lz4/lz4.c"
