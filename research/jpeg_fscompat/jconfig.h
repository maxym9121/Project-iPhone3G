/* Stage 1.2j-3: jconfig.h for the vendored IJG libjpeg 9f build (external
 * shim, research/jpeg_fscompat/). The tarball ships jconfig.cfg as the
 * configure template; the vendored tree has no jconfig.h, so this header
 * fills the slot for both the guest (-nostdinc freestanding) and the host
 * (MinGW GCC) build. Content mirrors jconfig.cfg for a 32-bit ANSI target:
 * unsigned char/short exist, stddef.h exists, stdlib.h is NOT pulled (the
 * guest has none; jmemnobs.c is replaced by our pool manager anyway), no
 * BSD strings, no far pointers, no short external names.
 *
 * Capability flags left at their jmorecfg.h defaults: arithmetic coding,
 * progressive and multi-scan decoding, IDCT scaling and block smoothing all
 * stay enabled (Stage 1.2j-3 requires progressive and scaled decoding).
 * JPEG_LIB_VERSION 90 matches the 9-series ABI. DEFAULT_MAX_MEM stays at
 * the library default; our jpeg_mem_init() returns 0 (no limit) like
 * jmemnobs.c, so jmemmgr.c never touches backing store until the static
 * pool itself is exhausted (research/jpeg_mempool.c). */
#ifndef JPEG_FSCOMPAT_JCONFIG_H
#define JPEG_FSCOMPAT_JCONFIG_H

#define JPEG_LIB_VERSION 90

#define HAVE_PROTOTYPES 1
#define HAVE_UNSIGNED_CHAR 1
#define HAVE_UNSIGNED_SHORT 1
#define HAVE_STDDEF_H 1
/* HAVE_STDLIB_H resolves to the fscompat shim: on the host the real
 * header, in the guest a declaration of jpeg_fs_exit + exit mapping (the
 * only stdlib consumer is jerror.c's default error_exit, overridden
 * before use). No malloc: memory comes from research/jpeg_mempool.c. */
#define HAVE_STDLIB_H 1
#undef CHAR_IS_UNSIGNED
#undef NEED_BSD_STRINGS
#undef NEED_SYS_TYPES_H
#undef NEED_FAR_POINTERS
#undef NEED_SHORT_EXTERNAL_NAMES
#undef INCOMPLETE_TYPES_BROKEN

#ifdef JPEG_INTERNALS
#undef RIGHT_SHIFT_IS_UNSIGNED
#undef INLINE
#undef DEFAULT_MAX_MEM
#undef NO_MKTEMP
/* No environment on the freestanding guest; jmemmgr.c then skips its
 * JPEGMEM getenv()/sscanf() block (documented jconfig option). The host
 * benchmark defines it too, so max_memory_to_use cannot drift with the
 * shell environment - the arena governs, deterministically. */
#define NO_GETENV 1
#endif /* JPEG_INTERNALS */

/* Windows host builds (MinGW benchmark): <windows.h> is included first in
 * the benchmark translation unit, so basetsd.h/rpcndr.h already provide
 * INT32 and boolean; HAVE_BOOLEAN keeps jmorecfg.h from redefining them.
 * Same block as the shipped jconfig.cfg for _WIN32. */
#ifdef _WIN32
#ifndef __RPCNDR_H__
typedef unsigned char boolean;
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif
#define HAVE_BOOLEAN
#endif

#endif /* JPEG_FSCOMPAT_JCONFIG_H */
