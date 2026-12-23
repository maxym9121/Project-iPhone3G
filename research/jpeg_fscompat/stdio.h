/* Stage 1.2j-3: freestanding <stdio.h> for the vendored libjpeg build only.
 * jinclude.h pulls <stdio.h> unconditionally (jpeglib.h keeps a FILE* in
 * jpeg_error_mgr.trace_file), and jerror.c prints one "%s\n" line to stderr
 * per message. The guest has no libc, so this header provides a minimal
 * opaque FILE and stderr/fprintf declarations backed by
 * research/jpeg_fs_stdio.c (a bounded static sink; no console output).
 * Data paths never touch stdio: decoding uses our memory source
 * (research/jpeg_srcmem.c), not jdatasrc.c. On the host build the real
 * header is reached through include_next. */
#ifndef JPEG_FSCOMPAT_STDIO_H
#ifndef JPEG_FREESTANDING
#include_next <stdio.h>
#else
#define JPEG_FSCOMPAT_STDIO_H
typedef struct { int jpeg_fs_file_marker; } FILE;
extern FILE *stderr;
int fprintf(FILE *restrict f, const char *restrict fmt, ...);
int sprintf(char *restrict s, const char *restrict fmt, ...);
#endif
#endif
