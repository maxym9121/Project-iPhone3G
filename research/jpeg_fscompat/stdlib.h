/* Stage 1.2j-3: freestanding <stdlib.h> for the vendored libjpeg build
 * only. The only stdlib consumer in the decode set is jerror.c's default
 * error_exit (exit(EXIT_FAILURE)); the guest overrides error_exit before
 * any error, but the call must still compile and link, so the shim maps
 * exit onto jpeg_fs_exit (research/jpeg_fs_stdio.c: a marked, never-
 * returning sink). On the host build the real header is reached through
 * include_next. */
#ifndef JPEG_FSCOMPAT_STDLIB_H
#ifndef JPEG_FREESTANDING
#include_next <stdlib.h>
#else
#define JPEG_FSCOMPAT_STDLIB_H
void jpeg_fs_exit(int code);
#define exit jpeg_fs_exit
#endif
#endif
