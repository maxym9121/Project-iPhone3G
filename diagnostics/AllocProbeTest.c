#include "legacy.h"
#include "../research/tlsf_case.h"

/* Stage 1.2g-6: ARMv6 allocator counters and in-guest fragmentation probes.
 * The Unicorn meter (native/guest_metrics.py) drives the exported probe_*
 * functions one call at a time over the audited A32 image and counts guest
 * instructions; diagnose() runs the same scenarios with canaries and TLSF
 * invariant checks as the PASS/FAIL gate for the physical device. Static
 * buffers only, no malloc: the diagnostics do not allocate yet. */

#define TLSF_POOL (16U * 1024U)
#define TLSF_SLACK 8192U /* covers tlsf_size() for 32- and 64-bit builds */
#define ARENA_CAP (4U * 1024U)
#define POOL_SLOT 32U
#define POOL_SLOTS 128U

static _Alignas(8) unsigned char tlsf_mem[TLSF_POOL + TLSF_SLACK];
static unsigned char arena_mem[ARENA_CAP];
static _Alignas(4) unsigned char slots_mem[POOL_SLOT * POOL_SLOTS];
static tlsf_t g_tlsf;
static unsigned g_arena_off;
static void *g_free_list;

unsigned probe_limit_lo(unsigned which)
{
    if (which == 0) return (unsigned)tlsf_mem;
    if (which == 1) return (unsigned)arena_mem;
    if (which == 2) return (unsigned)slots_mem;
    return 0;
}

unsigned probe_limit_hi(unsigned which)
{
    if (which == 0) return (unsigned)tlsf_mem + sizeof tlsf_mem;
    if (which == 1) return (unsigned)arena_mem + sizeof arena_mem;
    if (which == 2) return (unsigned)slots_mem + sizeof slots_mem;
    return 0;
}

void probe_tlsf_reset(void)
{
    g_tlsf = research_tlsf_create(tlsf_mem, sizeof tlsf_mem);
}

void *probe_tlsf_alloc(unsigned n)
{
    return g_tlsf ? research_tlsf_alloc(g_tlsf, n) : 0;
}

int probe_tlsf_free(void *p)
{
    if (!g_tlsf || !p) return 1;
    tlsf_free(g_tlsf, p);
    return 0;
}

/* Largest size allocatable right now, by binary search. tlsf splits bigger
 * blocks, so success is monotone in n; each probe allocates and frees, which
 * leaves the pool layout unchanged. The vendored TLSF hides tlsf_walk_pool
 * behind __STDC_HOSTED__ (see research/vendor/tlsf/README.md), so a
 * freestanding guest can only observe fragmentation externally; the exact
 * per-block accounting lives in the hosted PC study (research/frag_bench.c).
 * Size granularity 8 matches the research_tlsf_alloc alignment. */
unsigned probe_tlsf_max(unsigned want)
{
    if (!g_tlsf) return 0;
    unsigned lo = 0, hi = (want & ~7U) >> 3;
    if (hi > (TLSF_POOL >> 3)) hi = TLSF_POOL >> 3;
    while (lo < hi) {
        unsigned mid = (lo + hi + 1) >> 1;
        void *p = research_tlsf_alloc(g_tlsf, mid << 3);
        if (p) { tlsf_free(g_tlsf, p); lo = mid; }
        else hi = mid - 1;
    }
    return lo << 3;
}

void probe_arena_reset(void)
{
    g_arena_off = 0;
}

void *probe_arena_alloc(unsigned n)
{
    if (n > ARENA_CAP - g_arena_off) return 0;
    void *p = arena_mem + g_arena_off;
    g_arena_off += n;
    return p;
}

void probe_pool_reset(void)
{
    g_free_list = 0;
    for (unsigned i = POOL_SLOTS; i--;) {
        void *p = slots_mem + i * POOL_SLOT;
        *(void **)p = g_free_list;
        g_free_list = p;
    }
}

void *probe_pool_alloc(void)
{
    void *p = g_free_list;
    if (p) g_free_list = *(void **)p;
    return p;
}

int probe_pool_free(void *p)
{
    unsigned v = (unsigned)p, lo = (unsigned)slots_mem, hi = lo + sizeof slots_mem;
    if (!p || v < lo || v >= hi || (v - lo) % POOL_SLOT) return 1;
    *(void **)p = g_free_list;
    g_free_list = p;
    return 0;
}

static int fill_check(unsigned char *p, unsigned n, unsigned char c)
{
    for (unsigned i = 0; i < n; i++) p[i] = c;
    for (unsigned i = 0; i < n; i++)
        if (p[i] != c) return 1;
    return 0;
}

static void *live[32];
static void *tail[8];

int diagnose(void)
{
    probe_tlsf_reset();
    if (!g_tlsf) return 1;
    /* TLSF: 32 live blocks with rotating sizes, canary-filled and re-verified. */
    for (unsigned i = 0; i < 32; i++) {
        live[i] = probe_tlsf_alloc(16 + (i % 8) * 32);
        if (!live[i] || (unsigned)live[i] & 7U) return 2;
        if (fill_check(live[i], 16 + (i % 8) * 32, (unsigned char)(0x41 + i))) return 3;
    }
    /* Consume every free run outside the pattern, so the fragmentation probe
     * below depends only on the pattern's own holes, not on pool slack. */
    unsigned tails = 0;
    for (;;) {
        unsigned m = probe_tlsf_max(16384);
        if (m < 16 || tails >= 8) break;
        tail[tails] = probe_tlsf_alloc(m);
        if (!tail[tails]) break;
        if (fill_check(tail[tails], m, (unsigned char)(0xB0 + tails))) return 14;
        tails++;
    }
    if (probe_tlsf_max(512) >= 16) return 15; /* pattern region is packed */
    /* Free every second block: holes stay separated by live neighbours, so
     * nothing larger than one hole can be served. This is the fragmentation
     * half of the measurement. */
    for (unsigned i = 0; i < 32; i += 2)
        if (probe_tlsf_free(live[i])) return 4;
    for (unsigned i = 0; i < 32; i += 2)
        if (fill_check(live[i + 1], 16 + ((i + 1) % 8) * 32, (unsigned char)(0x41 + i + 1))) return 5;
    if (probe_tlsf_max(512) > 256) return 6;   /* largest hole <= 256 bytes */
    if (probe_tlsf_max(512) < 128) return 7;   /* a hole still serves >= 128 */
    /* Free the rest: coalescing must return one large run. */
    for (unsigned i = 1; i < 32; i += 2)
        if (probe_tlsf_free(live[i])) return 8;
    if (probe_tlsf_max(4096) < 4096) return 9;
    void *big = probe_tlsf_alloc(4096);
    if (!big) return 10;
    if (fill_check(big, 4096, 0xC7)) return 11;
    if (probe_tlsf_free(big)) return 12;
    while (tails)
        if (probe_tlsf_free(tail[--tails])) return 16;
    if (probe_tlsf_max(16384) < 8192) return 17; /* whole pool coalesced */
    if (tlsf_check(g_tlsf) || tlsf_check_pool(tlsf_get_pool(g_tlsf))) return 13;
    /* Arena: bump layout must not overlap and reset must rewind. */
    probe_arena_reset();
    for (unsigned i = 0; i < 8; i++) {
        unsigned char *p = probe_arena_alloc(512);
        if (p != arena_mem + i * 512U) return 14;
        if (fill_check(p, 512, (unsigned char)(0x80 + i))) return 15;
    }
    if (probe_arena_alloc(1) != 0) return 16;
    probe_arena_reset();
    if (probe_arena_alloc(4) != arena_mem) return 17;
    /* Pool: distinct in-range slots, exhaustion, LIFO reuse, alien pointers
     * rejected. A free-list pool does not detect double frees by design;
     * overlap is covered by the canary fills instead. */
    probe_pool_reset();
    static void *pool_live[POOL_SLOTS];
    unsigned lo = (unsigned)slots_mem, hi = lo + sizeof slots_mem;
    for (unsigned i = 0; i < POOL_SLOTS; i++) {
        void *p = probe_pool_alloc();
        unsigned v = (unsigned)p;
        if (!p || v % 4U || v < lo || v >= hi || (v - lo) % POOL_SLOT) return 18;
        for (unsigned j = 0; j < i; j++)
            if (pool_live[j] == p) return 19;
        if (fill_check(p, POOL_SLOT, (unsigned char)(0x20 + i))) return 20;
        pool_live[i] = p;
    }
    if (probe_pool_alloc() != 0) return 21;
    for (unsigned i = 0; i < POOL_SLOTS; i++)
        if (probe_pool_free(pool_live[i])) return 22;
    if (probe_pool_alloc() != pool_live[POOL_SLOTS - 1]) return 23;
    if (probe_pool_free(arena_mem) == 0) return 24;
    if (probe_pool_free(tlsf_mem) == 0) return 25;
    return 0;
}
