/* Stage 1.2j-3: project color deconverter for the vendored IJG libjpeg 9f.
 *
 * This module REPLACES the vendored jdcolor.c at build level (jdcolor.c is
 * not vendored into research/vendor/jpeg/; see the README there). jdmaster.c
 * references jinit_color_deconverter() by name, so this file provides it
 * with the library's own internal contract (struct jpeg_color_deconverter,
 * jpegint.h): set cinfo->out_color_components / output_components and
 * install a color_convert callback, called after upsampling with
 * noninterleaved full-resolution component rows.
 *
 * Output formats (JPEG_OUT_* from research/jpeg_api.h, chosen per decode
 * through jpeg_out_set_format before jpeg_start_decompress):
 *   RGB565   - 2 bytes/pixel, one little-endian halfword (r5 g6 b5);
 *              the screen-facing format, half the bytes of RGBA8888
 *   RGB888   - 3 bytes/pixel
 *   RGBA8888 - 4 bytes/pixel, opaque alpha
 *   GRAY     - 1 byte/pixel luminance only (libjpeg JCS_GRAYSCALE path:
 *              chroma planes are not even decoded, which is what makes it
 *              the no-conversion baseline in the hook measurements)
 *
 * Math: the standard fixed-point ITU-R BT.601-7 mapping, per the equations
 * documented in the IJG sources and ITU-T T.871,
 *   R = Y + 1.402*(Cr-128), G = Y - 0.344136286*(Cb-128) - 0.714136286*(Cr-128),
 *   B = Y + 1.772*(Cb-128),
 * constants scaled by 2^16 with rounding, chroma contributions
 * precomputed per-value into 256-entry tables (no multiply in the inner
 * loop), final clamping through cinfo->sample_range_limit exactly as the
 * library's table contract expects (prepare_range_limit_table in
 * jdmaster.c ran before this init; the table tolerates the +/-179
 * chroma offsets).
 *
 * Supported source spaces: YCbCr (all formats), GRAYSCALE (all formats),
 * RGB (all formats, GRAY via the weighted luminance equation). CMYK, YCCK
 * and the big-gamut spaces are refused with JERR_CONVERSION_NOTIMPL (the
 * decoder fails cleanly with a diagnosable message code).
 */
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jpeg_api.h"

#if RANGE_BITS < 2
Sorry, this code requires 2 or more range extension bits.
#endif

int jpeg_out_format = JPEG_OUT_RGB565;

void jpeg_out_set_format(int fmt)
{
    jpeg_out_format = fmt;
}

typedef struct {
    struct jpeg_color_deconverter pub;
    int fmt;                    /* JPEG_OUT_* */
    int *Cr_r_tab;              /* Cr -> R contribution */
    int *Cb_b_tab;              /* Cb -> B contribution */
    INT32 *Cr_g_tab;            /* scaled-up Cr -> G contribution */
    INT32 *Cb_g_tab;            /* scaled-up Cb -> G contribution */
} jpegout_deconverter;

typedef jpegout_deconverter *jpegout_ptr;

#define SCALEBITS 16
#define ONE_HALF  ((INT32) 1 << (SCALEBITS - 1))
#define FIX(x)    ((INT32) ((x) * (1L << SCALEBITS) + 0.5))

#ifdef JPEG_FREESTANDING
int jpeg_table_reference;

METHODDEF(void)
ycc_rgb565_armv6(j_decompress_ptr cinfo, JSAMPIMAGE src, JDIMENSION row,
                  JSAMPARRAY dst, int count)
{
    while (count-- > 0) {
        jpeg565_armv6(*dst++, src[0][row], src[1][row], src[2][row],
                      cinfo->output_width);
        row++;
    }
}
#endif

/* ---------- YCbCr -> packed RGB, the screen path ---------- */

METHODDEF(void)
ycc_rgb565_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                   JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    jpegout_ptr cconvert = (jpegout_ptr) cinfo->cconvert;
    register int y, cb, cr, r, g, b, hw;
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;
    register JSAMPLE *range_limit = cinfo->sample_range_limit;
    register int *Crrtab = cconvert->Cr_r_tab;
    register int *Cbbtab = cconvert->Cb_b_tab;
    register INT32 *Crgtab = cconvert->Cr_g_tab;
    register INT32 *Cbgtab = cconvert->Cb_g_tab;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            y = GETJSAMPLE(inptr0[col]);
            cb = GETJSAMPLE(inptr1[col]);
            cr = GETJSAMPLE(inptr2[col]);
            r = range_limit[y + Crrtab[cr]];
            g = range_limit[y + (int) RIGHT_SHIFT(Cbgtab[cb] + Crgtab[cr],
                                                  SCALEBITS)];
            b = range_limit[y + Cbbtab[cb]];
            hw = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
            /* Little-endian halfword store, byte-wise for alignment safety. */
            outptr[0] = (JSAMPLE) (hw & 0xFF);
            outptr[1] = (JSAMPLE) (hw >> 8);
            outptr += 2;
        }
    }
}

METHODDEF(void)
ycc_rgb888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                   JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    jpegout_ptr cconvert = (jpegout_ptr) cinfo->cconvert;
    register int y, cb, cr;
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;
    register JSAMPLE *range_limit = cinfo->sample_range_limit;
    register int *Crrtab = cconvert->Cr_r_tab;
    register int *Cbbtab = cconvert->Cb_b_tab;
    register INT32 *Crgtab = cconvert->Cr_g_tab;
    register INT32 *Cbgtab = cconvert->Cb_g_tab;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            y = GETJSAMPLE(inptr0[col]);
            cb = GETJSAMPLE(inptr1[col]);
            cr = GETJSAMPLE(inptr2[col]);
            outptr[0] = range_limit[y + Crrtab[cr]];
            outptr[1] = range_limit[y + (int) RIGHT_SHIFT(
                                        Cbgtab[cb] + Crgtab[cr], SCALEBITS)];
            outptr[2] = range_limit[y + Cbbtab[cb]];
            outptr += 3;
        }
    }
}

METHODDEF(void)
ycc_rgba8888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                     JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    jpegout_ptr cconvert = (jpegout_ptr) cinfo->cconvert;
    register int y, cb, cr;
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;
    register JSAMPLE *range_limit = cinfo->sample_range_limit;
    register int *Crrtab = cconvert->Cr_r_tab;
    register int *Cbbtab = cconvert->Cb_b_tab;
    register INT32 *Crgtab = cconvert->Cr_g_tab;
    register INT32 *Cbgtab = cconvert->Cb_g_tab;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            y = GETJSAMPLE(inptr0[col]);
            cb = GETJSAMPLE(inptr1[col]);
            cr = GETJSAMPLE(inptr2[col]);
            outptr[0] = range_limit[y + Crrtab[cr]];
            outptr[1] = range_limit[y + (int) RIGHT_SHIFT(
                                        Cbgtab[cb] + Crgtab[cr], SCALEBITS)];
            outptr[2] = range_limit[y + Cbbtab[cb]];
            outptr[3] = (JSAMPLE) 255;      /* opaque */
            outptr += 4;
        }
    }
}

/* ---------- Grayscale source -> packed RGB ---------- */

METHODDEF(void)
gray_rgb565_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                    JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register int v, hw;
    register JSAMPROW outptr, inptr;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr = input_buf[0][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            v = GETJSAMPLE(inptr[col]);
            hw = ((v >> 3) << 11) | ((v >> 2) << 5) | (v >> 3);
            outptr[0] = (JSAMPLE) (hw & 0xFF);
            outptr[1] = (JSAMPLE) (hw >> 8);
            outptr += 2;
        }
    }
}

METHODDEF(void)
gray_rgb888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                    JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register JSAMPROW outptr, inptr;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr = input_buf[0][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            outptr[0] = outptr[1] = outptr[2] = inptr[col];
            outptr += 3;
        }
    }
}

METHODDEF(void)
gray_rgba8888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                      JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register JSAMPROW outptr, inptr;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr = input_buf[0][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            outptr[0] = outptr[1] = outptr[2] = inptr[col];
            outptr[3] = (JSAMPLE) 255;
            outptr += 4;
        }
    }
}

/* ---------- Luminance-only output: pure plane copy ---------- */

METHODDEF(void)
grayscale_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                  JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register JSAMPROW inptr, outptr;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr = input_buf[0][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++)
            outptr[col] = inptr[col];
    }
}

/* ---------- RGB source ---------- */

METHODDEF(void)
rgb_rgb888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                   JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            outptr[0] = inptr0[col];
            outptr[1] = inptr1[col];
            outptr[2] = inptr2[col];
            outptr += 3;
        }
    }
}

METHODDEF(void)
rgb_rgb565_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                   JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register int r, g, b, hw;
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            r = GETJSAMPLE(inptr0[col]);
            g = GETJSAMPLE(inptr1[col]);
            b = GETJSAMPLE(inptr2[col]);
            hw = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
            outptr[0] = (JSAMPLE) (hw & 0xFF);
            outptr[1] = (JSAMPLE) (hw >> 8);
            outptr += 2;
        }
    }
}

METHODDEF(void)
rgb_rgba8888_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                     JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            outptr[0] = inptr0[col];
            outptr[1] = inptr1[col];
            outptr[2] = inptr2[col];
            outptr[3] = (JSAMPLE) 255;
            outptr += 4;
        }
    }
}

/* Weighted luminance of an RGB source (the standard 0.299/0.587/0.114
 * equation), for JPEG_OUT_GRAY output from an RGB-encoded file. */
METHODDEF(void)
rgb_gray_convert(j_decompress_ptr cinfo, JSAMPIMAGE input_buf,
                 JDIMENSION input_row, JSAMPARRAY output_buf, int num_rows)
{
    register int r, g, b;
    register INT32 y;
    register JSAMPROW outptr, inptr0, inptr1, inptr2;
    register JDIMENSION col;
    JDIMENSION num_cols = cinfo->output_width;

    while (--num_rows >= 0) {
        inptr0 = input_buf[0][input_row];
        inptr1 = input_buf[1][input_row];
        inptr2 = input_buf[2][input_row];
        input_row++;
        outptr = *output_buf++;
        for (col = 0; col < num_cols; col++) {
            r = GETJSAMPLE(inptr0[col]);
            g = GETJSAMPLE(inptr1[col]);
            b = GETJSAMPLE(inptr2[col]);
            y = (INT32) (FIX(0.299) * r + FIX(0.587) * g + FIX(0.114) * b
                         + ONE_HALF) >> SCALEBITS;
            if (y < 0) y = 0;
            if (y > 255) y = 255;
            outptr[col] = (JSAMPLE) y;
        }
    }
}

/* ---------- Table construction and converter selection ---------- */

LOCAL(void)
build_ycc_rgb_table(j_decompress_ptr cinfo)
{
    jpegout_ptr cconvert = (jpegout_ptr) cinfo->cconvert;
    int i;
    INT32 x;

    cconvert->Cr_r_tab = (int *) (*cinfo->mem->alloc_small)
        ((j_common_ptr) cinfo, JPOOL_IMAGE, (MAXJSAMPLE + 1) * SIZEOF(int));
    cconvert->Cb_b_tab = (int *) (*cinfo->mem->alloc_small)
        ((j_common_ptr) cinfo, JPOOL_IMAGE, (MAXJSAMPLE + 1) * SIZEOF(int));
    cconvert->Cr_g_tab = (INT32 *) (*cinfo->mem->alloc_small)
        ((j_common_ptr) cinfo, JPOOL_IMAGE, (MAXJSAMPLE + 1) * SIZEOF(INT32));
    cconvert->Cb_g_tab = (INT32 *) (*cinfo->mem->alloc_small)
        ((j_common_ptr) cinfo, JPOOL_IMAGE, (MAXJSAMPLE + 1) * SIZEOF(INT32));

    for (i = 0, x = -CENTERJSAMPLE; i <= MAXJSAMPLE; i++, x++) {
        /* i is the input sample 0..MAXJSAMPLE; the chroma value is x. */
        cconvert->Cr_r_tab[i] = (int) DESCALE(FIX(1.402) * x, SCALEBITS);
        cconvert->Cb_b_tab[i] = (int) DESCALE(FIX(1.772) * x, SCALEBITS);
        cconvert->Cr_g_tab[i] = (-FIX(0.714136286)) * x;
        cconvert->Cb_g_tab[i] = (-FIX(0.344136286)) * x + ONE_HALF;
    }
}

/* jdmaster.c calls cconvert->start_pass on every output pass; the tables
 * are built once at init, so the per-pass hook is a no-op. */
METHODDEF(void)
start_pass_dcolor(j_decompress_ptr cinfo)
{
    (void) cinfo;
}

GLOBAL(void)
jinit_color_deconverter(j_decompress_ptr cinfo)
{
    jpegout_ptr cconvert;
    int fmt = jpeg_out_format;

    cconvert = (jpegout_ptr) (*cinfo->mem->alloc_small)
        ((j_common_ptr) cinfo, JPOOL_IMAGE, SIZEOF(jpegout_deconverter));
    cinfo->cconvert = (struct jpeg_color_deconverter *) cconvert;
    cconvert->pub.start_pass = start_pass_dcolor;
    cconvert->fmt = fmt;

    if (fmt == JPEG_OUT_GRAY) {
        /* jdinput initially requests every plane. Skip chroma IDCT and
         * upsampling for YCbCr luminance output only. */
        if (cinfo->jpeg_color_space == JCS_YCbCr) {
            cinfo->comp_info[1].component_needed = FALSE;
            cinfo->comp_info[2].component_needed = FALSE;
        }
        if (cinfo->jpeg_color_space == JCS_GRAYSCALE ||
            cinfo->jpeg_color_space == JCS_YCbCr) {
            cconvert->pub.color_convert = grayscale_convert;
            cinfo->out_color_components = 1;
        } else if (cinfo->jpeg_color_space == JCS_RGB) {
            cconvert->pub.color_convert = rgb_gray_convert;
            cinfo->out_color_components = 1;
        } else
            ERREXIT1(cinfo, JERR_CONVERSION_NOTIMPL, cinfo->jpeg_color_space);
    } else {
        int pixels;
        switch (fmt) {
        case JPEG_OUT_RGB565:   pixels = 2; break;
        case JPEG_OUT_RGB888:   pixels = 3; break;
        case JPEG_OUT_RGBA8888: pixels = 4; break;
        default:
            ERREXIT1(cinfo, JERR_CONVERSION_NOTIMPL, fmt);
            return;
        }
        switch (cinfo->jpeg_color_space) {
        case JCS_GRAYSCALE:
            cconvert->pub.color_convert =
                pixels == 2 ? gray_rgb565_convert :
                pixels == 3 ? gray_rgb888_convert : gray_rgba8888_convert;
            break;
        case JCS_YCbCr:
#ifdef JPEG_FREESTANDING
            if (pixels == 2 && !jpeg_table_reference) {
                cconvert->pub.color_convert = ycc_rgb565_armv6;
                break;
            }
#endif
            build_ycc_rgb_table(cinfo);
            cconvert->pub.color_convert =
                pixels == 2 ? ycc_rgb565_convert :
                pixels == 3 ? ycc_rgb888_convert : ycc_rgba8888_convert;
            break;
        case JCS_RGB:
            cconvert->pub.color_convert =
                pixels == 2 ? rgb_rgb565_convert :
                pixels == 3 ? rgb_rgb888_convert : rgb_rgba8888_convert;
            break;
        default:
            ERREXIT1(cinfo, JERR_CONVERSION_NOTIMPL, cinfo->jpeg_color_space);
            return;
        }
        cinfo->out_color_components = pixels;
    }

    cinfo->output_components = cinfo->out_color_components;
}
