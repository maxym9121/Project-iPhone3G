/* Stage 1.2j-3: freestanding <string.h> for the vendored libjpeg build
 * only. jinclude.h maps MEMZERO/MEMCOPY onto memset/memcpy, and the
 * compiler lowers struct copies to memcpy/memmove libcalls; the guest gets
 * definitions from research/memstd.c (unchanged project code). On the host
 * build the real header is reached through include_next. */
#ifndef JPEG_FSCOMPAT_STRING_H
#ifndef JPEG_FREESTANDING
#include_next <string.h>
#else
#define JPEG_FSCOMPAT_STRING_H
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int value, size_t n);
int memcmp(const void *a, const void *b, size_t n);
/* jerror.h's ERREXITS macro (string message parameters) */
char *strncpy(char *dst, const char *src, size_t n);
#endif
#endif
