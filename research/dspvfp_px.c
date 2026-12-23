#include "dspvfp_px.h"

/* Project-own C references for the ported pixman ARMv6 kernels. Every
 * access is byte-wise so the references stay correct for unaligned
 * buffers. The A32 entries require natural pixel alignment, since some
 * paths issue multi-register transfers.
 *
 * Exactness notes (verified against the upstream A32 lane math):
 *   px_mul_round(v, 255) == v and px_mul_round(v, 0) == 0 for all v in
 *   0..255, so the per-chunk zero/opaque shortcuts of the kernels are
 *   exact identities of the plain formulas below; the references use the
 *   branch-free formula where that proof applies and keep the shortcut
 *   only in over_8888_8888 (as shipped in 1.2i-2). */

static unsigned px_sat8(unsigned v)
{
    return v > 255U ? 255U : v;
}

/* Exact model of the uxtab16 257/256 rounding used by upstream. */
static unsigned px_mul_round(unsigned v, unsigned m)
{
    unsigned x = v * m + 0x80U;
    return (x + (x >> 8)) >> 8;
}

static unsigned px_le16(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static unsigned px_le32(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static void px_store_le32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

void dsp_px_src_0565_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 2U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned v = px_le16(s + 2 * i);
            unsigned r = v >> 11, g = (v >> 5) & 63U, b = v & 31U;
            px_store_le32(d + 4 * i,
                          0xFF000000U | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2));
        }
    }
}

void dsp_px_src_x888_0565_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 2U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned v = px_le32(s + 4 * i);
            unsigned out = (v >> 19 & 31U) << 11 | (v >> 10 & 63U) << 5 | (v >> 3 & 31U);
            d[2 * i] = (unsigned char)out;
            d[2 * i + 1] = (unsigned char)(out >> 8);
        }
    }
}

void dsp_px_add_8_8_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                      const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride;
        unsigned char *d = dst + (px_size)y * dst_stride;
        for (unsigned i = 0; i < w; ++i)
            d[i] = (unsigned char)px_sat8(d[i] + s[i]);
    }
}

void dsp_px_over_8888_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                             const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned v = px_le32(s + 4 * i);
            if (v == 0)
                continue;
            unsigned m = 255U - (v >> 24);
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_sat8((v >> (8 * j) & 255U) +
                                                      px_mul_round(d[4 * i + j], m));
        }
    }
}

/* ---- pass 2 (Stage 1.2j-2) ---- */

void dsp_px_src_8888_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i)
            px_store_le32(d + 4 * i, px_le32(s + 4 * i));
    }
}

void dsp_px_src_0565_0565_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 2U;
        unsigned char *d = dst + (px_size)y * dst_stride * 2U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned v = px_le16(s + 2 * i);
            d[2 * i] = (unsigned char)v;
            d[2 * i + 1] = (unsigned char)(v >> 8);
        }
    }
}

void dsp_px_src_8_8_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                      const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride;
        unsigned char *d = dst + (px_size)y * dst_stride;
        for (unsigned i = 0; i < w; ++i)
            d[i] = s[i];
    }
}

void dsp_px_src_n_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                         unsigned color)
{
    unsigned char *dst = dstp;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i)
            px_store_le32(d + 4 * i, color);
    }
}

void dsp_px_src_n_0565_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                         unsigned color)
{
    unsigned char *dst = dstp;
    color &= 0xFFFFU;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 2U;
        for (unsigned i = 0; i < w; ++i) {
            d[2 * i] = (unsigned char)color;
            d[2 * i + 1] = (unsigned char)(color >> 8);
        }
    }
}

void dsp_px_src_n_8_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                      unsigned color)
{
    unsigned char *dst = dstp;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride;
        for (unsigned i = 0; i < w; ++i)
            d[i] = (unsigned char)color;
    }
}

void dsp_px_src_x888_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            const void *srcp, unsigned src_stride)
{
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i)
            px_store_le32(d + 4 * i, px_le32(s + 4 * i) | 0xFF000000U);
    }
}

void dsp_px_over_8888_n_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                               const void *srcp, unsigned src_stride, unsigned mask_color)
{
    /* pixman combine_over_u with a solid mask: the mask alpha byte scales
     * the source, the destination is scaled by 255 minus the masked alpha. */
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    unsigned m = mask_color >> 24;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned v = px_le32(s + 4 * i);
            unsigned sa = px_mul_round(v >> 24, m);
            unsigned ia = 255U - sa;
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_sat8(
                    px_mul_round(v >> (8 * j) & 255U, m) +
                    px_mul_round(d[4 * i + j], ia));
        }
    }
}

void dsp_px_over_n_8_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                            unsigned color, unsigned color_stride,
                            const void *maskp, unsigned mask_stride)
{
    /* pixman fast_composite_over_n_8_8888: alpha-only mask scales both the
     * source bytes and (through its alpha) the destination multiplier. */
    unsigned char *dst = dstp;
    const unsigned char *mask = maskp;
    (void)color_stride;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        const unsigned char *m = mask + (px_size)y * mask_stride;
        for (unsigned i = 0; i < w; ++i) {
            unsigned mb = m[i];
            unsigned sa = px_mul_round(color >> 24, mb);
            unsigned ia = 255U - sa;
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_sat8(
                    px_mul_round(color >> (8 * j) & 255U, mb) +
                    px_mul_round(d[4 * i + j], ia));
        }
    }
}

void dsp_px_over_reverse_n_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                                  unsigned color)
{
    /* pixman combine_over_reverse_u: result = dst + src * (1 - dst_alpha).
     * dst == 0 and opaque dst fall out of the formula exactly. */
    unsigned char *dst = dstp;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned ia = d[4 * i + 3] ^ 255U;   /* 255 - dst_alpha */
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_sat8(
                    d[4 * i + j] + px_mul_round(color >> (8 * j) & 255U, ia));
        }
    }
}

void dsp_px_over_white_8888_8888_ca_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                                      unsigned color, unsigned color_stride,
                                      const void *maskp, unsigned mask_stride)
{
    /* pixman fast_composite_over_n_8888_8888_ca with a white source: per
     * lane dst = sat8(mask_lane + mul_round(dst_lane, 255 - mask_lane));
     * ma == 0 and ma == 0xFFFFFFFF are exact identities of the formula. */
    unsigned char *dst = dstp;
    const unsigned char *mask = maskp;
    (void)color;
    (void)color_stride;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        const unsigned char *m = mask + (px_size)y * mask_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned ma = px_le32(m + 4 * i);
            for (unsigned j = 0; j < 4; ++j) {
                unsigned lane = ma >> (8 * j) & 255U;
                d[4 * i + j] = (unsigned char)px_sat8(
                    lane + px_mul_round(d[4 * i + j], 255U - lane));
            }
        }
    }
}

void dsp_px_over_n_8888_8888_ca_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                                  unsigned color, unsigned color_stride,
                                  const void *maskp, unsigned mask_stride)
{
    /* pixman fast_composite_over_n_8888_8888_ca (also covers, by exact
     * identity, its ma == 0 / ma == 0xFFFFFFFF / opaque-source branches). */
    unsigned char *dst = dstp;
    const unsigned char *mask = maskp;
    (void)color_stride;
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        const unsigned char *m = mask + (px_size)y * mask_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned ma = px_le32(m + 4 * i);
            unsigned src_a = color >> 24;
            for (unsigned j = 0; j < 4; ++j) {
                unsigned lane = ma >> (8 * j) & 255U;
                unsigned se = px_mul_round(color >> (8 * j) & 255U, lane);
                unsigned ia = 255U - px_mul_round(lane, src_a);
                d[4 * i + j] = (unsigned char)px_sat8(
                    se + px_mul_round(d[4 * i + j], ia));
            }
        }
    }
}

void dsp_px_in_reverse_8888_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                                   const void *srcp, unsigned src_stride)
{
    /* pixman combine_in_reverse_u: dst scaled by the source alpha byte
     * only (the kernel reads src bytes at offsets 3, 7, 11, ...). */
    unsigned char *dst = dstp;
    const unsigned char *src = srcp;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char *s = src + (px_size)y * src_stride * 4U;
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i) {
            unsigned a = s[4 * i + 3];
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_mul_round(d[4 * i + j], a);
        }
    }
}

void dsp_px_over_n_8888_c(unsigned w, unsigned h, void *dstp, unsigned dst_stride,
                          unsigned color)
{
    /* pixman combine_over_u on a solid source: a == 255 (transparent
     * color) is an exact identity, so no branch mirrors upstream's none. */
    unsigned char *dst = dstp;
    unsigned ia = 255U - (color >> 24);
    for (unsigned y = 0; y < h; ++y) {
        unsigned char *d = dst + (px_size)y * dst_stride * 4U;
        for (unsigned i = 0; i < w; ++i)
            for (unsigned j = 0; j < 4; ++j)
                d[4 * i + j] = (unsigned char)px_sat8(
                    (color >> (8 * j) & 255U) +
                    px_mul_round(d[4 * i + j], ia));
    }
}
