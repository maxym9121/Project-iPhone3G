#include "legacy.h"
#define LZ4_STATIC_LINKING_ONLY
#include "../research/vendor/lz4/lz4.h"
#include "../research/stream_state.h"

/* Stage 1.2g-8: on-device streaming processing checks plus probe entry
 * points for the Unicorn meter (native/tests_stream.py). The same logical
 * input is processed whole and in fixed chunks; correctness requires the
 * chunked results to equal the whole-buffer ones. Peak memory on device is
 * the static buffer set below -- bounded regardless of the logical size,
 * which is the point of streaming.
 * Stage 1.2i-4: streaming LZ4 feed through the persistent state of
 * research/stream_state (one LZ4_initStream, then LZ4_compress_fast_continue
 * per block): no per-block table clear, dictionary history retained. The
 * old 1.2g-8 feed (independent LZ4_compress_fast_extState per block) is
 * kept for the before/after comparison in native/tests_stream.py. */

#define INPUT_BYTES 16384U
#define MAX_CHUNK 4096U
#define LZ4_BLOCK 512U
#define BLOCKS (INPUT_BYTES / LZ4_BLOCK)
/* Streaming feed manifest: input length divisible by every entry. */
static const unsigned stream_feeds[] = {512U, 1024U, 4096U};
#define STREAM_FEEDS (unsigned)(sizeof stream_feeds / sizeof stream_feeds[0])
#define STREAM_BLOCKS_MAX BLOCKS /* the finest feed, 512 */
/* Flat per-feed compressed area. The widest total over the manifest is the
 * finest feed (32 x bound(512)); the asserts pin that for every entry. */
#define STREAM_FINEST 512U
#define FEED_COMP_CAP (STREAM_BLOCKS_MAX * LZ4_COMPRESSBOUND(STREAM_FINEST))
_Static_assert((INPUT_BYTES / 1024U) * LZ4_COMPRESSBOUND(1024U) <= FEED_COMP_CAP,
               "feed area must hold the 1024-byte feed");
_Static_assert((INPUT_BYTES / 4096U) * LZ4_COMPRESSBOUND(4096U) <= FEED_COMP_CAP,
               "feed area must hold the 4096-byte feed");

static unsigned char in_buf[INPUT_BYTES];
static unsigned char out_buf[INPUT_BYTES];
static unsigned char comp_buf[LZ4_COMPRESSBOUND(INPUT_BYTES)];
static unsigned char block_comp[BLOCKS][LZ4_COMPRESSBOUND(LZ4_BLOCK)];
static unsigned char window[MAX_CHUNK];
static unsigned char block_out[LZ4_BLOCK];
static unsigned block_sizes[BLOCKS];
static _Alignas(8) char stream_state[sizeof(LZ4_stream_t)];
static unsigned crc_table[256];
/* Stage 1.2i-4 feed storage: one compressed area reused per feed, the last
 * feed's layout, and the two static compressor states. Static storage only:
 * stream_lz4_t is 16416 B and must never live in the 64 KiB stack window. */
static unsigned char feed_comp[FEED_COMP_CAP];
static unsigned feed_sizes[STREAM_BLOCKS_MAX];
static unsigned feed_blocks, feed_chunk, feed_is_stream;
static unsigned char feed_scratch[MAX_CHUNK];
static _Alignas(8) stream_lz4_t stream_lz4_feed;
static _Alignas(8) stream_lz4d_t stream_lz4d_feed;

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

/* ---- Stage 1.2i-4 probes: persistent-state stream vs independent blocks --- */

static unsigned feed_setup(unsigned chunk, unsigned is_stream)
{
    if (!chunk || chunk > MAX_CHUNK || INPUT_BYTES % chunk) return 0;
    unsigned blocks = INPUT_BYTES / chunk;
    if (blocks > STREAM_BLOCKS_MAX) return 0;
    feed_chunk = chunk;
    feed_blocks = blocks;
    feed_is_stream = is_stream;
    return blocks;
}

/* Before-picture (1.2g-8): independent LZ4_compress_fast_extState per block
 * -- the state table is cleared before every block. Records the block sizes
 * for _stream_lz4_verify_at and the before/after metering. */
static unsigned independent(unsigned chunk, int fast)
{
    if (!feed_setup(chunk, 0)) return 0;
    if (fast && !LZ4_initStream(stream_state, sizeof stream_state)) return 0;
    unsigned total = 0;
    for (unsigned b = 0; b < feed_blocks; b++) {
        const char *src = (const char *)in_buf + b * chunk;
        int cap = (int)LZ4_COMPRESSBOUND(chunk);
        char *dst = (char *)feed_comp + (size_t)b * cap;
        int cc;
        if (fast)
            cc = LZ4_compress_fast_extState_fastReset(stream_state, src, dst, chunk, cap, 1);
        else
            cc = LZ4_compress_fast_extState(stream_state, src, dst, chunk, cap, 1);
        if (cc <= 0) return 0;
        feed_sizes[b] = (unsigned)cc;
        total += (unsigned)cc;
    }
    return total;
}

unsigned _stream_lz4_blocks_at(unsigned chunk) { return independent(chunk, 0); }
unsigned _stream_lz4_fast(unsigned chunk) { return independent(chunk, 1); }

unsigned _stream_lz4_verify_at(void)
{
    if (!feed_chunk || feed_is_stream) return 1;
    unsigned chunk = feed_chunk;
    for (unsigned b = 0; b < feed_blocks; b++) {
        int d = LZ4_decompress_safe((const char *)feed_comp + (size_t)b * LZ4_COMPRESSBOUND(chunk),
                                    (char *)feed_scratch, (int)feed_sizes[b], (int)chunk);
        if (d != (int)chunk) return 2;
        for (unsigned i = 0; i < chunk; i++)
            if (feed_scratch[i] != in_buf[b * chunk + i]) return 3;
    }
    return 0;
}

/* After-picture (1.2i-4): one persistent state, consecutive portions of the
 * contiguous input. The source stays at the same address across blocks, so
 * the vendored lz4.h Note 2 contract holds and no table clear happens. */
unsigned _stream_lz4_stream(unsigned chunk)
{
    if (!feed_setup(chunk, 1)) return 0;
    if (!stream_lz4_begin(&stream_lz4_feed)) return 0;
    unsigned total = 0;
    for (unsigned b = 0; b < feed_blocks; b++) {
        int cc = stream_lz4_block(&stream_lz4_feed,
                                  (char *)feed_comp + (size_t)b * LZ4_COMPRESSBOUND(chunk),
                                  LZ4_COMPRESSBOUND(chunk),
                                  (const char *)in_buf + b * chunk, chunk);
        if (cc <= 0) return 0;
        feed_sizes[b] = (unsigned)cc;
        total += (unsigned)cc;
    }
    if (stream_lz4_end(&stream_lz4_feed)) return 0;
    return total;
}

unsigned _stream_lz4_verify_stream(unsigned total)
{
    if (!feed_chunk || !feed_is_stream || !total) return 1;
    unsigned chunk = feed_chunk;
    if (!stream_lz4d_begin(&stream_lz4d_feed)) return 1;
    for (unsigned b = 0; b < feed_blocks; b++) {
        int d = stream_lz4d_block(&stream_lz4d_feed, (char *)out_buf + b * chunk, chunk,
                                  (const char *)feed_comp + (size_t)b * LZ4_COMPRESSBOUND(chunk),
                                  feed_sizes[b]);
        if (d != (int)chunk) return 2;
    }
    if (stream_lz4d_end(&stream_lz4d_feed)) return 3;
    for (unsigned i = 0; i < INPUT_BYTES; i++)
        if (out_buf[i] != in_buf[i]) return 4;
    /* Streamed digest must equal the whole-input digest, like the CRC gates. */
    if (crc32_update(0, out_buf, INPUT_BYTES) != crc32_update(0, in_buf, INPUT_BYTES))
        return 5;
    return 0;
}

/* Tight capacity: re-feed the last stream with the per-block destination
 * capacity exactly equal to the previously produced block size. The feed is
 * deterministic, so every block must reproduce its size byte-for-byte. */
unsigned _stream_lz4_tight(void)
{
    if (!feed_chunk || !feed_is_stream) return 0;
    unsigned chunk = feed_chunk;
    if (!stream_lz4_begin(&stream_lz4_feed)) return 0;
    unsigned total = 0;
    for (unsigned b = 0; b < feed_blocks; b++) {
        int cc = stream_lz4_block(&stream_lz4_feed,
                                  (char *)feed_comp + (size_t)b * LZ4_COMPRESSBOUND(chunk),
                                  feed_sizes[b],
                                  (const char *)in_buf + b * chunk, chunk);
        if (cc <= 0 || (unsigned)cc != feed_sizes[b]) return 0;
        total += (unsigned)cc;
    }
    if (stream_lz4_end(&stream_lz4_feed)) return 0;
    return total;
}

/* A corrupted stream must never silently reproduce the input: flip one byte
 * inside the second block of the last feed, decode the whole stream, and
 * accept only a vendor error or a different byte image. Restores the byte. */
unsigned _stream_lz4_corrupt(void)
{
    if (!feed_chunk || !feed_is_stream || feed_blocks < 2) return 1;
    unsigned chunk = feed_chunk;
    unsigned char *slot = feed_comp + LZ4_COMPRESSBOUND(chunk);
    unsigned pos = feed_sizes[1] / 2;
    if (!pos) return 1;
    unsigned char orig = slot[pos];
    slot[pos] = (unsigned char)(orig ^ 0xFF);
    unsigned ok_all = 1;
    if (!stream_lz4d_begin(&stream_lz4d_feed)) ok_all = 0;
    for (unsigned b = 0; b < feed_blocks && ok_all; b++) {
        int d = stream_lz4d_block(&stream_lz4d_feed, (char *)out_buf + b * chunk, chunk,
                                  (const char *)feed_comp + (size_t)b * LZ4_COMPRESSBOUND(chunk),
                                  feed_sizes[b]);
        if (d != (int)chunk) ok_all = 0;
    }
    unsigned false_match = 0;
    if (ok_all) {
        false_match = 1;
        for (unsigned i = 0; i < INPUT_BYTES; i++)
            if (out_buf[i] != in_buf[i]) { false_match = 0; break; }
    }
    slot[pos] = orig;
    return false_match; /* 0 = corruption detected or output differs; 1 = bad */
}

/* Application-level peak: the sum of every live static buffer of this
 * diagnostic (whole mode, both feeds and the stream states included).
 * Compile-time value, no heap anywhere. */
unsigned _stream_peak_buffers(void)
{
    return (unsigned)(sizeof in_buf + sizeof out_buf + sizeof comp_buf
                      + sizeof block_comp + sizeof window + sizeof block_out
                      + sizeof block_sizes + sizeof stream_state + sizeof feed_comp
                      + sizeof feed_sizes + sizeof feed_scratch + sizeof crc_table
                      + sizeof stream_feeds + sizeof stream_lz4_feed
                      + sizeof stream_lz4d_feed);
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
    /* Stage 1.2i-4: persistent-state stream over the same input. Correctness
     * closes in the binary: per-feed round trip, streamed digest equal to the
     * whole-input digest, tight per-block capacity, ratio never worse than
     * independent blocks, corruption never a false match. */
    for (unsigned f = 0; f < STREAM_FEEDS; f++) {
        unsigned chunk = stream_feeds[f];
        unsigned stotal = _stream_lz4_stream(chunk);
        if (!stotal) return 8;
        if (_stream_lz4_verify_stream(stotal)) return 9;
        if (stotal < csize) return 10; /* must not beat whole-buffer on this fixture */
        unsigned tight = _stream_lz4_tight();
        if (!tight || tight != stotal || _stream_lz4_verify_stream(tight)) return 11;
        if (f == 0) {
            unsigned indep = _stream_lz4_blocks_at(chunk);
            if (!indep || _stream_lz4_verify_at()) return 12;
            if (stotal > indep) return 13; /* dictionary continuity is the feature */
        }
    }
    if (_stream_lz4_corrupt()) return 14;
    for (unsigned f = 0; f < STREAM_FEEDS; f++)
        if (!_stream_lz4_fast(stream_feeds[f]) || _stream_lz4_verify_at()) return 16;
    if (!_stream_peak_buffers()) return 15;
    return 0;
}
