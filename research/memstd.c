/* Stage 1.2g-7: freestanding memory primitives for guest builds whose
 * compiler lowers variable-size copies to memcpy/memmove/memset libcalls
 * (C11 requires these even in freestanding environments; clang emits the
 * calls under -ffreestanding). Defining them here satisfies the linker and
 * keeps dyld bindings local -- no libc import is created.
 *
 * This file must be compiled with -fno-builtin (project option
 * "no_builtin_sources" in diagnostics/projects.json): otherwise the loop
 * idiom recognizer would turn these definitions back into calls to
 * themselves. Algorithms are deliberately simple byte loops; performance
 * is measured on research/memstr.c variants instead. */

#include "memstd.h"

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if ((size_t)d - (size_t)s >= n || (size_t)s - (size_t)d >= n) {
        while (n--) *d++ = *s++;
    } else if (d < s) {
        while (n--) *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

void *memset(void *dst, int value, size_t n)
{
    unsigned char *d = dst;
    unsigned char c = (unsigned char)value;
    while (n--) *d++ = c;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a;
    const unsigned char *q = b;
    while (n--) {
        if (*p != *q) return (int)*p - (int)*q;
        p++;
        q++;
    }
    return 0;
}
