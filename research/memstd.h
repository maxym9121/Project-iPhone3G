#ifndef RESEARCH_MEMSTD_H
#define RESEARCH_MEMSTD_H

/* Freestanding memory primitives; see memstd.c. Must be compiled with
 * -fno-builtin (see the comment in memstd.c). */
typedef __SIZE_TYPE__ size_t;

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
#endif
