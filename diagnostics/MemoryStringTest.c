#include "../research/memstr.h"

static _Alignas(4) unsigned char src[160], a[160], b[160];
static const unsigned sizes[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 63, 64, 127};

int diagnose(void)
{
    for (unsigned i = 0; i < sizeof(src); ++i) src[i] = (unsigned char)(i * 19 + 7);
    for (unsigned x = 0; x < 4; ++x)
        for (unsigned y = 0; y < 4; ++y)
            for (unsigned i = 0; i < sizeof(sizes)/sizeof(*sizes); ++i) {
                unsigned n = sizes[i], start = x + 4;
                for (unsigned j = 0; j < sizeof(a); ++j) a[j] = b[j] = 0xa5;
                if (mem_copy_c(a + start, src + y, n) != a + start ||
                    mem_copy_a32(b + start, src + y, n) != b + start) return 1;
                for (unsigned j = 0; j < sizeof(a); ++j) {
                    unsigned value = j >= start && j - start < n ? src[y + j - start] : 0xa5;
                    if (a[j] != value || b[j] != value) return 1;
                }
                int fill = (int)(y * 127) - 1;
                if (mem_fill_c(a + start, fill, n) != a + start ||
                    mem_fill_a32(b + start, fill, n) != b + start) return 1;
                for (unsigned j = 0; j < sizeof(a); ++j) {
                    unsigned value = j >= start && j - start < n ? (unsigned char)fill : 0xa5;
                    if (a[j] != value || b[j] != value) return 1;
                }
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
    return 0;
}
