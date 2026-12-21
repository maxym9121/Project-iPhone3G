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
