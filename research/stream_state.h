#pragma once
/* Stage 1.2i-4: project-owned streaming layer over the vendored LZ4 1.10.0
 * API (research/vendor/lz4, sources unchanged -- see research/vendor/lz4/
 * README.md). The measured problem this layer fixes: every
 * LZ4_compress_fast_extState() call clears the 16.4 KiB hash table before
 * compressing, so a feed of independent 512-byte blocks paid ~104.7 guest
 * code hooks/byte against ~9.1 for one whole-buffer call
 * (out/research/stream_guest.json, stage 1.2g-8 baseline). This layer clears
 * the table once (LZ4_initStream) and then feeds consecutive portions
 * through LZ4_compress_fast_continue(): the source stays contiguous in
 * memory, so the vendored contract "the previous 64 KB of source data is
 * assumed to remain present, unmodified, at same address" (lz4.h Note 2)
 * holds, and every block keeps the dictionary history of everything fed
 * before it. The compression ratio therefore MOVES toward the whole-buffer
 * ratio compared with independent per-block compression -- that is the
 * feature, and native/tests_stream.py pins the new ratios against the
 * whole-buffer reference instead of assuming the old independent numbers.
 *
 * Storage contract: LZ4_stream_t is 16416 bytes on ARMv6 (32-bit pointers).
 * The consumer declares its stream_lz4_t instances in STATIC storage (.bss)
 * -- never on the stack: the diagnostic stack window is 64 KiB and a 16 KiB
 * frame would dominate every small thread. The layer itself holds no
 * storage and performs no allocation (the project manifest defines
 * LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION=1, so the vendored code
 * has no allocator left anyway).
 *
 * Error contract: stream_lz4_begin() returns 1 on success, 0 on failure.
 * stream_lz4_block() returns the compressed size (> 0) or 0 on failure.
 * After a block failure the vendored stream state is undefined (lz4.h
 * Note 5) and must be re-initialized with stream_lz4_begin() before any
 * further use. The decoder side returns the decoded size (> 0), 0 for a
 * legitimately empty block, the negative vendored error code, or -100 on
 * layer misuse.
 *
 * Frame contract: each block stream_lz4_block() produces must be decoded
 * separately and in feed order (lz4.h Note 1); stream_lz4d_block() decodes
 * one block given its exact decompressed size, and every decode destination
 * must start exactly where the previous decode ended -- the vendored
 * _continue decoder requires the previously decoded bytes to remain present
 * contiguous before the destination. A ring-buffer destination would need
 * LZ4_decoderRingBufferSize() sizing and its own history handling, which
 * this layer does not abstract. */

#include <stddef.h>
#include "vendor/lz4/lz4.h"

typedef struct stream_lz4 {
    LZ4_stream_t lz4;   /* 16416 B; static storage only, never on a stack */
    unsigned in_bytes;  /* source bytes fed so far */
    unsigned out_bytes; /* compressed bytes produced so far */
    unsigned blocks;    /* blocks produced so far */
} stream_lz4_t;

typedef struct stream_lz4d {
    LZ4_streamDecode_t lz4d; /* 32 B */
    unsigned out_bytes;      /* decoded bytes produced so far */
    unsigned blocks;         /* blocks decoded so far */
} stream_lz4d_t;

int stream_lz4_begin(stream_lz4_t *s);
int stream_lz4_block(stream_lz4_t *s, char *dst, unsigned dst_cap,
                     const char *src, unsigned src_size);
int stream_lz4_end(stream_lz4_t *s);

int stream_lz4d_begin(stream_lz4d_t *s);
int stream_lz4d_block(stream_lz4d_t *s, char *dst, unsigned dst_expect,
                      const char *src, unsigned src_size);
int stream_lz4d_end(stream_lz4d_t *s);
