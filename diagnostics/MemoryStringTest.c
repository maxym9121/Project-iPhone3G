#include "../research/memstr.h"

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
    return 0;
}
