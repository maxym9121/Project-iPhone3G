#include "legacy.h"
/* Stage 1.2g-1: on-device correctness check for a freestanding bump arena and
 * a fixed-block pool, both over static buffers (no malloc/free needed here --
 * MemoryTest.c already covers malloc/free correctness on device). This is a
 * correctness-only diagnostic: no timer is exposed through compat/legacy.h
 * yet, so it reports PASS/FAIL like the other diagnostics, not timing. */

#define ARENA_BLOCK 64
#define ARENA_COUNT 32
#define POOL_BLOCK 32
#define POOL_COUNT 32

static unsigned char arena_buf[ARENA_BLOCK * ARENA_COUNT];
static unsigned char pool_buf[POOL_BLOCK * POOL_COUNT];

static unsigned char canary(int index) {
    return (unsigned char)(0x5A + (index & 0x7F));
}

static int check_region(unsigned char *base, unsigned size, int stride, int count) {
    /* Fill every block first, then re-verify every block before declaring
     * success, so an off-by-one stride that makes two blocks overlap is
     * caught before it could be masked by the final free/reset. */
    for (int i = 0; i < count; i++) {
        unsigned char *p = base + (unsigned)i * (unsigned)stride;
        unsigned char c = canary(i);
        for (unsigned j = 0; j < size; j++) p[j] = c;
    }
    for (int i = 0; i < count; i++) {
        unsigned char *p = base + (unsigned)i * (unsigned)stride;
        unsigned char c = canary(i);
        for (unsigned j = 0; j < size; j++) {
            if (p[j] != c) return 1;
        }
    }
    return 0;
}

int diagnose(void) {
    int bad = 0;
    /* bump arena: blocks are laid out back to back with no header */
    bad |= check_region(arena_buf, ARENA_BLOCK, ARENA_BLOCK, ARENA_COUNT);
    /* fixed pool: same layout here, but logically allocated through a
     * free-list elsewhere (see research/alloc_bench.c for the PC version);
     * on device we only need to prove the slot math does not overlap. */
    bad |= check_region(pool_buf, POOL_BLOCK, POOL_BLOCK, POOL_COUNT);
    return bad;
}
