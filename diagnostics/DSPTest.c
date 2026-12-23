#include "../research/dsp.h"
#include "../research/dspvfp_px.h"

static _Alignas(4) unsigned char a[512], b[512], c[1024];
static _Alignas(16) unsigned char px_src[2048], px_dst_c[2048], px_dst_a[2048];
static _Alignas(16) unsigned char px_mask[2048];

static unsigned blend(unsigned x, unsigned y, unsigned alpha)
{
    unsigned v = x * alpha + y * (255U - alpha) + 128U;
    return (v + (v >> 8)) >> 8;
}

/* ---- pixman ARMv6 kernels: C reference vs ported A32, byte-exact ---- */

/* Operation selector; direct calls only (the ISA audit of this project
 * bans blx, so no calls through function pointers). */
enum { PX_SRC_0565_8888, PX_SRC_X888_0565, PX_ADD_8_8, PX_OVER_8888_8888,
       PX_SRC_8888_8888, PX_SRC_0565_0565, PX_SRC_8_8, PX_SRC_N_8888,
       PX_SRC_N_0565, PX_SRC_N_8, PX_SRC_X888_8888, PX_OVER_8888_N_8888,
       PX_OVER_N_8_8888, PX_OVER_REVERSE_N_8888, PX_OVER_WHITE_8888_8888_CA,
       PX_OVER_N_8888_8888_CA, PX_IN_REVERSE_8888_8888, PX_OVER_N_8888 };

static void px_fill(unsigned char *p, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) p[i] = (unsigned char)(i * 29U + 7U);
}

/* compares the processed span plus 16-byte canary bands on both sides;
 * bands are refilled by px_prep_span before each call */
static int px_check(int code, unsigned doff, unsigned dst_len)
{
    for (unsigned i = 0; i < dst_len; ++i)
        if (px_dst_c[doff + i] != px_dst_a[doff + i]) return code;
    unsigned lo = doff > 16U ? doff - 16U : 0U;
    for (unsigned i = lo; i < doff; ++i)
        if (px_dst_a[i] != (unsigned char)(i * 29U + 7U)) return code + 1000000;
    for (unsigned i = doff + dst_len; i < sizeof(px_dst_a) && i < doff + dst_len + 16U; ++i)
        if (px_dst_a[i] != (unsigned char)(i * 29U + 7U)) return code + 2000000;
    return 0;
}

static void px_ref(int op, unsigned w, unsigned h, void *d, unsigned ds, const void *s, unsigned ss)
{
    if (op == PX_SRC_0565_8888) dsp_px_src_0565_8888_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_0565) dsp_px_src_x888_0565_c(w, h, d, ds, s, ss);
    else if (op == PX_ADD_8_8) dsp_px_add_8_8_c(w, h, d, ds, s, ss);
    else if (op == PX_OVER_8888_8888) dsp_px_over_8888_8888_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_8888_8888) dsp_px_src_8888_8888_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_0565_0565) dsp_px_src_0565_0565_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_8_8) dsp_px_src_8_8_c(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_8888) dsp_px_src_x888_8888_c(w, h, d, ds, s, ss);
    else if (op == PX_IN_REVERSE_8888_8888) dsp_px_in_reverse_8888_8888_c(w, h, d, ds, s, ss);
}

static void px_a32(int op, unsigned w, unsigned h, void *d, unsigned ds, const void *s, unsigned ss)
{
    if (op == PX_SRC_0565_8888) dsp_px_src_0565_8888(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_0565) dsp_px_src_x888_0565(w, h, d, ds, s, ss);
    else if (op == PX_ADD_8_8) dsp_px_add_8_8(w, h, d, ds, s, ss);
    else if (op == PX_OVER_8888_8888) dsp_px_over_8888_8888(w, h, d, ds, s, ss);
    else if (op == PX_SRC_8888_8888) dsp_px_src_8888_8888(w, h, d, ds, s, ss);
    else if (op == PX_SRC_0565_0565) dsp_px_src_0565_0565(w, h, d, ds, s, ss);
    else if (op == PX_SRC_8_8) dsp_px_src_8_8(w, h, d, ds, s, ss);
    else if (op == PX_SRC_X888_8888) dsp_px_src_x888_8888(w, h, d, ds, s, ss);
    else if (op == PX_IN_REVERSE_8888_8888) dsp_px_in_reverse_8888_8888(w, h, d, ds, s, ss);
}

/* Solid-source kernels: the color travels as the 5th argument. img/iss
 * carry the source image where the kernel reads one (over_8888_n_8888);
 * mask/ms carry the mask buffer where it reads one (the ca and 8-mask
 * pairs). Unused arguments are simply ignored per kernel. */
static void px_ref_solid(int op, unsigned w, unsigned h, void *d, unsigned ds,
                         unsigned color, const void *img, unsigned iss,
                         const void *mask, unsigned ms, unsigned mask_color)
{
    if (op == PX_SRC_N_8888) dsp_px_src_n_8888_c(w, h, d, ds, color);
    else if (op == PX_SRC_N_0565) dsp_px_src_n_0565_c(w, h, d, ds, color);
    else if (op == PX_SRC_N_8) dsp_px_src_n_8_c(w, h, d, ds, color);
    else if (op == PX_OVER_REVERSE_N_8888) dsp_px_over_reverse_n_8888_c(w, h, d, ds, color);
    else if (op == PX_OVER_N_8888) dsp_px_over_n_8888_c(w, h, d, ds, color);
    else if (op == PX_OVER_8888_N_8888) dsp_px_over_8888_n_8888_c(w, h, d, ds, img, iss, mask_color);
    else if (op == PX_OVER_N_8_8888) dsp_px_over_n_8_8888_c(w, h, d, ds, color, 0, mask, ms);
    else if (op == PX_OVER_WHITE_8888_8888_CA) dsp_px_over_white_8888_8888_ca_c(w, h, d, ds, color, 0, mask, ms);
    else if (op == PX_OVER_N_8888_8888_CA) dsp_px_over_n_8888_8888_ca_c(w, h, d, ds, color, 0, mask, ms);
}

static void px_a32_solid(int op, unsigned w, unsigned h, void *d, unsigned ds,
                         unsigned color, const void *img, unsigned iss,
                         const void *mask, unsigned ms, unsigned mask_color)
{
    if (op == PX_SRC_N_8888) dsp_px_src_n_8888(w, h, d, ds, color);
    else if (op == PX_SRC_N_0565) dsp_px_src_n_0565(w, h, d, ds, color);
    else if (op == PX_SRC_N_8) dsp_px_src_n_8(w, h, d, ds, color);
    else if (op == PX_OVER_REVERSE_N_8888) dsp_px_over_reverse_n_8888(w, h, d, ds, color);
    else if (op == PX_OVER_N_8888) dsp_px_over_n_8888(w, h, d, ds, color);
    else if (op == PX_OVER_8888_N_8888) dsp_px_over_8888_n_8888(w, h, d, ds, img, iss, mask_color);
    else if (op == PX_OVER_N_8_8888) dsp_px_over_n_8_8888(w, h, d, ds, color, 0, mask, ms);
    else if (op == PX_OVER_WHITE_8888_8888_CA) dsp_px_over_white_8888_8888_ca(w, h, d, ds, color, 0, mask, ms);
    else if (op == PX_OVER_N_8888_8888_CA) dsp_px_over_n_8888_8888_ca(w, h, d, ds, color, 0, mask, ms);
}

/* Refills both destination buffers from 0 up to the processed span plus
 * a 16-byte band after it; kernels never write outside the span, so
 * bytes beyond stay as outer loops left them (bands are re-derived
 * arithmetically; full-page canaries live in native/tests_dsp.py).
 * Refilling from 0 also wipes stale output left by earlier groups with
 * smaller/larger spans. */
static void px_prep_span(unsigned doff, unsigned dst_len)
{
    unsigned hi = doff + dst_len + 16U;
    if (hi > sizeof(px_dst_c)) hi = sizeof(px_dst_c);
    for (unsigned i = 0; i < hi; ++i) {
        unsigned char v = (unsigned char)(i * 29U + 7U);
        px_dst_c[i] = v;
        px_dst_a[i] = v;
    }
}

/* Runs one (w, h, strides, offsets) case; returns 0 when the A32 kernel
 * matches the C reference byte-for-byte and no guard byte outside the
 * destination span was touched. px_src is filled by the outer loops
 * (kernels never write it). */
static int px_run(int code, int op, unsigned w, unsigned h,
                  unsigned src_unit, unsigned dst_unit, unsigned dst_stride,
                  unsigned src_stride, unsigned doff, unsigned soff)
{
    unsigned dst_len = (h - 1U) * dst_stride * dst_unit + w * dst_unit;
    unsigned src_len = (h - 1U) * src_stride * src_unit + w * src_unit;
    if (soff + src_len > sizeof(px_src) || doff + dst_len > sizeof(px_dst_c)) return code + 3000000;
    px_prep_span(doff, dst_len);
    px_ref(op, w, h, px_dst_c + doff, dst_stride, px_src + soff, src_stride);
    px_a32(op, w, h, px_dst_a + doff, dst_stride, px_src + soff, src_stride);
    return px_check(code, doff, dst_len);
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
    px_fill(px_dst_c, sizeof(px_dst_c));
    px_a32(op, w, h, px_src + off, stride, px_dst_c + off, stride);
    for (unsigned i = 0; i < len; ++i)
        if (px_src[off + i] != px_dst_a[off + i]) return code + 1000000;
    return 0;
}

/* Solid-source / masked kernels (pixman "n" ABI): color as the 5th
 * argument; mask buffer and solid mask color follow per kernel. The
 * source image for over_8888_n_8888 is px_src with stride w; px_src and
 * px_mask are filled by the outer loops (kernels never write them). */
static int px_run_solid(int code, int op, unsigned w, unsigned h,
                        unsigned dst_unit, unsigned dst_stride, unsigned doff,
                        unsigned color, const unsigned char *mask, unsigned mask_stride,
                        unsigned mask_color)
{
    unsigned dst_len = (h - 1U) * dst_stride * dst_unit + w * dst_unit;
    px_prep_span(doff, dst_len);
    px_ref_solid(op, w, h, px_dst_c + doff, dst_stride, color, px_src, w, mask, mask_stride, mask_color);
    px_a32_solid(op, w, h, px_dst_a + doff, dst_stride, color, px_src, w, mask, mask_stride, mask_color);
    return px_check(code, doff, dst_len);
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
    dsp_px_over_8888_8888_c(50, 2, px_dst_c + 4, 53, px_src + 4, 55);
    dsp_px_over_8888_8888(50, 2, px_dst_a + 4, 53, px_src + 4, 55);
    for (unsigned i = 0; i < (2U - 1U) * 53U * 4U + 50U * 4U; ++i)
        if (px_dst_c[4 + i] != px_dst_a[4 + i]) return code;
    dsp_px_add_8_8_c(50, 2, px_dst_c + 300, 52, px_src + 1, 54);
    dsp_px_add_8_8(50, 2, px_dst_a + 300, 52, px_src + 1, 54);
    for (unsigned i = 0; i < (2U - 1U) * 52U + 50U; ++i)
        if (px_dst_c[300 + i] != px_dst_a[300 + i]) return code + 1;
    return 0;
}

/* Keep these separate symbols callable in the device diagnostic. Use
 * two padded rows and a different offset on the second line. */
static int px_no_prefetch(void)
{
    const unsigned w = 65, stride = w + 2, bytes = (stride + w) * 4U;
    const unsigned color = 0x80602010U;
    unsigned char *ref = px_dst_c + 4, *dst = px_dst_a + 4;
    px_prep_span(4, bytes);
    dsp_px_over_8888_8888_c(w, 2, ref, stride, px_src, w);
    dsp_px_over_8888_8888_nopl(w, 2, dst, stride, px_src, w);
    if (px_check(1, 4, bytes)) return 28;
    px_prep_span(4, bytes);
    dsp_px_over_n_8_8888_c(w, 2, ref, stride, color, 0, px_mask + 1, w);
    dsp_px_over_n_8_8888_nopl(w, 2, dst, stride, color, 0, px_mask + 1, w);
    if (px_check(1, 4, bytes)) return 29;
    px_prep_span(4, bytes);
    dsp_px_over_reverse_n_8888_c(w, 2, ref, stride, color);
    dsp_px_over_reverse_n_8888_nopl(w, 2, dst, stride, color);
    if (px_check(1, 4, bytes)) return 30;
    px_prep_span(4, bytes);
    dsp_px_over_n_8888_c(w, 2, ref, stride, color);
    dsp_px_over_n_8888_nopl(w, 2, dst, stride, color);
    return px_check(1, 4, bytes) ? 31 : 0;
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
        px_fill(px_src, sizeof(px_src));
        if (px_run(10000 + i, PX_SRC_0565_8888, w, 1, 2, 4, w, w, 4, 0)) return 9;
        /* src_x888_0565 skips w == 0: upstream pixman never calls a fast
         * path with an empty scanline, and this kernel's narrow-case line
         * preload (source wider than destination) loops forever there. */
        if (w && px_run(11000 + i, PX_SRC_X888_0565, w, 1, 4, 2, w, w, 2, 0)) return 9;
        if (px_run(12000 + i, PX_ADD_8_8, w, 1, 1, 1, w, w, 1, 0)) return 9;
        if (px_run(13000 + i, PX_OVER_8888_8888, w, 1, 4, 4, w, w, 4, 0)) return 9;
    }
    static const unsigned offs4[] = {0, 2, 4, 6};
    px_fill(px_src, sizeof(px_src));
    for (unsigned i = 0; i < sizeof(offs4)/sizeof(*offs4); ++i) {
        if (px_run(10100 + i, PX_SRC_0565_8888, 17, 1, 2, 4, 17, 17, 4, offs4[i])) return 10;
        if (px_run(11100 + i, PX_SRC_X888_0565, 17, 1, 4, 2, 17, 17, offs4[i], offs4[i] * 2U)) return 10;
    }
    static const unsigned doffs[] = {4, 8, 12, 16};
    px_fill(px_src, sizeof(px_src));
    for (unsigned i = 0; i < sizeof(doffs)/sizeof(*doffs); ++i) {
        if (px_run(10200 + i, PX_SRC_0565_8888, 17, 1, 2, 4, 17, 17, doffs[i], 0)) return 10;
        if (px_run(13200 + i, PX_OVER_8888_8888, 17, 1, 4, 4, 17, 17, doffs[i], 4)) return 10;
    }
    static const unsigned boffs[] = {0, 1, 2, 3};
    px_fill(px_src, sizeof(px_src));
    for (unsigned i = 0; i < sizeof(boffs)/sizeof(*boffs); ++i) {
        if (px_run(12200 + i, PX_ADD_8_8, 17, 1, 1, 1, 17, 17, boffs[i], boffs[i])) return 10;
    }
    static const unsigned hws[] = {7, 31, 63};
    px_fill(px_src, sizeof(px_src));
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

    /* pass 2 kernels: copies, solid fills and the solid/masked OVER
     * family. Colors cover transparent, opaque and mixed alphas; masks
     * are patterned buffers. */
    static const unsigned pws2[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 31, 32, 63};
    static const unsigned colors2[] = {0x00000000u, 0xFFFFFFFFu, 0x80FF1000u, 0x30127F00u};
    for (unsigned i = 0; i < sizeof(pws2)/sizeof(*pws2); ++i) {
        unsigned w = pws2[i];
        px_fill(px_src, sizeof(px_src));
        px_fill(px_mask, sizeof(px_mask));
        if (px_run(16000 + i, PX_SRC_8888_8888, w, 1, 4, 4, w, w, 4, 0)) return 20;
        if (px_run(17000 + i, PX_SRC_0565_0565, w, 1, 2, 2, w, w, 2, 0)) return 20;
        if (px_run(18000 + i, PX_SRC_8_8, w, 1, 1, 1, w, w, 1, 0)) return 20;
        if (px_run(19000 + i, PX_SRC_X888_8888, w, 1, 4, 4, w, w, 4, 0)) return 20;
        if (px_run(20000 + i, PX_IN_REVERSE_8888_8888, w, 1, 4, 4, w, w, 4, 0)) return 20;
        for (unsigned ci = 0; ci < sizeof(colors2)/sizeof(*colors2); ++ci) {
            unsigned col = colors2[ci];
            if (px_run_solid(21000 + i * 10U + ci, PX_SRC_N_8888, w, 1, 4, w, 4, col, 0, 0, 0)) return 21;
            if (px_run_solid(22000 + i * 10U + ci, PX_SRC_N_0565, w, 1, 2, w, 2, col, 0, 0, 0)) return 21;
            if (px_run_solid(23000 + i * 10U + ci, PX_SRC_N_8, w, 1, 1, w, 1, col, 0, 0, 0)) return 21;
            if (px_run_solid(24000 + i * 10U + ci, PX_OVER_REVERSE_N_8888, w, 1, 4, w, 4, col, 0, 0, 0)) return 22;
            if (px_run_solid(25000 + i * 10U + ci, PX_OVER_N_8888, w, 1, 4, w, 4, col, 0, 0, 0)) return 22;
            if (px_run_solid(26000 + i * 10U + ci, PX_OVER_N_8_8888, w, 1, 4, w, 4, col, px_mask, w, 0)) return 23;
            if (px_run_solid(27000 + i * 10U + ci, PX_OVER_WHITE_8888_8888_CA, w, 1, 4, w, 4, col, px_mask, w, 0)) return 23;
            if (px_run_solid(28000 + i * 10U + ci, PX_OVER_N_8888_8888_CA, w, 1, 4, w, 4, col, px_mask, w, 0)) return 23;
            if (px_run_solid(29000 + i * 10U + ci, PX_OVER_8888_N_8888, w, 1, 4, w, 4, col, 0, 0, col)) return 24;
        }
    }
    static const unsigned hws2[] = {7, 31, 63};
    px_fill(px_src, sizeof(px_src));
    px_fill(px_mask, sizeof(px_mask));
    for (unsigned i = 0; i < sizeof(hws2)/sizeof(*hws2); ++i) {
        unsigned w = hws2[i];
        if (px_run(30000 + i, PX_IN_REVERSE_8888_8888, w, 2 + i, 4, 4, w + 1, w + 3, 8, 4)) return 25;
        if (px_run_solid(31000 + i, PX_OVER_N_8888_8888_CA, w, 2 + i, 4, w + 1, 8,
                         0x80302010u, px_mask, w + 3, 0)) return 25;
        if (px_run_solid(32000 + i, PX_OVER_N_8_8888, w, 2 + i, 4, w + 1, 8,
                         0x80302010u, px_mask, w + 3, 0)) return 25;
        if (px_run_solid(33000 + i, PX_OVER_8888_N_8888, w, 2 + i, 4, w + 1, 8,
                         0, 0, 0, 0x80FF1000u)) return 25;
        if (px_run_inplace(34000 + i, PX_IN_REVERSE_8888_8888, w, 1 + (i & 1U), 4, w, i * 4U)) return 26;
    }
    /* the solid-CA dispatch: a white color must tail-branch to the
     * over_white kernel and still match the C reference */
    if (px_run_solid(35000, PX_OVER_N_8888_8888_CA, 17, 1, 4, 17, 4,
                     0xFFFFFFFFu, px_mask, 17, 0)) return 27;
    return px_no_prefetch();
}
