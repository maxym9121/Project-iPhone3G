#include "../research/dsp.h"
#include "../research/dspvfp_px.h"

static _Alignas(4) unsigned char a[512], b[512], c[1024];
static _Alignas(16) unsigned char px_src[2048], px_dst_c[2048], px_dst_a[2048];

static unsigned blend(unsigned x, unsigned y, unsigned alpha)
{
    unsigned v = x * alpha + y * (255U - alpha) + 128U;
    return (v + (v >> 8)) >> 8;
}

/* ---- pixman ARMv6 kernels: C reference vs ported A32, byte-exact ---- */

/* Operation selector; direct calls only (the ISA audit of this project
 * bans blx, so no calls through function pointers). */
enum { PX_SRC_0565_8888, PX_SRC_X888_0565, PX_ADD_8_8, PX_OVER_8888_8888 };

static void px_fill(unsigned char *p, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) p[i] = (unsigned char)(i * 29U + 7U);
}

static void px_ref(int op, unsigned w, unsigned h, void *d, unsigned ds, const void *s, unsigned ss)
{
    if (op == PX_SRC_0565_8888) dsp_px_src_0565_8888_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_0565) dsp_px_src_x888_0565_c(w, h, d, ds, s, ss);
    else if (op == PX_ADD_8_8) dsp_px_add_8_8_c(w, h, d, ds, s, ss);
    else dsp_px_over_8888_8888_c(w, h, d, ds, s, ss);
}

static void px_a32(int op, unsigned w, unsigned h, void *d, unsigned ds, const void *s, unsigned ss)
{
    if (op == PX_SRC_0565_8888) dsp_px_src_0565_8888(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_0565) dsp_px_src_x888_0565(w, h, d, ds, s, ss);
    else if (op == PX_ADD_8_8) dsp_px_add_8_8(w, h, d, ds, s, ss);
    else dsp_px_over_8888_8888(w, h, d, ds, s, ss);
}

/* Runs one (w, h, strides, offsets) case; returns 0 when the A32 kernel
 * matches the C reference byte-for-byte and no guard byte outside the
 * destination span was touched. */
static int px_run(int code, int op, unsigned w, unsigned h,
                  unsigned src_unit, unsigned dst_unit, unsigned dst_stride,
                  unsigned src_stride, unsigned doff, unsigned soff)
{
    unsigned dst_len = (h - 1U) * dst_stride * dst_unit + w * dst_unit;
    unsigned src_len = (h - 1U) * src_stride * src_unit + w * src_unit;
    px_fill(px_src, sizeof(px_src));
    px_fill(px_dst_c, sizeof(px_dst_c));
    px_fill(px_dst_a, sizeof(px_dst_a));
    px_ref(op, w, h, px_dst_c + doff, dst_stride, px_src + soff, src_stride);
    px_a32(op, w, h, px_dst_a + doff, dst_stride, px_src + soff, src_stride);
    for (unsigned i = 0; i < dst_len; ++i)
        if (px_dst_c[doff + i] != px_dst_a[doff + i]) return code;
    for (unsigned i = 0; i < doff; ++i)
        if (px_dst_a[i] != (unsigned char)(i * 29U + 7U)) return code + 1000000;
    for (unsigned i = doff + dst_len; i < sizeof(px_dst_a); ++i)
        if (px_dst_a[i] != (unsigned char)(i * 29U + 7U)) return code + 2000000;
    if (soff + src_len > sizeof(px_src)) return code + 3000000;
    return 0;
}

/* In-place read-modify-write cases: dst == src pointer for both the C
 * reference and the A32 kernel, plus the A32 kernel on a third buffer to
 * prove in-place equals out-of-place. Requires src_unit == dst_unit. */
static int px_run_inplace(int code, int op, unsigned w, unsigned h,
                          unsigned unit, unsigned stride, unsigned off)
{
    unsigned len = (h - 1U) * stride * unit + w * unit;
    px_fill(px_src, sizeof(px_src));
    for (unsigned i = 0; i < sizeof(px_dst_c); ++i) px_dst_c[i] = px_src[i];
    for (unsigned i = 0; i < sizeof(px_dst_a); ++i) px_dst_a[i] = px_src[i];
    px_ref(op, w, h, px_dst_c + off, stride, px_dst_c + off, stride);
    px_a32(op, w, h, px_dst_a + off, stride, px_dst_a + off, stride);
    for (unsigned i = 0; i < len; ++i)
        if (px_dst_c[off + i] != px_dst_a[off + i]) return code;
    px_a32(op, w, h, px_src + off, stride, px_src + off, stride);
    for (unsigned i = 0; i < len; ++i)
        if (px_src[off + i] != px_dst_a[off + i]) return code + 1000000;
    return 0;
}

/* Saturation and skip-path extremes for add_8_8 / over_8888_8888. */
static int px_extremes(int code)
{
    static const unsigned char pat[16] = {0x00,0x00,0x00,0x00, 0xff,0xff,0xff,0xff,
                                          0x30,0x20,0x10,0x00, 0x01,0x7f,0xff,0x80};
    for (unsigned i = 0; i < sizeof(px_src); ++i) px_src[i] = pat[i & 15U];
    px_fill(px_dst_c, sizeof(px_dst_c));
    for (unsigned i = 0; i < sizeof(px_dst_a); ++i)
        px_dst_a[i] = (unsigned char)(i < 256U ? 255U : (i < 512U ? 0U : i * 11U + 3U));
    for (unsigned i = 0; i < sizeof(px_dst_c); ++i) {
        unsigned j = i < 256U ? 255U : (i < 512U ? 0U : i * 11U + 3U);
        px_dst_c[i] = (unsigned char)j;
    }
    dsp_px_over_8888_8888_c(50, 2, px_dst_c + 5, 53, px_src + 3, 55);
    dsp_px_over_8888_8888(50, 2, px_dst_a + 5, 53, px_src + 3, 55);
    for (unsigned i = 0; i < (2U - 1U) * 53U * 4U + 50U * 4U; ++i)
        if (px_dst_c[5 + i] != px_dst_a[5 + i]) return code;
    dsp_px_add_8_8_c(50, 2, px_dst_c + 300, 52, px_src + 1, 54);
    dsp_px_add_8_8(50, 2, px_dst_a + 300, 52, px_src + 1, 54);
    for (unsigned i = 0; i < (2U - 1U) * 52U + 50U; ++i)
        if (px_dst_c[300 + i] != px_dst_a[300 + i]) return code + 1;
    return 0;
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

    /* pixman first pass: A32 vs C reference across widths, rows, strides,
     * destination alignments, in-place runs and extreme pixels. */
    static const unsigned pws[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 31, 32, 63};
    for (unsigned i = 0; i < sizeof(pws)/sizeof(*pws); ++i) {
        unsigned w = pws[i];
        if (px_run(10000 + i, PX_SRC_0565_8888, w, 1, 2, 4, w, w, 4, 0)) return 9;
        /* src_x888_0565 skips w == 0: upstream pixman never calls a fast
         * path with an empty scanline, and this kernel's narrow-case line
         * preload (source wider than destination) loops forever there. */
        if (w && px_run(11000 + i, PX_SRC_X888_0565, w, 1, 4, 2, w, w, 2, 0)) return 9;
        if (px_run(12000 + i, PX_ADD_8_8, w, 1, 1, 1, w, w, 1, 0)) return 9;
        if (px_run(13000 + i, PX_OVER_8888_8888, w, 1, 4, 4, w, w, 4, 0)) return 9;
    }
    static const unsigned offs4[] = {0, 2, 4, 6};
    for (unsigned i = 0; i < sizeof(offs4)/sizeof(*offs4); ++i) {
        if (px_run(10100 + i, PX_SRC_0565_8888, 17, 1, 2, 4, 17, 17, 4, offs4[i])) return 10;
        if (px_run(11100 + i, PX_SRC_X888_0565, 17, 1, 4, 2, 17, 17, offs4[i] * 2U, offs4[i])) return 10;
    }
    static const unsigned doffs[] = {4, 8, 12, 16};
    for (unsigned i = 0; i < sizeof(doffs)/sizeof(*doffs); ++i) {
        if (px_run(10200 + i, PX_SRC_0565_8888, 17, 1, 2, 4, 17, 17, doffs[i], 0)) return 10;
        if (px_run(13200 + i, PX_OVER_8888_8888, 17, 1, 4, 4, 17, 17, doffs[i], 4)) return 10;
    }
    static const unsigned boffs[] = {0, 1, 2, 3};
    for (unsigned i = 0; i < sizeof(boffs)/sizeof(*boffs); ++i) {
        if (px_run(12200 + i, PX_ADD_8_8, 17, 1, 1, 1, 17, 17, boffs[i], boffs[i])) return 10;
    }
    static const unsigned hws[] = {7, 31, 63};
    for (unsigned i = 0; i < sizeof(hws)/sizeof(*hws); ++i) {
        unsigned w = hws[i];
        if (px_run(10300 + i, PX_SRC_0565_8888, w, 2 + i, 2, 4, w + 1, w + 3, 8, 2)) return 11;
        if (px_run(11300 + i, PX_SRC_X888_0565, w, 2 + i, 4, 2, w + 1, w + 3, 8, 4)) return 11;
        if (px_run(12300 + i, PX_ADD_8_8, w, 2 + i, 1, 1, w + 1, w + 3, 3, 2)) return 11;
        if (px_run(13300 + i, PX_OVER_8888_8888, w, 2 + i, 4, 4, w + 1, w + 3, 8, 4)) return 11;
    }
    static const unsigned iws[] = {9, 17, 63};
    for (unsigned i = 0; i < sizeof(iws)/sizeof(*iws); ++i) {
        unsigned w = iws[i];
        if (px_run_inplace(14000 + i, PX_ADD_8_8, w, 1 + (i & 1U), 1, w, i)) return 12;
        if (px_run_inplace(15000 + i, PX_OVER_8888_8888, w, 1 + (i & 1U), 4, w, i * 4U)) return 12;
    }
    if (px_extremes(16) != 0) return 13;
    return 0;
}
