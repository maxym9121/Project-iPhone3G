#include "tlsf_case.h"

enum { SLOT_COUNT = 24, CAPACITY = 32 * 1024, LARGE = 24 * 1024 };
/* Volatile only where checking that an allocated block is actually writable. */
static int check_edges(volatile unsigned char *p)
{
    p[0] = 0x31;
    p[LARGE - 1] = 0x93;
    return p[0] == 0x31 && p[LARGE - 1] == 0x93;
}
static _Alignas(8) unsigned char memory[CAPACITY];

static unsigned char pattern(unsigned slot, unsigned offset)
{
    return (unsigned char)(17U + 11U * slot + 7U * offset);
}

int research_tlsf_check(void)
{
    unsigned char *p[SLOT_COUNT];
    unsigned lengths[SLOT_COUNT];
    if (research_tlsf_create(0, CAPACITY) || research_tlsf_create(memory, 0) ||
        research_tlsf_create(memory + 1, CAPACITY - 1) ||
        research_tlsf_create(memory, RESEARCH_TLSF_LIMIT + 1U)) return 1;
    tlsf_t t = research_tlsf_create(memory, CAPACITY);
    if (!t || research_tlsf_alloc(t, 0) || research_tlsf_alloc(t, (size_t)-1)) return 2;
    for (unsigned i = 0; i < SLOT_COUNT; ++i) {
        lengths[i] = 13 + i * 23;
        p[i] = research_tlsf_alloc(t, lengths[i]);
        if (!p[i] || (__UINTPTR_TYPE__)p[i] % 8U || tlsf_block_size(p[i]) < lengths[i]) return 3;
        for (unsigned j = 0; j < lengths[i]; ++j) p[i][j] = pattern(i, j);
    }
    for (unsigned i = 0; i < SLOT_COUNT; ++i)
        for (unsigned j = 0; j < lengths[i]; ++j)
            if (p[i][j] != pattern(i, j)) return 4;
    for (unsigned i = 0; i < SLOT_COUNT; i += 2) tlsf_free(t, p[i]);
    if (research_tlsf_alloc(t, LARGE) || tlsf_check(t) || tlsf_check_pool(tlsf_get_pool(t))) return 5;
    for (unsigned i = 1; i < SLOT_COUNT; i += 2) {
        for (unsigned j = 0; j < lengths[i]; ++j)
            if (p[i][j] != pattern(i, j)) return 6;
        tlsf_free(t, p[i]);
    }
    unsigned char *large = research_tlsf_alloc(t, LARGE);
    if (!large || research_tlsf_alloc(t, CAPACITY - LARGE) || !check_edges(large)) return 7;
    tlsf_free(t, large);
    return tlsf_check(t) || tlsf_check_pool(tlsf_get_pool(t)) ? 8 : 0;
}
