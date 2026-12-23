/* Stage 1.2j-3: system-dependent portion of the libjpeg memory manager
 * (jmemsys.h API) over one static arena with a high-water mark.
 *
 * This file replaces jmemnobs.c at build level (the vendored tree is not
 * modified; see research/vendor/jpeg/README.md). jmemmgr.c is vendored
 * unchanged and routes every allocation through the hooks below.
 *
 * Strategy: bump allocator over a static 8-byte-aligned pool. libjpeg
 * pools live for one decompress cycle and are freed wholesale
 * (jpeg_finish_decompress -> free_pool -> our free hooks), so per-object
 * reclamation would buy nothing between cycles; jpeg_pool_reset() rewinds
 * the arena and jpeg_decode_mem() calls it before every decode. The peak
 * mark is the decoder's application-level peak memory (the project
 * metric), not RSS.
 *
 * jpeg_mem_available mirrors jmemnobs.c semantics adapted to the pool: the
 * free space (minus a 5% slop) is what remains. If a decode outgrows the
 * pool, jpeg_get_large/small return NULL and jmemmgr raises
 * JERR_OUT_OF_MEMORY; backing store (temp files) is refused with
 * JERR_NO_BACKING_STORE exactly as in jmemnobs.c - a bounded pool is the
 * point, spilling to storage would hide the footprint.
 *
 * Pool capacity: JPEG_POOL_BYTES at compile time (guest manifest sets
 * 262144 = 256 KiB; the host benchmark build passes 160 MiB for the 4K
 * progressive corpus). */
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jmemsys.h"

#ifndef JPEG_POOL_BYTES
#define JPEG_POOL_BYTES (256 * 1024)
#endif

static unsigned char pool[JPEG_POOL_BYTES] __attribute__((aligned(8)));
static size_t pool_used;
static size_t pool_peak;

void jpeg_pool_reset(void)
{
    pool_used = pool_peak = 0;
}

unsigned long jpeg_pool_peak(void)
{
    return (unsigned long) pool_peak;
}

unsigned long jpeg_pool_cap(void)
{
    return (unsigned long) JPEG_POOL_BYTES;
}

static void *pool_alloc(size_t request)
{
    size_t start = (pool_used + 7u) & ~(size_t) 7u;
    size_t end = start + request;
    if (request > JPEG_POOL_BYTES || end > JPEG_POOL_BYTES)
        return NULL;            /* -> jmemmgr out_of_memory path */
    pool_used = end;
    if (pool_used > pool_peak)
        pool_peak = pool_used;
    return pool + start;
}

GLOBAL(void *)
jpeg_get_small(j_common_ptr cinfo, size_t sizeofobject)
{
    (void) cinfo;
    return pool_alloc(sizeofobject);
}

GLOBAL(void)
jpeg_free_small(j_common_ptr cinfo, void *object, size_t sizeofobject)
{
    /* Arena: reclamation happens in jpeg_pool_reset(). */
    (void) cinfo; (void) object; (void) sizeofobject;
}

GLOBAL(void FAR *)
jpeg_get_large(j_common_ptr cinfo, size_t sizeofobject)
{
    (void) cinfo;
    return pool_alloc(sizeofobject);
}

GLOBAL(void)
jpeg_free_large(j_common_ptr cinfo, void FAR *object, size_t sizeofobject)
{
    (void) cinfo; (void) object; (void) sizeofobject;
}

GLOBAL(long)
jpeg_mem_available(j_common_ptr cinfo, long min_bytes_needed,
                   long max_bytes_needed, long already_allocated)
{
    /* Same shape as jmemnobs.c but bounded by the arena; the 5% slop is
     * the margin the jmemsys.h contract asks for. */
    long free_space = (long) JPEG_POOL_BYTES - (long) pool_used;
    (void) cinfo; (void) min_bytes_needed; (void) max_bytes_needed;
    (void) already_allocated;
    if (free_space < 0)
        free_space = 0;
    return free_space - free_space / 20;
}

GLOBAL(void)
jpeg_open_backing_store(j_common_ptr cinfo, backing_store_ptr info,
                        long total_bytes_needed)
{
    /* Same as jmemnobs.c: with a bounded arena this must never be called;
     * if it is, that is the diagnosable error. */
    (void) info; (void) total_bytes_needed;
    ERREXIT(cinfo, JERR_NO_BACKING_STORE);
}

GLOBAL(long)
jpeg_mem_init(j_common_ptr cinfo)
{
    (void) cinfo;
    return 0;                   /* max_memory_to_use = 0: pool governs */
}

GLOBAL(void)
jpeg_mem_term(j_common_ptr cinfo)
{
    (void) cinfo;
}
