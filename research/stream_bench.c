/* Stage 1.2g-8: host-side (PC) streaming-versus-whole-buffer study with
 * application-level peak memory accounting. PC reference only -- NOT a
 * measurement of the physical iPhone 3G.
 *
 * Workloads over the same deterministic 1 MiB logical input:
 *   crc32 - table-driven IEEE CRC-32, naturally resumable: the streamed pass
 *           must reproduce the whole-buffer digest exactly (gated).
 *   lz4   - LZ4_compress_default + LZ4_decompress_safe round trip. Streamed
 *           mode compresses independent chunks, so matches cannot cross
 *           chunk boundaries and the ratio degrades -- measured, not assumed.
 *   lz4_stream - Stage 1.2i-4 "stream%u" modes: the persistent-state feed of
 *           research/stream_state (one LZ4_initStream, then
 *           LZ4_compress_fast_continue per chunk over the contiguous input).
 *           The dictionary continuity recovers most of the ratio the
 *           independent-chunk modes lose, at PC-reference cost only; the
 *           guest-side counterpart lives in native/tests_stream.py. A
 *           separate workload name keeps the pinned 1.2g-8 lz4 mode set
 *           (research/tests_research.py) untouched.
 *
 * Peak memory is application-level: the sum of live buffer bytes each mode
 * keeps (whole: input + compressed + output; chunked: input window +
 * compressed block area + decode buffer + the per-block size table; stream
 * modes add the contiguous decode window and the static compressor and
 * decoder states). CRC table and scalars are constants, reported once in
 * META.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lz4.h"
#include "stream_state.c"

#ifdef _WIN32
#include <windows.h>
#endif

#define TOTAL (1024U * 1024U)
static const unsigned CHUNK_SIZES[] = {64, 256, 4096, 65536};
#define CHUNKS_COUNT (unsigned)(sizeof CHUNK_SIZES / sizeof CHUNK_SIZES[0])
#define ROUNDS 4

static unsigned rng_state;

static void make_input(unsigned char *p, unsigned n)
{
    /* text-like: 15 of 16 bytes repeat a 32-byte ramp, one in 16 is random */
    for (unsigned i = 0; i < n; i++) {
        rng_state = rng_state * 1664525U + 1013904223U;
        p[i] = (unsigned char)(i & 15U ? (i & 31U) : rng_state >> 24);
    }
}

/* ---- CRC-32 (IEEE), table driven and resumable ------------------------- */
static unsigned crc_table[256];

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

static double now_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e9 / (double)f.QuadPart;
#else
    return (double)clock() * 1e9 / CLOCKS_PER_SEC;
#endif
}

int main(void)
{
    static unsigned char input[TOTAL];
    static unsigned char whole_comp[LZ4_COMPRESSBOUND(TOTAL)];
    static unsigned char whole_out[TOTAL];
    static unsigned char probe[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    printf("META,platform,pc_host_reference_only_not_iphone\n");
    printf("META,total_bytes,%u\n", (unsigned)TOTAL);
    printf("META,timer,win32_qpc\n");
    printf("META,peak_memory,application_level_live_buffers_not_rss\n");
    printf("META,const_bytes,crc_table=%u\n", (unsigned)sizeof crc_table);

    /* IEEE CRC-32 check value over the ASCII digits, after table init. */
    crc_init();
    if (crc32_update(0, probe, 9) != 0xCBF43926U) {
        fprintf(stderr, "crc self test failed\n");
        return 1;
    }

    rng_state = 0x53EED123U;
    make_input(input, TOTAL);
    unsigned whole_sum = crc32_update(0, input, TOTAL);

    /* ---- crc32: whole vs streamed -------------------------------------- */
    double t0 = now_ns();
    unsigned sum = 0;
    for (int r = 0; r < ROUNDS; r++) sum = crc32_update(0, input, TOTAL);
    double t1 = now_ns();
    int ok = sum == whole_sum;
    printf("BENCH,crc32,whole,%u,0,0,%d,%.1f\n",
           (unsigned)TOTAL + (unsigned)sizeof whole_out, ok,
           (t1 - t0) / ((double)ROUNDS * TOTAL));
    if (!ok) { fprintf(stderr, "crc whole mismatch\n"); return 1; }
    for (unsigned c = 0; c < CHUNKS_COUNT; c++) {
        unsigned chunk = CHUNK_SIZES[c];
        unsigned char *window = (unsigned char *)malloc(chunk);
        if (!window) { fprintf(stderr, "alloc\n"); return 1; }
        double tb0 = now_ns();
        unsigned rolling = 0;
        for (int r = 0; r < ROUNDS; r++) {
            rolling = 0;
            for (unsigned off = 0; off < TOTAL; off += chunk) {
                unsigned len = chunk < TOTAL - off ? chunk : TOTAL - off;
                memcpy(window, input + off, len);
                rolling = crc32_update(rolling, window, len);
            }
        }
        double tb1 = now_ns();
        ok = rolling == whole_sum;
        printf("BENCH,crc32,chunk%u,%u,0,0,%d,%.1f\n", chunk, chunk, ok,
               (tb1 - tb0) / ((double)ROUNDS * TOTAL));
        free(window);
        if (!ok) { fprintf(stderr, "crc chunked mismatch %u\n", chunk); return 1; }
    }

    /* ---- lz4: whole vs streamed ---------------------------------------- */
    int whole_csize = LZ4_compress_default((const char *)input, (char *)whole_comp,
                                           (int)TOTAL, (int)LZ4_COMPRESSBOUND(TOTAL));
    if (whole_csize <= 0) { fprintf(stderr, "whole compress\n"); return 1; }
    if (LZ4_decompress_safe((const char *)whole_comp, (char *)whole_out, whole_csize,
                            (int)TOTAL) != (int)TOTAL
        || memcmp(input, whole_out, TOTAL)) {
        fprintf(stderr, "whole round trip\n");
        return 1;
    }
    double t2 = now_ns();
    for (int r = 0; r < ROUNDS; r++) {
        int c = LZ4_compress_default((const char *)input, (char *)whole_comp,
                                     (int)TOTAL, (int)LZ4_COMPRESSBOUND(TOTAL));
        if (c != whole_csize) { fprintf(stderr, "unstable\n"); return 1; }
    }
    double t3 = now_ns();
    printf("BENCH,lz4,whole,%u,%d,%d,%d,%.1f\n",
           (unsigned)TOTAL + (unsigned)sizeof whole_comp + (unsigned)sizeof whole_out,
           whole_csize, whole_csize * 1000 / TOTAL, 1,
           (t3 - t2) / ((double)ROUNDS * TOTAL));
    for (unsigned c = 0; c < CHUNKS_COUNT; c++) {
        unsigned chunk = CHUNK_SIZES[c];
        unsigned blocks = (TOTAL + chunk - 1) / chunk;
        unsigned comp_cap = LZ4_COMPRESSBOUND(chunk);
        unsigned char *cbuf = (unsigned char *)malloc((size_t)comp_cap * blocks);
        unsigned char *sizes = (unsigned char *)malloc(sizeof(unsigned) * (size_t)blocks);
        unsigned char *win = (unsigned char *)malloc(chunk);
        unsigned char *dec = (unsigned char *)malloc(chunk);
        if (!cbuf || !sizes || !win || !dec) { fprintf(stderr, "alloc\n"); return 1; }
        double ts0 = now_ns();
        unsigned total_c = 0;
        for (int r = 0; r < ROUNDS; r++) {
            total_c = 0;
            for (unsigned b = 0; b < blocks; b++) {
                unsigned off = b * chunk;
                unsigned len = chunk < TOTAL - off ? chunk : TOTAL - off;
                memcpy(win, input + off, len);
                int cc = LZ4_compress_default((const char *)win, (char *)cbuf + (size_t)b * comp_cap,
                                              (int)len, (int)comp_cap);
                if (cc <= 0) { fprintf(stderr, "chunked compress %u\n", chunk); return 1; }
                ((unsigned *)sizes)[b] = (unsigned)cc;
                total_c += (unsigned)cc;
            }
        }
        double ts1 = now_ns();
        for (unsigned b = 0; b < blocks; b++) {
            unsigned off = b * chunk;
            unsigned len = chunk < TOTAL - off ? chunk : TOTAL - off;
            int d = LZ4_decompress_safe((const char *)cbuf + (size_t)b * comp_cap,
                                        (char *)dec, (int)((unsigned *)sizes)[b], (int)len);
            if (d != (int)len || memcmp(dec, input + off, len)) {
                fprintf(stderr, "chunked round trip %u\n", chunk);
                return 1;
            }
        }
        double ts2 = now_ns();
        /* peak = input window + decode buffer + one compressed block + the
         * per-block size table this harness keeps for its post-verification.
         * A real feed would flush each block downstream and keep only one
         * block at a time, so this is an upper bound for the streamed mode. */
        unsigned peak = chunk + chunk + comp_cap + (unsigned)sizeof(unsigned) * blocks;
        printf("BENCH,lz4,chunk%u,%u,%u,%d,%d,%.1f\n", chunk, peak, total_c,
               total_c * 1000 / TOTAL, 1,
               (ts1 - ts0) / ((double)ROUNDS * TOTAL));
        (void)ts2;
        free(cbuf);
        free(sizes);
        free(win);
        free(dec);
    }

    /* ---- lz4: persistent-state streaming feed (Stage 1.2i-4) ------------ */
    static stream_lz4_t feed;   /* 16416 B: static, never on the stack */
    static stream_lz4d_t feedd; /* 32 B */
    for (unsigned c = 0; c < CHUNKS_COUNT; c++) {
        unsigned chunk = CHUNK_SIZES[c];
        unsigned blocks = (TOTAL + chunk - 1) / chunk;
        unsigned comp_cap = LZ4_COMPRESSBOUND(chunk);
        unsigned char *cbuf = (unsigned char *)malloc((size_t)comp_cap * blocks);
        unsigned char *sizes = (unsigned char *)malloc(sizeof(unsigned) * (size_t)blocks);
        /* The feed compresses consecutive portions of the contiguous input:
         * the vendored Note 2 contract needs the previous source bytes to
         * stay put at the same address, so a per-block scratch copy would
         * corrupt the history (exactly the failure the guest layer comment
         * warns about). */
        unsigned char *out = (unsigned char *)malloc(TOTAL);
        if (!cbuf || !sizes || !out) { fprintf(stderr, "alloc\n"); return 1; }
        double ts0 = now_ns();
        unsigned total_c = 0;
        for (int r = 0; r < ROUNDS; r++) {
            total_c = 0;
            if (!stream_lz4_begin(&feed)) { fprintf(stderr, "feed begin\n"); return 1; }
            for (unsigned b = 0; b < blocks; b++) {
                unsigned off = b * chunk;
                unsigned len = chunk < TOTAL - off ? chunk : TOTAL - off;
                int cc = stream_lz4_block(&feed, (char *)cbuf + (size_t)b * comp_cap,
                                          comp_cap, (const char *)input + off, len);
                if (cc <= 0) { fprintf(stderr, "feed compress %u\n", chunk); return 1; }
                ((unsigned *)sizes)[b] = (unsigned)cc;
                total_c += (unsigned)cc;
            }
            if (stream_lz4_end(&feed)) { fprintf(stderr, "feed end\n"); return 1; }
        }
        double ts1 = now_ns();
        if (!stream_lz4d_begin(&feedd)) { fprintf(stderr, "feed decode begin\n"); return 1; }
        for (unsigned b = 0; b < blocks; b++) {
            unsigned off = b * chunk;
            unsigned len = chunk < TOTAL - off ? chunk : TOTAL - off;
            int d = stream_lz4d_block(&feedd, (char *)out + off, len,
                                      (const char *)cbuf + (size_t)b * comp_cap,
                                      ((unsigned *)sizes)[b]);
            if (d != (int)len || memcmp(out + off, input + off, len)) {
                fprintf(stderr, "feed round trip %u\n", chunk);
                return 1;
            }
        }
        if (stream_lz4d_end(&feedd)) { fprintf(stderr, "feed decode end\n"); return 1; }
        /* Upper-bound accounting like the independent-chunk mode (a real feed
         * would flush each block downstream instead of keeping cbuf), plus
         * the contiguous decode window and the static compressor/decoder
         * states the feed keeps alive. */
        unsigned peak = chunk + TOTAL + comp_cap + (unsigned)sizeof(unsigned) * blocks
                        + (unsigned)sizeof feed + (unsigned)sizeof feedd;
        printf("BENCH,lz4_stream,stream%u,%u,%u,%d,%d,%.1f\n", chunk, peak, total_c,
               total_c * 1000 / TOTAL, 1,
               (ts1 - ts0) / ((double)ROUNDS * TOTAL));
        free(cbuf);
        free(sizes);
        free(out);
    }
    return 0;
}
