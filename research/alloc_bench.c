/* Stage 1.2g: host-side (PC) allocator microbenchmarks with correctness checks.
 * This runs under the normal host libc (MinGW GCC on Windows) for research and
 * comparison purposes only. It is NOT a measurement of the physical iPhone 3G
 * and must never be reported as one -- see AGENTS.md / research/README.md.
 *
 * Allocators compared:
 *   malloc  - the host C library allocator (baseline)
 *   arena   - bump allocator over one pre-reserved buffer, bulk reset
 *   pool    - fixed-block-size free-list allocator (one pool per block size)
 *
 *   tlsf    - an 8-byte-aligned allocation from a bounded TLSF pool
 *
 * Correctness methodology: every allocated block is filled with a canary byte
 * pattern derived from its allocation index. Before any block is freed/reset,
 * every still-live block's pattern is re-verified. Any mismatch means two live
 * blocks overlapped in memory, which fails the run before any timing is trusted.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "tlsf_case.h"

static const size_t SIZES[] = {16, 64, 256, 1024, 4096};
static const int N_SIZES = (int)(sizeof(SIZES) / sizeof(SIZES[0]));
static const int N_BLOCKS = 2000;   /* live allocations per measured round */
static const int N_ROUNDS = 20;     /* repeated rounds for a stable timing */

static unsigned char canary_byte(int index) {
    /* Simple non-zero, non-constant byte so accidental zero-fill can't hide a bug. */
    return (unsigned char)(0x5A + (index & 0x7F));
}

static int fill_and_check(unsigned char *p, size_t n, int index, int write) {
    unsigned char c = canary_byte(index);
    if (write) {
        memset(p, c, n);
        return 1;
    }
    for (size_t i = 0; i < n; i++) {
        if (p[i] != c) return 0;
    }
    return 1;
}

/* ---- malloc/free ------------------------------------------------------- */
static int bench_malloc(size_t size, double *ns_per_op, int *correct) {
    void **blocks = malloc(sizeof(void *) * N_BLOCKS);
    if (!blocks) return 0;
    int ok = 1;
    clock_t t0 = clock();
    for (int r = 0; r < N_ROUNDS; r++) {
        int count = 0;
        for (; count < N_BLOCKS; ++count) {
            blocks[count] = malloc(size);
            if (!blocks[count]) { ok = 0; break; }
            fill_and_check(blocks[count], size, count, 1);
        }
        for (int i = 0; i < count && ok; i++) {
            if (!fill_and_check(blocks[i], size, i, 0)) ok = 0;
        }
        for (int i = 0; i < count; i++) free(blocks[i]);
        if (!ok) break;
    }
    clock_t t1 = clock();
    free(blocks);
    *correct = ok;
    double seconds = (double)(t1 - t0) / CLOCKS_PER_SEC;
    *ns_per_op = ok ? (seconds * 1e9) / ((double)N_ROUNDS * N_BLOCKS * 2.0) : -1.0;
    return 1;
}

/* ---- arena (bump allocator, bulk reset) --------------------------------- */
static int bench_arena(size_t size, double *ns_per_op, int *correct) {
    size_t cap = size * (size_t)N_BLOCKS + 64;
    unsigned char *arena = malloc(cap);
    void **ptrs = malloc(sizeof(void *) * N_BLOCKS);
    if (!arena || !ptrs) { free(arena); free(ptrs); return 0; }
    int ok = 1;
    clock_t t0 = clock();
    for (int r = 0; r < N_ROUNDS; r++) {
        size_t off = 0;
        for (int i = 0; i < N_BLOCKS; i++) {
            ptrs[i] = arena + off;
            off += size;
            fill_and_check((unsigned char *)ptrs[i], size, i, 1);
        }
        for (int i = 0; i < N_BLOCKS && ok; i++) {
            if (!fill_and_check((unsigned char *)ptrs[i], size, i, 0)) ok = 0;
        }
        /* bulk reset: no per-block free, arena is simply reused from offset 0 */
    }
    clock_t t1 = clock();
    free(arena);
    free(ptrs);
    *correct = ok;
    double seconds = (double)(t1 - t0) / CLOCKS_PER_SEC;
    *ns_per_op = ok ? (seconds * 1e9) / ((double)N_ROUNDS * N_BLOCKS * 2.0) : -1.0;
    return 1;
}

/* ---- fixed-size pool (free list over one pre-reserved buffer) ---------- */
static int bench_pool(size_t size, double *ns_per_op, int *correct) {
    size_t slot = size < sizeof(void *) ? sizeof(void *) : size;
    unsigned char *pool = malloc(slot * (size_t)N_BLOCKS);
    void **ptrs = malloc(sizeof(void *) * N_BLOCKS);
    if (!pool || !ptrs) { free(pool); free(ptrs); return 0; }
    int ok = 1;
    clock_t t0 = clock();
    for (int r = 0; r < N_ROUNDS; r++) {
        /* build the free list fresh each round so repeated rounds are comparable */
        void *free_list = NULL;
        for (int i = N_BLOCKS - 1; i >= 0; i--) {
            unsigned char *slot_ptr = pool + (size_t)i * slot;
            *(void **)slot_ptr = free_list;
            free_list = slot_ptr;
        }
        for (int i = 0; i < N_BLOCKS; i++) {
            void *p = free_list;
            free_list = *(void **)p;
            ptrs[i] = p;
            fill_and_check((unsigned char *)p, size, i, 1);
        }
        for (int i = 0; i < N_BLOCKS && ok; i++) {
            if (!fill_and_check((unsigned char *)ptrs[i], size, i, 0)) ok = 0;
        }
        for (int i = N_BLOCKS - 1; i >= 0; i--) {
            *(void **)ptrs[i] = free_list;
            free_list = ptrs[i];
        }
    }
    clock_t t1 = clock();
    free(pool);
    free(ptrs);
    *correct = ok;
    double seconds = (double)(t1 - t0) / CLOCKS_PER_SEC;
    *ns_per_op = ok ? (seconds * 1e9) / ((double)N_ROUNDS * N_BLOCKS * 2.0) : -1.0;
    return 1;
}

static int bench_tlsf(size_t size, double *ns_per_op, int *correct) {
    size_t cap = tlsf_size() + 4096U + (size + 64U) * N_BLOCKS;
    void *arena = malloc(cap);
    void **blocks = malloc(sizeof(*blocks) * N_BLOCKS);
    tlsf_t t = research_tlsf_create(arena, cap);
    if (!t || !blocks) { free(blocks); free(arena); return 0; }
    int ok = 1;
    clock_t t0 = clock();
    for (int r = 0; r < N_ROUNDS && ok; ++r) {
        int count = 0;
        for (; count < N_BLOCKS; ++count) {
            blocks[count] = research_tlsf_alloc(t, size);
            if (!blocks[count]) { ok = 0; break; }
            fill_and_check(blocks[count], size, count, 1);
        }
        for (int i = 0; i < count && ok; ++i)
            ok = fill_and_check(blocks[i], size, i, 0);
        for (int i = 0; i < count; ++i) tlsf_free(t, blocks[i]);
    }
    clock_t t1 = clock();
    ok = ok && !tlsf_check(t) && !tlsf_check_pool(tlsf_get_pool(t));
    tlsf_destroy(t);
    free(blocks);
    free(arena);
    *correct = ok;
    *ns_per_op = ok ? (double)(t1 - t0) * 1e9 / CLOCKS_PER_SEC / (N_ROUNDS * N_BLOCKS * 2.0) : -1.0;
    return 1;
}

int main(void) {
    int rc = research_tlsf_check();
    if (rc) { fprintf(stderr, "TLSF correctness check %d failed\n", rc); return 1; }
    printf("META,platform,pc_host_reference_only_not_iphone\n");
    printf("META,timer,clock()_CLOCKS_PER_SEC=%ld\n", (long)CLOCKS_PER_SEC);
    for (int s = 0; s < N_SIZES; s++) {
        size_t size = SIZES[s];
        double ns; int ok;
        if (!bench_malloc(size, &ns, &ok) || !ok) return 1;
        printf("BENCH,malloc,%zu,%d,%.2f,%d\n", size, N_BLOCKS * N_ROUNDS * 2, ns, ok);
        if (!bench_arena(size, &ns, &ok) || !ok) return 1;
        printf("BENCH,arena,%zu,%d,%.2f,%d\n", size, N_BLOCKS * N_ROUNDS * 2, ns, ok);
        if (!bench_pool(size, &ns, &ok) || !ok) return 1;
        printf("BENCH,pool,%zu,%d,%.2f,%d\n", size, N_BLOCKS * N_ROUNDS * 2, ns, ok);
        if (!bench_tlsf(size, &ns, &ok) || !ok) return 1;
        printf("BENCH,tlsf,%zu,%d,%.2f,%d\n", size, N_BLOCKS * N_ROUNDS * 2, ns, ok);
    }
    return 0;
}
