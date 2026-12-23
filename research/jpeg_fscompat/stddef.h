/* Stage 1.2j-3: freestanding <stddef.h> for the vendored libjpeg build only
 * (-nostdinc hides the compiler's own resource headers). On the host build
 * the real header is reached through include_next. Mirrors the LZ4
 * fscompat pattern (research/vendor/lz4/fscompat/). */
#ifndef JPEG_FSCOMPAT_STDDEF_H
#ifndef JPEG_FREESTANDING
#include_next <stddef.h>
#else
#define JPEG_FSCOMPAT_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define offsetof(t, m) __builtin_offsetof(t, m)
#endif
#endif
