#include "legacy.h"
#include "../research/vendor/lz4/lz4.h"

/* Stage 1.2g-8: on-device streaming processing checks plus probe entry
 * points for the Unicorn meter (native/tests_stream.py). The same logical
 * input is processed whole and in fixed chunks; correctness requires the
 * chunked results to equal the whole-buffer ones. Peak memory on device is
 * the static buffer set below -- bounded regardless of the logical size,
 * which is the point of streaming. */

#define INPUT_BYTES 16384U
#define MAX_CHUNK 4096U
#define LZ4_BLOCK 512U
#define BLOCKS (INPUT_BYTES / LZ4_BLOCK)

static unsigned char in_buf[INPUT_BYTES];
static unsigned char out_buf[INPUT_BYTES];
static unsigned char comp_buf[LZ4_COMPRESSBOUND(INPUT_BYTES)];
static unsigned char block_comp[BLOCKS][LZ4_COMPRESSBOUND(LZ4_BLOCK)];
static unsigned char window[MAX_CHUNK];
static unsigned char block_out[LZ4_BLOCK];
static unsigned block_sizes[BLOCKS];
static _Alignas(8) char stream_state[sizeof(LZ4_stream_t)];
static unsigned crc_table[256];

static unsigned rng_state;

static void make_input(void)
{
    /* text-like: 15 of 16 bytes repeat a 32-byte ramp, one in 16 random */
    for (unsigned i = 0; i < INPUT_BYTES; i++) {
        rng_state = rng_state * 1664525U + 1013904223U;
        in_buf[i] = (unsigned char)(i & 15U ? (i & 31U) : rng_state >> 24);
    }
}

static void crc_init(void)
{
    for (unsigned u = 0; u < 256; u++) {
        unsigned c = u;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
        crc_table[u] = c;
    }
}

static unsigned crc32_update(unsigned crc, const unsigned char *p, unsigned n)
{
    crc ^= 0xFFFFFFFFU;
    for (unsigned i = 0; i < n; i++)
        crc = crc_table[(crc ^ p[i]) & 0xFFU] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFU;
}

/* ---- meter probes: one call each, result in r0 --------------------------- */

unsigned _stream_prepare(void)
{
    make_input();
    crc_init();
    return INPUT_BYTES;
}

unsigned _stream_crc_whole(void)
{
    return crc32_update(0, in_buf, INPUT_BYTES);
}

unsigned _stream_crc_chunk(unsigned chunk)
{
    if (!chunk || chunk > MAX_CHUNK) return 0;
    unsigned rolling = 0;
    for (unsigned off = 0; off < INPUT_BYTES; off += chunk) {
        unsigned len = chunk < INPUT_BYTES - off ? chunk : INPUT_BYTES - off;
        for (unsigned i = 0; i < len; i++)
            window[i] = in_buf[off + i];
        rolling = crc32_update(rolling, window, len);
    }
    return rolling;
}

unsigned _stream_lz4_whole(void)
{
    return (unsigned)LZ4_compress_fast_extState(stream_state, (const char *)in_buf,
                                                (char *)comp_buf, (int)INPUT_BYTES,
                                                (int)LZ4_COMPRESSBOUND(INPUT_BYTES), 1);
}

unsigned _stream_lz4_verify_whole(unsigned csize)
{
    if (!csize || csize > LZ4_COMPRESSBOUND(INPUT_BYTES)) return 1;
    int d = LZ4_decompress_safe((const char *)comp_buf, (char *)out_buf,
                                (int)csize, (int)INPUT_BYTES);
    if (d != (int)INPUT_BYTES) return 2;
    for (unsigned i = 0; i < INPUT_BYTES; i++)
        if (out_buf[i] != in_buf[i]) return 3;
    return 0;
}

unsigned _stream_lz4_blocks(void)
{
    unsigned total = 0;
    for (unsigned b = 0; b < BLOCKS; b++) {
        int cc = LZ4_compress_fast_extState(stream_state,
                                            (const char *)in_buf + b * LZ4_BLOCK,
                                            (char *)block_comp[b], (int)LZ4_BLOCK,
                                            (int)LZ4_COMPRESSBOUND(LZ4_BLOCK), 1);
        if (cc <= 0) return 0;
        block_sizes[b] = (unsigned)cc;
        total += (unsigned)cc;
    }
    return total;
}

unsigned _stream_lz4_verify_blocks(void)
{
    for (unsigned b = 0; b < BLOCKS; b++) {
        int d = LZ4_decompress_safe((const char *)block_comp[b], (char *)block_out,
                                    (int)block_sizes[b], (int)LZ4_BLOCK);
        if (d != (int)LZ4_BLOCK) return 2;
        for (unsigned i = 0; i < LZ4_BLOCK; i++)
            if (block_out[i] != in_buf[b * LZ4_BLOCK + i]) return 3;
    }
    return 0;
}

unsigned _stream_blocks_total(void)
{
    unsigned total = 0;
    for (unsigned b = 0; b < BLOCKS; b++)
        total += block_sizes[b];
    return total;
}

/* ---- PASS/FAIL gate ------------------------------------------------------ */

int diagnose(void)
{
    if (_stream_prepare() != INPUT_BYTES) return 1;
    unsigned whole = _stream_crc_whole();
    static const unsigned chunks[] = {64, 256, 1024, 4096};
    for (unsigned c = 0; c < sizeof chunks / sizeof chunks[0]; c++)
        if (_stream_crc_chunk(chunks[c]) != whole) return 2;
    unsigned csize = _stream_lz4_whole();
    if (!csize) return 3;
    if (_stream_lz4_verify_whole(csize)) return 4;
    unsigned total = _stream_lz4_blocks();
    if (!total) return 5;
    if (_stream_lz4_verify_blocks()) return 6;
    if (_stream_blocks_total() != total) return 7;
    return 0;
}
