/* Stage 1.2i-4: streaming layer implementation (see stream_state.h for the
 * storage, error and frame contracts). Freestanding: only vendored LZ4
 * calls, no libc. Until diagnostics/projects.json lists this file as a
 * StreamTest source, consumers may include this translation unit directly;
 * the integration swap (manifest entry instead of the include) needs no
 * code change because the layer holds no storage and exports no globals. */
#include "stream_state.h"

_Static_assert(sizeof(LZ4_stream_t) == LZ4_STREAM_MINSIZE,
               "LZ4_stream_t static allocation size drifted");
_Static_assert(sizeof(stream_lz4d_t) >= sizeof(LZ4_streamDecode_t),
               "decoder state smaller than the vendored context");

int stream_lz4_begin(stream_lz4_t *s)
{
    if (!s) return 0;
    if (LZ4_initStream(&s->lz4, sizeof s->lz4) != &s->lz4) return 0;
    s->in_bytes = s->out_bytes = s->blocks = 0;
    return 1;
}

int stream_lz4_block(stream_lz4_t *s, char *dst, unsigned dst_cap,
                     const char *src, unsigned src_size)
{
    if (!s || !dst || !src || !src_size || src_size > LZ4_MAX_INPUT_SIZE) return 0;
    int n = LZ4_compress_fast_continue(&s->lz4, src, dst, (int)src_size,
                                       (int)dst_cap, 1);
    if (n <= 0) return 0; /* state invalid: stream_lz4_begin() before reuse */
    s->in_bytes += src_size;
    s->out_bytes += (unsigned)n;
    s->blocks++;
    return n;
}

int stream_lz4_end(stream_lz4_t *s)
{
    if (!s) return -1;
    return 0; /* totals in in_bytes/out_bytes/blocks */
}

int stream_lz4d_begin(stream_lz4d_t *s)
{
    if (!s) return 0;
    if (LZ4_setStreamDecode(&s->lz4d, NULL, 0) != 1) return 0;
    s->out_bytes = s->blocks = 0;
    return 1;
}

int stream_lz4d_block(stream_lz4d_t *s, char *dst, unsigned dst_expect,
                      const char *src, unsigned src_size)
{
    if (!s || !dst || !src || !src_size || !dst_expect) return -100;
    int d = LZ4_decompress_safe_continue(&s->lz4d, src, dst, (int)src_size,
                                         (int)dst_expect);
    if (d <= 0) return d; /* negative vendored error, or a 1-byte empty block */
    s->out_bytes += (unsigned)d;
    s->blocks++;
    return d;
}

int stream_lz4d_end(stream_lz4d_t *s)
{
    if (!s) return -1;
    return 0;
}
