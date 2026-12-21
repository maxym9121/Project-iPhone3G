/* Stage 1.2g-6: host-side allocator fragmentation study with exact pool
 * accounting (the hosted build exposes tlsf_walk_pool, which the freestanding
 * device build hides -- the guest side probes only the largest allocatable
 * size, see diagnostics/AllocProbeTest.c). This is a PC reference result only;
 * it is NOT a measurement of the physical iPhone 3G.
 *
 * Three allocators run identical deterministic operation streams:
 *   tlsf  - bounded TLSF pool via research/tlsf_case.h, 8-byte aligned
 *   arena - bump allocator, bulk reset only (a free op drops it from the
 *           live set but the bytes stay unreclaimable until reset)
 *   pool  - fixed-slot free list, slot sized to the pattern's request
 *
 * Patterns: mixed_random (sizes 16..512, alloc/free interleave),
 * alternate_holes (128x256, free every second), scatter (256x64, free three
 * quarters in mixed order). Every live block is canary-filled with its slot
 * byte and re-verified before numbers are printed; tlsf_check and
 * tlsf_check_pool gate the TLSF rows.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tlsf_case.h"

#define CAPACITY (64U * 1024U)
#define LIVE_MAX 512
#define RANDOM_OPS 600
#define RANDOM_LIVE 200
#define HOLES 128
#define SCATTER 256

/* ---- deterministic stream ---------------------------------------------- */
static unsigned rng_state;

static void rng_seed(unsigned seed) { rng_state = seed; }

static unsigned rng(void)
{
    rng_state = rng_state * 1664525U + 1013904223U;
    return rng_state >> 8;
}

static unsigned char canary_byte(unsigned i) { return (unsigned char)(0x5A + (i & 0x7F)); }

/* ---- live-set bookkeeping ------------------------------------------------ */
static void *live_ptr[LIVE_MAX];
static unsigned live_size[LIVE_MAX];
static unsigned char live_fill[LIVE_MAX];
static unsigned live_n, requested, allocs, frees, refused;

static void state_reset(void)
{
    memset(live_ptr, 0, sizeof live_ptr);
    memset(live_size, 0, sizeof live_size);
    memset(live_fill, 0, sizeof live_fill);
    live_n = requested = allocs = frees = refused = 0;
}

static void insert_live(void *p, unsigned bytes)
{
    live_ptr[live_n] = p;
    live_size[live_n] = bytes;
    live_fill[live_n] = canary_byte(live_n);
    memset(p, live_fill[live_n], bytes);
    live_n++;
    requested += bytes;
    allocs++;
}

static unsigned tlsf_ok_flag = 1;

/* ---- TLSF ---------------------------------------------------------------- */
static unsigned char tlsf_mem[CAPACITY + 8192];
static tlsf_t g_tlsf;

static unsigned tlsf_walk_free, tlsf_walk_largest, tlsf_walk_blocks, tlsf_walk_used;

static void walker(void *ptr, size_t size, int used, void *user)
{
    (void)ptr; (void)user;
    if (used) { tlsf_walk_used += (unsigned)size; return; }
    tlsf_walk_free += (unsigned)size;
    if ((unsigned)size > tlsf_walk_largest) tlsf_walk_largest = (unsigned)size;
    tlsf_walk_blocks++;
}

/* Measurement apparatus: consume every free run outside the pattern so the
 * reported free statistics describe the pattern's own holes, not pool slack.
 * Fillers are canary-filled and verified like live blocks, but they are not
 * counted as requested payload; their block bytes are excluded from the
 * internal-overhead column. */
#define FILL_MAX 64
static void *fill_ptr[FILL_MAX];
static unsigned fill_size[FILL_MAX], fill_n, fill_sum_blocks;


static void tlsf_setup(unsigned hint)
{
    (void)hint;
    memset(tlsf_mem, 0, sizeof tlsf_mem);
    g_tlsf = research_tlsf_create(tlsf_mem, sizeof tlsf_mem);
    if (!g_tlsf) { fprintf(stderr, "tlsf_create failed\n"); exit(1); }
    tlsf_ok_flag = 1;
    fill_n = fill_sum_blocks = 0;
}

static void *tlsf_acquire(unsigned bytes)
{
    if (!bytes) { refused++; return 0; }
    void *p = research_tlsf_alloc(g_tlsf, bytes);
    if (!p) refused++;
    return p;
}

static void tlsf_release(void *p) { tlsf_free(g_tlsf, p); }

static void tlsf_fill(void)
{
    while (fill_n < FILL_MAX) {
        tlsf_walk_free = tlsf_walk_largest = tlsf_walk_blocks = tlsf_walk_used = 0;
        tlsf_walk_pool(tlsf_get_pool(g_tlsf), walker, 0);
        unsigned m = tlsf_walk_largest;
        void *p = 0;
        while (m >= 16 && !(p = research_tlsf_alloc(g_tlsf, m))) m -= 8;
        if (!p) break;
        fill_ptr[fill_n] = p;
        fill_size[fill_n] = m;
        memset(p, (unsigned char)(0xB0 + fill_n), m);
        fill_n++;
        fill_sum_blocks += m + (unsigned)tlsf_alloc_overhead();
    }
}

static void no_fill(void) {}

/* ---- arena ---------------------------------------------------------------- */
static unsigned char arena_mem[CAPACITY];
static size_t arena_off;

static void arena_setup(unsigned hint)
{
    (void)hint;
    arena_off = 0;
}

static void *arena_acquire(unsigned bytes)
{
    if (!bytes || bytes > CAPACITY - arena_off) { refused++; return 0; }
    void *p = arena_mem + arena_off;
    arena_off += bytes;
    return p;
}

static void arena_release(void *p) { (void)p; /* bytes stay until reset */ }

/* ---- pool ------------------------------------------------------------------ */
static unsigned char slots_mem[CAPACITY];
static size_t slot;
static void *pool_head;
static unsigned pool_free_n;

static void pool_setup(unsigned hint)
{
    slot = hint ? hint : sizeof(void *);
    pool_free_n = (unsigned)(CAPACITY / slot);
    pool_head = 0;
    for (unsigned i = pool_free_n; i--;) {
        void *p = slots_mem + (size_t)i * slot;
        *(void **)p = pool_head;
        pool_head = p;
    }
}

static void *pool_acquire(unsigned bytes)
{
    if (!bytes || bytes > slot) { refused++; return 0; }
    void *p = pool_head;
    if (!p) { refused++; return 0; }
    pool_head = *(void **)p;
    pool_free_n--;
    return p;
}

static void pool_release(void *p)
{
    *(void **)p = pool_head;
    pool_head = p;
    pool_free_n++;
}

/* ---- allocator table -------------------------------------------------------- */
typedef struct {
    const char *name;
    void (*setup)(unsigned hint);
    void *(*acquire)(unsigned bytes);
    void (*release)(void *p);
    void (*fill)(void);
} alloc_vt;

static alloc_vt VTS[3] = {
    { "tlsf", tlsf_setup, tlsf_acquire, tlsf_release, tlsf_fill },
    { "arena", arena_setup, arena_acquire, arena_release, no_fill },
    { "pool", pool_setup, pool_acquire, pool_release, no_fill },
};

static void do_release(alloc_vt *vt, unsigned i)
{
    if (!live_ptr[i]) return;
    vt->release(live_ptr[i]);
    requested -= live_size[i];
    live_ptr[i] = live_ptr[live_n - 1];
    live_size[i] = live_size[live_n - 1];
    live_fill[i] = live_fill[live_n - 1];
    live_n--;
    frees++;
}

static void release_ptr(alloc_vt *vt, void *p)
{
    for (unsigned i = 0; i < live_n; i++)
        if (live_ptr[i] == p) { do_release(vt, i); return; }
}

/* ---- measurement ------------------------------------------------------------- */
static unsigned canary_ok(void)
{
    for (unsigned i = 0; i < live_n; i++) {
        unsigned char *p = live_ptr[i];
        for (unsigned j = 0; j < live_size[i]; j++)
            if (p[j] != live_fill[i]) return 0;
    }
    for (unsigned i = 0; i < fill_n; i++) {
        unsigned char *p = fill_ptr[i];
        for (unsigned j = 0; j < fill_size[i]; j++)
            if (p[j] != (unsigned char)(0xB0 + i)) return 0;
    }
    return 1;
}

static void measure(alloc_vt *vt, const char *pattern)
{
    unsigned ok = canary_ok();
    unsigned free_bytes, largest, blocks, internal;
    if (!strcmp(vt->name, "tlsf")) {
        tlsf_walk_free = tlsf_walk_largest = tlsf_walk_blocks = tlsf_walk_used = 0;
        tlsf_walk_pool(tlsf_get_pool(g_tlsf), walker, 0);
        tlsf_ok_flag = !tlsf_check(g_tlsf) && !tlsf_check_pool(tlsf_get_pool(g_tlsf));
        free_bytes = tlsf_walk_free;
        largest = tlsf_walk_largest;
        blocks = tlsf_walk_blocks;
        unsigned used = tlsf_walk_used > fill_sum_blocks ? tlsf_walk_used - fill_sum_blocks : 0;
        internal = used > requested ? used - requested : 0;
    } else if (!strcmp(vt->name, "arena")) {
        /* An arena never frees: report zero free bytes and charge the
         * dead-but-unreclaimable bytes to internal overhead. */
        free_bytes = 0;
        largest = 0;
        blocks = 0;
        internal = arena_off > (size_t)requested ? (unsigned)(arena_off - requested) : 0;
    } else {
        free_bytes = pool_free_n * (unsigned)slot;
        largest = pool_free_n ? (unsigned)slot : 0;
        blocks = pool_free_n;
        unsigned used = (unsigned)(live_n * slot);
        internal = used > requested ? used - requested : 0;
    }
    printf("BENCH,%s,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d\n",
           vt->name, pattern, allocs, frees, refused, live_n, requested,
           free_bytes, largest, blocks, internal, ok && tlsf_ok_flag, tlsf_ok_flag);
}

/* ---- patterns ----------------------------------------------------------------- */
static void pattern_mixed(alloc_vt *vt)
{
    vt->setup(2048);
    state_reset();
    rng_seed(0x12345678U);
    for (unsigned op = 0; op < RANDOM_OPS; op++) {
        unsigned r = rng();
        if (live_n < RANDOM_LIVE && r % 3) {
            unsigned bytes = 16 + (((r >> 3) % 497U) & ~7U);
            void *p = vt->acquire(bytes);
            if (p) insert_live(p, bytes);
        } else if (live_n) {
            do_release(vt, rng() % live_n);
        }
    }
    measure(vt, "mixed_random");
}

static void pattern_holes(alloc_vt *vt)
{
    vt->setup(256);
    state_reset();
    rng_seed(0xABCDEF01U);
    for (unsigned i = 0; i < HOLES; i++) {
        void *p = vt->acquire(256);
        if (p) insert_live(p, 256);
    }
    vt->fill(); /* pack the pool slack so only pattern holes stay free */
    /* Collect the even-index pointers before releasing: do_release compacts
     * the live array, so indices would shift under an in-place walk. */
    static void *marks[HOLES / 2];
    unsigned marks_n = 0;
    for (unsigned i = 0; i < live_n && marks_n < HOLES / 2; i += 2)
        marks[marks_n++] = live_ptr[i];
    for (unsigned i = 0; i < marks_n; i++)
        release_ptr(vt, marks[i]);
    measure(vt, "alternate_holes");
}

static void pattern_scatter(alloc_vt *vt)
{
    vt->setup(64);
    state_reset();
    rng_seed(0x55AA55AAU);
    for (unsigned i = 0; i < SCATTER; i++) {
        void *p = vt->acquire(64);
        if (p) insert_live(p, 64);
    }
    vt->fill(); /* pack the pool slack so only pattern holes stay free */
    while (live_n > SCATTER / 4)
        do_release(vt, rng() % live_n);
    measure(vt, "scatter");
}

int main(void)
{
    printf("META,platform,pc_host_reference_only_not_iphone\n");
    printf("META,capacity,%u\n", (unsigned)CAPACITY);
    printf("META,stream,deterministic_lcg_per_pattern\n");
    printf("META,fill,packed_before_frees_in_holes_and_scatter_mixed_measured_raw\n");
    for (unsigned v = 0; v < 3; v++) {
        pattern_mixed(&VTS[v]);
        pattern_holes(&VTS[v]);
        pattern_scatter(&VTS[v]);
    }
    return 0;
}
