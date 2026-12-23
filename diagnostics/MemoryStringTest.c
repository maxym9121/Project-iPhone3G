#include "../research/memstr.h"
#ifdef MEMOPT_SOURCES
#include "../research/divstd.h"
#include "../research/memopt_div.h"
#endif

static _Alignas(4) unsigned char src[160], a[160], b[160];
static const unsigned sizes[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 63, 64, 127};
#define NSIZES (sizeof(sizes)/sizeof(*sizes))

/* Stage 1.2i-1: every copy/fill implementation is exercised on the same
 * offsets/sizes/canary contract. Direct calls (no function pointers):
 * the ISA audit rejects blx, and indirect calls would add it. Hyb
 * variants share the arm-mem fallback for non-32B-aligned or small
 * inputs and are validated through it. */
#define FOR_EACH_COPY_IMPL(X) \
    X(c) X(a32) X(am) X(hyb64p0) X(hyb64p1) X(hyb64p2) X(hyb128)
#define FOR_EACH_FILL_IMPL(X) \
    X(c) X(a32) X(am)

int diagnose(void)
{
    for (unsigned i = 0; i < sizeof(src); ++i) src[i] = (unsigned char)(i * 19 + 7);

#define COPY_IMPL(name) \
    for (unsigned x = 0; x < 4; ++x) \
        for (unsigned y = 0; y < 4; ++y) \
            for (unsigned i = 0; i < NSIZES; ++i) { \
                unsigned n = sizes[i], start = x + 4; \
                for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5; \
                if (mem_copy_##name(a + start, src + y, n) != a + start) return 1; \
                for (unsigned j = 0; j < sizeof(a); ++j) { \
                    unsigned value = j >= start && j - start < n ? src[y + j - start] : 0xa5; \
                    if (a[j] != value) return 1; \
                } \
            }
    FOR_EACH_COPY_IMPL(COPY_IMPL)
#undef COPY_IMPL

#define FILL_IMPL(name) \
    for (unsigned x = 0; x < 4; ++x) \
        for (unsigned y = 0; y < 4; ++y) \
            for (unsigned i = 0; i < NSIZES; ++i) { \
                unsigned n = sizes[i], start = x + 4; \
                int fill = (int)(y * 127) - 1; \
                for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5; \
                if (mem_fill_##name(a + start, fill, n) != a + start) return 1; \
                for (unsigned j = 0; j < sizeof(a); ++j) { \
                    unsigned value = j >= start && j - start < n ? (unsigned char)fill : 0xa5; \
                    if (a[j] != value) return 1; \
                } \
            }
    FOR_EACH_FILL_IMPL(FILL_IMPL)
#undef FILL_IMPL

    for (unsigned x = 0; x < 4; ++x)
        for (unsigned y = 0; y < 4; ++y)
            for (unsigned i = 0; i < NSIZES; ++i) {
                unsigned n = sizes[i];
                for (unsigned j = 0; j < n; ++j) a[x + j] = b[y + j] = 0x80 + (j & 127);
                a[x + n] = b[y + n] = 0;
                const char *s = (const char *)(a + x), *t = (const char *)(b + y);
                if (mem_length_c(s) != n || mem_length_a32(s) != n ||
                    mem_compare_c(s, t) || mem_compare_a32(s, t)) return 1;
                b[y + n] = 1;
                b[y + n + 1] = 0;
                if (mem_compare_c(s, t) != -1 || mem_compare_a32(s, t) != -1 ||
                    mem_compare_c(t, s) != 1 || mem_compare_a32(t, s) != 1) return 1;
            }

    /* overlap-safe move: forward (dst below src) and backward (dst above) */
    for (unsigned off = 1; off <= 5; ++off)
        for (unsigned i = 0; i < 2; ++i) {
            unsigned n = i ? 77 : 33;
            for (unsigned j = 0; j < n + off; ++j) a[j] = (unsigned char)(j * 31 + 5);
            void *rc = mem_move_am(a, a + off, n);
            if (rc != a) return 1;
            for (unsigned j = 0; j < n; ++j)
                if (a[j] != (unsigned char)((j + off) * 31 + 5)) return 1;
            for (unsigned j = 0; j < n + off; ++j) b[j] = (unsigned char)(j * 31 + 5);
            rc = mem_move_am(b + off, b, n);
            if (rc != b + off) return 1;
            for (unsigned j = 0; j < n; ++j)
                if (b[off + j] != (unsigned char)(j * 31 + 5)) return 1;
        }

#ifdef MEMOPT_SOURCES
    /* Stage 1.2j-4 additions. Compiled only by the isolated Stage 1.2j-4
     * workspace manifest research/memopt_manifest.json: the platform
     * projects.json build does not list the memopt_* sources, so every
     * reference to them must stay inside this ifdef. Word-at-a-time string
     * guards (C reference vs implementation) plus a deterministic LCG
     * cross-check of divstd C against the memopt A32 division. */
    {
        static const unsigned ms[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 63, 64, 100, 120};
        for (unsigned x = 0; x < 4; ++x)
            for (unsigned y = 0; y < 4; ++y)
                for (unsigned i = 0; i < sizeof(ms)/sizeof(*ms); ++i) {
                    unsigned n = ms[i];
                    for (unsigned j = 0; j < n; ++j) a[x + j] = b[y + j] = (unsigned char)(j * 13 + 1);
                    a[x + n] = b[y + n] = 0;
                    a[x + n + 1] = 9; b[y + n + 1] = 9;
                    const char *s = (const char *)(a + x), *t = (const char *)(b + y);
                    if (mem_length_c(s) != mem_length_opt(s)) return 10;
                    if (mem_compare_c(s, t) != mem_compare_opt(s, t)) return 11;
                    if (mem_strncmp_c(s, t, n) != mem_strncmp_opt(s, t, n)) return 12;
                    if (mem_memcmp_c(s, t, n) != mem_memcmp_am(s, t, n)) return 13;
                    for (int c = 1; c <= 3; ++c)
                        if (mem_memchr_c(s, c * 40, n) != mem_memchr_opt(s, c * 40, n)) return 14;
                    if (mem_memchr_c(s, 0, n) != mem_memchr_opt(s, 0, n)) return 15;
                    /* hit exactly on the last byte */
                    if (n) {
                        a[x + n - 1] = 0x7a;
                        if (mem_memchr_c(s, 0x7a, n) != mem_memchr_opt(s, 0x7a, n)) return 16;
                        a[x + n - 1] = (unsigned char)((n - 1) * 13 + 1);
                    }
                }

        static const unsigned edges[][2] = {
            {0, 0}, {0, 1}, {0, 7}, {1, 0}, {1, 1}, {1, 7}, {7, 0}, {2, 2},
            {1000000007u, 7}, {0x7fffffffu, 1}, {0x7fffffffu, 0x7fffffffu},
            {0x7fffffffu, 2}, {0x80000000u, 1}, {0x80000000u, 0x80000000u},
            {0x80000000u, 0xffffffffu}, {0xffffffffu, 0xffffffffu},
            {0xffffffffu, 3}, {0xffffffffu, 0x10000u}
        };
        unsigned lcg = 0x31415926u;
        for (unsigned iter = 0; iter < 128 + sizeof(edges)/sizeof(*edges); ++iter) {
            unsigned x, y;
            if (iter < sizeof(edges)/sizeof(*edges)) {
                x = edges[iter][0]; y = edges[iter][1];
            } else {
                lcg = lcg * 1664525u + 1013904223u; x = lcg;
                lcg = lcg * 1664525u + 1013904223u; y = lcg | 1u;
                if ((iter & 15) == 0) y = lcg & 0xffffu;      /* small divisors too */
            }
            if (__udivsi3(x, y) != memopt_udivsi3(x, y)) return 20;
            if (__umodsi3(x, y) != memopt_umodsi3(x, y)) return 21;
            if (__divsi3((int)x, (int)y) != memopt_divsi3((int)x, (int)y)) return 22;
            if (__modsi3((int)x, (int)y) != memopt_modsi3((int)x, (int)y)) return 23;
            unsigned rm1 = 0, rm2 = 0;
            if (__udivmodsi4(x, y, &rm1) != memopt_udivmodsi4(x, y, &rm2) || rm1 != rm2) return 24;
            int rm3 = 0, rm4 = 0;
            if (__divmodsi4((int)x, (int)y, &rm3) != memopt_divmodsi4((int)x, (int)y, &rm4) || rm3 != rm4) return 25;
        }

        /* VFP copy variants: block sizes and exact tail vs the C copy.
         * Direct calls only - indirect calls would emit blx, which the
         * ISA audit rejects. */
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_32p0(a + 8, src, 33) != a + 8) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 8 && j - 8 < 33 ? src[j - 8] : 0xa5)) return 31;
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_32p1(a + 9, src + 1, 64) != a + 9) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 9 && j - 9 < 64 ? src[1 + j - 9] : 0xa5)) return 31;
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_64p0(a + 10, src + 2, 100) != a + 10) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 10 && j - 10 < 100 ? src[2 + j - 10] : 0xa5)) return 31;
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_64p1(a + 11, src + 3, 128) != a + 11) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 11 && j - 11 < 128 ? src[3 + j - 11] : 0xa5)) return 31;
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_128p0(a + 12, src + 4, 120) != a + 12) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 12 && j - 12 < 120 ? src[4 + j - 12] : 0xa5)) return 31;
        for (unsigned j = 0; j < sizeof(a); ++j) a[j] = 0xa5;
        if (memopt_vfp_128p1(a + 13, src + 5, 5) != a + 13) return 30;
        for (unsigned j = 0; j < sizeof(a); ++j)
            if (a[j] != (j >= 13 && j - 13 < 5 ? src[5 + j - 13] : 0xa5)) return 31;
    }
#endif
    return 0;
}
