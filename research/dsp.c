#include "dsp.h"

_Static_assert(sizeof(unsigned) == 4 && sizeof(short) == 2, "kernel lane widths");

static unsigned blend(unsigned fg, unsigned bg, unsigned alpha)
{
    unsigned x = fg * alpha + bg * (255U - alpha) + 128U;
    return (x + (x >> 8)) >> 8;
}

dsp_u32 dsp_sad8_c(const unsigned char *a, const unsigned char *b, dsp_size n)
{
    dsp_u32 sum = 0;
    for (dsp_size i = 0; i < n; ++i) {
        unsigned x = a[i], y = b[i];
        sum += x > y ? x - y : y - x;
    }
    return sum;
}

/* may_alias is needed only for the aligned intrinsic path, not the C reference. */
typedef unsigned int packed4 __attribute__((may_alias));

dsp_u32 dsp_sad8_intrinsic(const unsigned char *a, const unsigned char *b, dsp_size n)
{
    dsp_u32 sum = 0;
    if (!(((__UINTPTR_TYPE__)a | (__UINTPTR_TYPE__)b) & 3U)) {
        while (n >= 4) {
            sum += __builtin_arm_usad8(*(const packed4 *)a, *(const packed4 *)b);
            a += 4;
            b += 4;
            n -= 4;
        }
    }
    return sum + dsp_sad8_c(a, b, n);
}

void *dsp_swap_rb_c(unsigned char *dst, const unsigned char *src, dsp_size n)
{
    unsigned char *p = dst;
    while (n--) {
        unsigned char r = src[0], g = src[1], b = src[2], a = src[3];
        p[0] = b; p[1] = g; p[2] = r; p[3] = a;
        p += 4; src += 4;
    }
    return dst;
}

dsp_u32 dsp_dot16_c(const short *a, const short *b, dsp_size n)
{
    dsp_u32 sum = 0;
    for (dsp_size i = 0; i < n; ++i) sum += (dsp_u32)(a[i] * b[i]);
    return sum;
}

void *dsp_rgb565_c(unsigned char *dst, const unsigned char *src, dsp_size n)
{
    unsigned char *p = dst;
    while (n--) {
        unsigned x = src[0] | (unsigned)src[1] << 8;
        unsigned r = x >> 11, g = (x >> 5) & 63U, b = x & 31U;
        p[0] = (unsigned char)((r << 3) | (r >> 2));
        p[1] = (unsigned char)((g << 2) | (g >> 4));
        p[2] = (unsigned char)((b << 3) | (b >> 2));
        p[3] = 255;
        p += 4; src += 2;
    }
    return dst;
}

void *dsp_sat8_c(unsigned char *dst, const unsigned char *a, const unsigned char *b, dsp_size n)
{
    for (dsp_size i = 0; i < n; ++i) {
        unsigned value = a[i] + b[i];
        dst[i] = (unsigned char)(value > 255 ? 255 : value);
    }
    return dst;
}

void *dsp_blend_rgba_c(unsigned char *dst, const unsigned char *fg,
                       const unsigned char *bg, dsp_size pixels, unsigned alpha)
{
    alpha &= 255U;
    for (dsp_size i = 0; i < pixels * 4U; ++i)
        dst[i] = (unsigned char)blend(fg[i], bg[i], alpha);
    return dst;
}
