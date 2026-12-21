#ifndef RESEARCH_TLSF_CASE_H
#define RESEARCH_TLSF_CASE_H
#include "vendor/tlsf/tlsf.h"

/* Research wrapper: one caller-owned, 8-byte-aligned pool, at most 16 MiB.
 * Single-threaded; raw upstream realloc and arbitrary memalign are not exposed. */
#define RESEARCH_TLSF_LIMIT (16U * 1024U * 1024U)
static inline tlsf_t research_tlsf_create(void *mem, size_t bytes)
{
    if (!mem || (__UINTPTR_TYPE__)mem % 8U || bytes > RESEARCH_TLSF_LIMIT ||
        bytes < tlsf_size() + tlsf_pool_overhead() + tlsf_block_size_min())
        return 0;
    return tlsf_create_with_pool(mem, bytes);
}

static inline void *research_tlsf_alloc(tlsf_t tlsf, size_t bytes)
{
    return bytes && bytes <= RESEARCH_TLSF_LIMIT ? tlsf_memalign(tlsf, 8, bytes) : 0;
}

int research_tlsf_check(void);
#endif
