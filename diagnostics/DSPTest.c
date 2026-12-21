#include "../research/dsp.h"

static _Alignas(4) unsigned char a[512], b[512], c[1024];

static unsigned blend(unsigned x, unsigned y, unsigned alpha)
{
    unsigned v = x * alpha + y * (255U - alpha) + 128U;
    return (v + (v >> 8)) >> 8;
}

int diagnose(void)
{
    static const unsigned sizes[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 31, 32, 63};
    static const unsigned alpha[] = {0, 1, 127, 128, 254, 255, 511};
    for (unsigned i = 0; i < sizeof(a); ++i) {
        a[i] = (unsigned char)(i * 37U + 3U);
        b[i] = (unsigned char)(255U - i * 19U);
    }
    for (unsigned si = 0; si < sizeof(sizes)/sizeof(*sizes); ++si) {
        unsigned n = sizes[si];
        if (dsp_sad8_c(a + 1, b + 3, n) != dsp_sad8_a32(a + 1, b + 3, n)) return 1;
        if (dsp_sad8_c(a + 4, b + 4, n) != dsp_sad8_a32(a + 4, b + 4, n)) return 2;
        for (unsigned ai = 0; ai < sizeof(alpha)/sizeof(*alpha); ++ai) {
            unsigned channels = n * 4U;
            dsp_blend_rgba_c(c + 1, a + 2, b + 3, n, alpha[ai]);
            dsp_blend_rgba_a32(c + 513, a + 2, b + 3, n, alpha[ai]);
            for (unsigned j = 0; j < channels; ++j)
                if (c[1 + j] != c[513 + j] || c[1 + j] != blend(a[2 + j], b[3 + j], alpha[ai] & 255U)) return 3;
        }
    }
    static const unsigned char rgb[] = {0x00,0xf8, 0xe0,0x07, 0x1f,0x00, 0xff,0xff};
    static const unsigned char rgba[] = {255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255};
    _Alignas(4) unsigned char packed[8];
    for (unsigned i = 0; i < sizeof(rgb); ++i) packed[i] = rgb[i];
    if (dsp_rgb565_a32(c, packed, 4) != c || dsp_swap_rb_a32(c+16, c, 4) != c+16) return 4;
    for (unsigned i = 0; i < sizeof(rgba); ++i) {
        unsigned swapped = (i & 1U) ? i : i ^ 2U;
        if (c[i] != rgba[i] || c[16+i] != rgba[swapped]) return 5;
    }
    if (dsp_sat8_a32(c, a, b, 13) != c) return 6;
    for (unsigned i = 0; i < 13; ++i) {
        unsigned sum = a[i] + b[i];
        if (c[i] != (sum > 255 ? 255 : sum)) return 7;
    }
    static const _Alignas(4) short signal[] = {-32768, -32768, 3, 17, -29};
    static const _Alignas(4) short taps[] = {-32768, -32768, -4, 9, 5};
    if (dsp_dot16_a32(signal, taps, 5) != 0x7ffffffcU ||
        dsp_dot16_c(signal, taps, 5) != 0x7ffffffcU ||
        dsp_sad8_intrinsic(a, b, 63) != dsp_sad8_c(a, b, 63)) return 8;
    return 0;
}
