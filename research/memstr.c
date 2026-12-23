#include "memstr.h"

void *mem_copy_c(void *dst, const void *src, mem_size n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (mem_size i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

void *mem_fill_c(void *dst, int value, mem_size n)
{
    unsigned char *d = dst;
    for (mem_size i = 0; i < n; ++i) d[i] = (unsigned char)value;
    return dst;
}

mem_size mem_length_c(const char *s)
{
    const char *p = s;
    while (*p) ++p;
    return (mem_size)(p - s);
}

int mem_compare_c(const char *a, const char *b)
{
    const unsigned char *s = (const unsigned char *)a;
    const unsigned char *t = (const unsigned char *)b;
    while (*s && *s == *t) { ++s; ++t; }
    return *s - *t;
}

/* Stage 1.2j-4: C references for the bounded string operations. */
mem_size mem_strncmp_c(const char *a, const char *b, mem_size n)
{
    const unsigned char *s = (const unsigned char *)a;
    const unsigned char *t = (const unsigned char *)b;
    while (n && *s == *t) {
        if (!*s) return 0;
        ++s; ++t; --n;
    }
    return n ? *s - *t : 0;
}

int mem_memcmp_c(const void *a, const void *b, mem_size n)
{
    const unsigned char *s = a;
    const unsigned char *t = b;
    for (; n && *s == *t; ++s, ++t, --n) {}
    return n ? (*s < *t ? -1 : 1) : 0;
}

const void *mem_memchr_c(const void *p, int c, mem_size n)
{
    const unsigned char *s = p;
    unsigned char v = (unsigned char)c;
    for (; n; ++s, --n)
        if (*s == v) return s;
    return 0;
}
