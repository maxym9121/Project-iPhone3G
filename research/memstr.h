#ifndef RESEARCH_MEMSTR_H
#define RESEARCH_MEMSTR_H

typedef __SIZE_TYPE__ mem_size;
/* Non-overlapping copy; strings terminate at the first zero byte. */
#define MEMSTR_DECL(suffix) \
    void *mem_copy_##suffix(void *, const void *, mem_size); \
    void *mem_fill_##suffix(void *, int, mem_size); \
    mem_size mem_length_##suffix(const char *); \
    int mem_compare_##suffix(const char *, const char *)
MEMSTR_DECL(c);
MEMSTR_DECL(a32);
#undef MEMSTR_DECL

/* Stage 1.2i-1 additions. arm-mem v6l port (BSD-2-Clause, see
 * research/vendor/arm-mem/README.md): safe copy (memcpy contract,
 * non-overlapping), overlap-safe move, fill. Hybrid width variants
 * (project-own, research/memhyb.s): memcpy contract, kept as separate
 * implementations for the future physical benchmark - no winner is
 * chosen by Unicorn hook counts alone. */
void *mem_copy_am(void *, const void *, mem_size);
void *mem_move_am(void *, const void *, mem_size);
void *mem_fill_am(void *, int, mem_size);
void *mem_copy_hyb64p0(void *, const void *, mem_size);
void *mem_copy_hyb64p1(void *, const void *, mem_size);
void *mem_copy_hyb64p2(void *, const void *, mem_size);
void *mem_copy_hyb128(void *, const void *, mem_size);
#endif
