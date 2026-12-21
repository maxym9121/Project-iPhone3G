/* Freestanding shims for the vendored LZ4 build only (-nostdinc hides the
 * compiler's own resource headers). Scoped to projects that list this
 * directory in "include_dirs"; never a global system-header replacement.
 * Content mirrors exactly what lz4.h/lz4.c consume: size_t, ptrdiff_t,
 * NULL and offsetof. */
#ifndef LZ4_FSCOMPAT_STDDEF_H
#define LZ4_FSCOMPAT_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define offsetof(t, m) __builtin_offsetof(t, m)
#endif
