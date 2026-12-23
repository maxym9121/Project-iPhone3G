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

/* Stage 1.2j-4. C references for the new bounded operations. */
mem_size mem_strncmp_c(const char *, const char *, mem_size);
int mem_memcmp_c(const void *, const void *, mem_size);
const void *mem_memchr_c(const void *, int, mem_size);

/* Word-at-a-time string primitives, research/memopt_str.s. strlen port of
 * NetBSD strlen_arm.S (BSD-2); strcmp adaptation of newlib strcmp-armv6.S
 * (BSD-3 ARM Ltd); strncmp/memchr project-own word-at-a-time. Overread
 * policy in the .s header: length/compare read word-granularity past the
 * NUL but never past its page; strncmp/memchr are byte-exact (bounded). */
mem_size mem_length_opt(const char *);
int mem_compare_opt(const char *, const char *);
mem_size mem_strncmp_opt(const char *, const char *, mem_size);
const void *mem_memchr_opt(const void *, int, mem_size);

/* arm-mem v6l memcmp port (BSD-2), research/memopt_mem.s; read-exact,
 * returns the sign (-1/0/1) like standard memcmp. */
int mem_memcmp_am(const void *, const void *, mem_size);

/* VFPv2 double-width copy research variants (Stage 1.3 device-benchmark
 * candidates), research/memopt_vfp.s. Names carry block size and pld flag. */
void *memopt_vfp_32p0(void *, const void *, mem_size);
void *memopt_vfp_32p1(void *, const void *, mem_size);
void *memopt_vfp_64p0(void *, const void *, mem_size);
void *memopt_vfp_64p1(void *, const void *, mem_size);
void *memopt_vfp_128p0(void *, const void *, mem_size);
void *memopt_vfp_128p1(void *, const void *, mem_size);
#endif
