/* Stage 1.2g-7: host-side (PC) LZ4 microbenchmarks with correctness gates.
 * PC reference only -- NOT a measurement of the physical iPhone 3G.
 * The ARMv6 side is diagnostics/LZ4Test.c measured by native/tests_lz4.py.
 *
 * Corpus (deterministic, byte-identical on every run):
 *   text   - synthetic lowercase words with a repeating vocabulary
 *   random - LCG bytes (incompressible)
 *   zeros  - all zero (best case)
 *   mixed  - alternating 256-byte random and repeated runs
 * Ratios are pinned as regression fixtures in research/tests_research.py;
 * wall-clock ns/byte are informational (PC timer, includes cache effects).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lz4.h"
#include "lz4hc.h"

#define MAX_INPUT (64U * 1024U)
#define ROUNDS 8

static unsigned rng_state;

static unsigned rng(void)
{
    rng_state = rng_state * 1664525U + 1013904223U;
    return rng_state >> 8;
}

static const char *VOCAB[] = {
    "the", "iphone", "arm1176", "core", "runs", "at", "412", "mhz", "with",
    "a", "vfp", "pipeline", "memory", "bandwidth", "about", "400", "megabytes",
    "framebuffer", "pixels", "screen", "kernel", "cache", "loads", "data",
};
#define VOCAB_N (int)(sizeof VOCAB / sizeof VOCAB[0])

static void make_corpus(const char *kind, unsigned char *p, unsigned n)
{
    if (!strcmp(kind, "zeros")) {
        memset(p, 0, n);
    } else if (!strcmp(kind, "random")) {
        for (unsigned i = 0; i < n; i++) p[i] = (unsigned char)rng();
    } else if (!strcmp(kind, "text")) {
        unsigned word_idx = 0, word_pos = 0;
        for (unsigned i = 0; i < n; i++) {
            const char *word = VOCAB[word_idx];
            char c = word[word_pos];
            word_pos++;
            if (!word[word_pos]) { /* word ended: separator, pick next */
                word_idx = (word_idx + 1 + rng() % 3) % (unsigned)VOCAB_N;
                word_pos = 0;
                c = ' ';
            }
            p[i] = (unsigned char)c;
        }
    } else { /* mixed: 256-byte runs, three of four random, one repeated */
        unsigned run = 0;
        for (unsigned i = 0; i < n; i++) {
            if (i % 256 == 0) run = rng();
            p[i] = (run % 4) ? (unsigned char)rng() : (unsigned char)(run >> 8);
        }
    }
}

#ifdef _WIN32
#include <windows.h>
static double now_ns(void)
{
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e9 / (double)f.QuadPart;
}
#else
static double now_ns(void)
{
    return (double)clock() * 1e9 / CLOCKS_PER_SEC;
}
#endif

static void bench(const char *kind, unsigned size, int hc_level)
{
    static unsigned char src[MAX_INPUT], comp[MAX_INPUT + 4096], out[MAX_INPUT];
    static char src_sink;
    (void)src_sink;
    rng_state = 0xC0FFEE42U;
    make_corpus(kind, src, size);
    int bound = LZ4_compressBound((int)size);
    if (bound <= 0 || (unsigned)bound > sizeof comp) { fprintf(stderr, "bound\n"); exit(1); }
    int rounds = ROUNDS * (size < 1024 ? 16 : 1);
    int csize = 0, dsize = 0;
    double t0, t1, t2, t3;
    if (hc_level) {
        LZ4_streamHC_t *z = LZ4_createStreamHC();
        if (!z) { fprintf(stderr, "hc state\n"); exit(1); }
        LZ4_resetStreamHC(z, hc_level);
        t0 = now_ns();
        for (int r = 0; r < rounds; r++)
            csize = LZ4_compress_HC((const char *)src, (char *)comp, (int)size, bound, hc_level);
        t1 = now_ns();
        t2 = now_ns();
        for (int r = 0; r < rounds; r++)
            dsize = LZ4_decompress_safe((const char *)comp, (char *)out, csize, (int)size);
        t3 = now_ns();
        LZ4_freeStreamHC(z);
    } else {
        t0 = now_ns();
        for (int r = 0; r < rounds; r++)
            csize = LZ4_compress_default((const char *)src, (char *)comp, (int)size, bound);
        t1 = now_ns();
        t2 = now_ns();
        for (int r = 0; r < rounds; r++)
            dsize = LZ4_decompress_safe((const char *)comp, (char *)out, csize, (int)size);
        t3 = now_ns();
    }
    int ok = csize > 0 && dsize == (int)size && memcmp(src, out, size) == 0;
    double cns = ok ? (t1 - t0) / ((double)rounds * size) : -1.0;
    double dns = ok ? (t3 - t2) / ((double)rounds * size) : -1.0;
    printf("BENCH,%s,%u,%d,%d,%d,%.1f,%.1f,%d\n", kind, size, hc_level,
           csize, (csize * 1000) / (size ? size : 1), cns, dns, ok);
}

int main(void)
{
    printf("META,platform,pc_host_reference_only_not_iphone\n");
    printf("META,timer,win32_qpc\n");
    printf("META,state_bytes,LZ4_stream_t=%zu_LZ4_streamHC_t=%zu\n",
           sizeof(LZ4_stream_t), sizeof(LZ4_streamHC_t));
    static const unsigned sizes[] = {16, 64, 256, 1024, 4096, 16384, 65536};
    for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++)
        for (unsigned k = 0; k < 4; k++)
            bench(k == 0 ? "text" : k == 1 ? "random" : k == 2 ? "zeros" : "mixed",
                  sizes[s], 0);
    for (int lvl = 1; lvl <= 9; lvl += lvl == 1 ? 3 : 4) { /* 1, 4, 9 */
        bench("text", 4096, lvl);
        bench("text", 65536, lvl);
        bench("random", 65536, lvl);
    }
    return 0;
}
