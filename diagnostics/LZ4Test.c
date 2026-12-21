#include "legacy.h"
#include "../research/vendor/lz4/lz4.h"

/* Stage 1.2g-7: on-device LZ4 block-compression correctness plus probe
 * entry points for the Unicorn instruction meter (native/tests_lz4.py).
 * Static buffers only: LZ4_FREESTANDING=1 and
 * LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION=1 come from the project
 * manifest (diagnostics/projects.json), so lz4.c needs no libc. All sizes
 * stay under LZ4_MAX_INPUT_SIZE and within the static capacity; algorithm
 * code is vendored unchanged (research/vendor/lz4/README.md). */

#define INPUT_CAP 16384U
#define PATTERNS 4U

static unsigned char in_buf[INPUT_CAP];
static unsigned char comp_buf[LZ4_COMPRESSBOUND(INPUT_CAP)];
static unsigned char out_buf[INPUT_CAP];
/* The compressor state lives in static storage instead of the stack: 16 KiB
 * of stack frame would dominate every small diagnostic thread, and the
 * Unicorn meter attributes stack traffic only near the frame top. */
static _Alignas(8) char stream_state[sizeof(LZ4_stream_t)];

static unsigned rng_state;

static void lcg_fill(unsigned pattern, unsigned n)
{
    n = n > INPUT_CAP ? INPUT_CAP : n;
    switch (pattern) {
    case 0: /* pseudo-random, incompressible */
        for (unsigned i = 0; i < n; i++) {
            rng_state = rng_state * 1664525U + 1013904223U;
            in_buf[i] = (unsigned char)(rng_state >> 24);
        }
        break;
    case 1: /* repeating ramp, compressible */
        for (unsigned i = 0; i < n; i++)
            in_buf[i] = (unsigned char)(i & 15U);
        break;
    case 2: /* zeros, best case */
        for (unsigned i = 0; i < n; i++)
            in_buf[i] = 0;
        break;
    default: /* mixed: every 16th byte pseudo-random, rest constant */
        for (unsigned i = 0; i < n; i++) {
            rng_state = rng_state * 1664525U + 1013904223U;
            in_buf[i] = (unsigned char)(i & 15U ? 0x5A : rng_state >> 24);
        }
        break;
    }
}

/* ---- meter probes: one call each, return value in r0 -------------------- */

unsigned _lz4_bound(unsigned n)
{
    return (unsigned)LZ4_compressBound((int)(n > INPUT_CAP ? INPUT_CAP : n));
}

unsigned _lz4_prepare(unsigned pattern, unsigned n)
{
    lcg_fill(pattern, n);
    return n;
}

int _lz4_compress(unsigned n)
{
    if (n > INPUT_CAP) return -100;
    return LZ4_compress_fast_extState(stream_state, (const char *)in_buf, (char *)comp_buf,
                                      (int)n, (int)LZ4_COMPRESSBOUND(INPUT_CAP), 1);
}

int _lz4_decompress(unsigned csize, unsigned n)
{
    if (csize > sizeof comp_buf || n > INPUT_CAP) return -100;
    int d = LZ4_decompress_safe((const char *)comp_buf, (char *)out_buf,
                                (int)csize, (int)n);
    if (d != (int)n) return d < 0 ? d : -101;
    for (unsigned i = 0; i < n; i++)
        if (out_buf[i] != in_buf[i]) return -102;
    return 0;
}

unsigned _lz4_checksum(unsigned n)
{
    unsigned sum = 0;
    n = n > INPUT_CAP ? INPUT_CAP : n;
    for (unsigned i = 0; i < n; i++)
        sum = sum * 31U + out_buf[i];
    return sum;
}

int _lz4_clobber(unsigned csize, unsigned offset)
{
    if (!csize || offset >= csize || csize > sizeof comp_buf) return 1;
    comp_buf[offset] ^= 0xFF;
    return 0;
}

int _lz4_tight(unsigned n)
{
    /* Destination capacity equal to the input: incompressible input cannot
     * fit (compressed size grows past n), so the compressor must refuse. */
    if (n > INPUT_CAP || n < 2) return -100;
    return LZ4_compress_fast_extState(stream_state, (const char *)in_buf, (char *)comp_buf,
                                      (int)n, (int)n, 1);
}

/* ---- PASS/FAIL gate ------------------------------------------------------ */

static int round_trip(unsigned pattern, unsigned n)
{
    _lz4_prepare(pattern, n);
    int csize = _lz4_compress(n);
    if (csize <= 0) return 1;
    if (_lz4_decompress((unsigned)csize, n) != 0) return 2;
    return 0;
}

int diagnose(void)
{
    static const unsigned sizes[] = {1, 16, 17, 256, 1024, 4096, 16384};
    rng_state = 0x12345678U;
    if (LZ4_VERSION_MAJOR != 1 || LZ4_VERSION_MINOR != 10) return 30;
    for (unsigned p = 0; p < PATTERNS; p++)
        for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
            int bad = round_trip(p, sizes[s]);
            if (bad) return (int)(p * 16 + s * 2 + bad);
        }
    /* A corrupt stream must never silently reproduce the input. */
    _lz4_prepare(1, 1024);
    int csize = _lz4_compress(1024);
    if (csize <= 0) return 31;
    if (_lz4_clobber((unsigned)csize, (unsigned)csize / 2)) return 32;
    if (_lz4_decompress((unsigned)csize, 1024) == 0) return 33;
    /* Undersized destination must be refused, not overflowed: random input
     * expands slightly, so capacity == input cannot hold the stream. */
    _lz4_prepare(0, 4096);
    if (_lz4_compress(4096) <= 0) return 34;
    if (_lz4_tight(4096) != 0) return 35;
    /* Bound sanity across the manifest sizes. */
    for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        unsigned b = _lz4_bound(sizes[s]);
        if (b < sizes[s] + sizes[s] / 255U + 16U) return 36;
    }
    return 0;
}
