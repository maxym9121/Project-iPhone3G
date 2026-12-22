#include "dspvfp_px.h"

/* Project-own C references for the ported pixman ARMv6 kernels. Every
 * access is byte-wise so the references stay correct for unaligned
 * buffers, mirroring what the A32 kernels accept (ARMv6 unaligned
 * word/halfword loads and stores). */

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
