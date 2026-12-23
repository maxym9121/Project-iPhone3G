/* Stage 1.2j-3: the one decode call sequence shared by the guest
 * diagnostic and the host benchmark. Everything downstream of this file is
 * vendored IJG libjpeg 9f plus the external shims (memory pool, color
 * deconverter, memory source, setjmp/longjmp); keeping the sequence here
 * guarantees the guest and the host benchmark run identical settings, so
 * the CRC gates pin guest == host byte for byte.
 *
 * Settings pinned here for all decodes: dct_method = JDCT_ISLOW, scale =
 * 1/scale_denom with scale_num = 1, do_fancy_upsampling and block
 * smoothing at library defaults, buffered-image mode off, no quantization
 * (all integer paths only - no float IDCT - so results are identical on
 * ARMv6 and x86-64 by construction, and the CRC gates prove it).
 *
 * Memory discipline: the arena is reset before each decode and the peak
 * watermark reported after destroy; the output is consumed strictly in
 * strips of at most max_rows rows, so full-image buffers are never
 * required (proved by strip == full CRC equality). */
#include "jinclude.h"
#include "jpeglib.h"
#include "jerror.h"
#include "jpeg_sjlj.h"
#include "jpeg_api.h"

/* Static decode context: one decode at a time by design (single-threaded
 * guest and benchmark); on the stack this would be several hundred bytes
 * per frame in the diagnostic probes. */
static struct jpeg_decompress_struct jpeg_ctx;
static struct jpeg_error_mgr jpeg_err;
static jpeg_jmp_buf jpeg_jb;
static unsigned jpeg_last_msg_code;
static JSAMPROW jpeg_rows_tbl[JPEG_MAX_STRIP_ROWS];

unsigned jpeg_format_pixels(int fmt)
{
    switch (fmt) {
    case JPEG_OUT_RGB565:   return 2;
    case JPEG_OUT_RGB888:   return 3;
    case JPEG_OUT_RGBA8888: return 4;
    case JPEG_OUT_GRAY:     return 1;
    default:                return 0;
    }
}

/* CRC32, reflected poly 0xEDB88320; running continuation form. */
static unsigned jpeg_crc32_run(unsigned crc, const unsigned char *p,
                               unsigned n)
{
    /* 64-byte lookup table, two dependent reads per byte. Keep the
     * validation cost identical in both guest RGB565 paths. */
    static const unsigned nibble[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu
    };
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ nibble[crc & 15u];
        crc = (crc >> 4) ^ nibble[crc & 15u];
    }
    return ~crc;
}

unsigned jpeg_crc32(unsigned crc, const unsigned char *p, unsigned n)
{
    return jpeg_crc32_run(crc, p, n);
}

static void jpeg_decode_error_exit(j_common_ptr cinfo)
{
    /* libjpeg contract: error_exit must not return. Record the message
     * code for diagnosis, then unwind to the decode call via longjmp. */
    jpeg_last_msg_code = (unsigned) cinfo->err->msg_code;
    jpeg_longjmp(jpeg_jb, 1);
}

int jpeg_decode_mem(const unsigned char *data, unsigned size, int fmt,
                    int scale_denom, unsigned char *rows, unsigned out_cap,
                    unsigned max_rows, unsigned *row_stride, unsigned *out_crc,
                    unsigned *out_width, unsigned *out_height,
                    unsigned *pool_peak, unsigned *err_code)
{
    unsigned px, stride, need, crc = 0, produced = 0;
    int rc = -1;

    if (err_code) *err_code = 0;
    if (row_stride) *row_stride = 0;
    if (out_crc) *out_crc = 0;
    if (out_width) *out_width = 0;
    if (out_height) *out_height = 0;
    if (pool_peak) *pool_peak = 0;

    if (!data || !size || !rows || !row_stride || !out_crc || !out_width ||
        !out_height || !pool_peak || !err_code || max_rows == 0 ||
        max_rows > JPEG_MAX_STRIP_ROWS)
        return -3;
    px = jpeg_format_pixels(fmt);
    if (!px || (scale_denom != 1 && scale_denom != 2 && scale_denom != 4 &&
                scale_denom != 8))
        return -4;

    jpeg_pool_reset();
    jpeg_last_msg_code = 0;

    jpeg_ctx.err = jpeg_std_error(&jpeg_err);
    jpeg_err.error_exit = jpeg_decode_error_exit;
    /* All decoder errors unwind here (setjmp/longjmp is a libjpeg
     * requirement; guest uses research/jpeg_sjlj.s, host the C library). */
    if (jpeg_setjmp(jpeg_jb)) {
        jpeg_destroy_decompress(&jpeg_ctx);
        if (err_code) *err_code = jpeg_last_msg_code;
        rc = -1;
        goto finish_early;
    }

    jpeg_create_decompress(&jpeg_ctx);
    jpeg_memsrc_init(&jpeg_ctx, data, size);
    jpeg_read_header(&jpeg_ctx, TRUE);
    jpeg_ctx.dct_method = JDCT_ISLOW;
    jpeg_ctx.scale_num = 1;
    jpeg_ctx.scale_denom = scale_denom;
    if (fmt == JPEG_OUT_GRAY) {
        jpeg_ctx.out_color_space = JCS_GRAYSCALE;
    } else {
        /* Custom formats go through our color deconverter; JCS_UNKNOWN
         * keeps the library off the merged-upsample path (which only
         * serves its built-in RGB layouts). */
        jpeg_ctx.out_color_space = JCS_UNKNOWN;
    }
    jpeg_out_set_format(fmt);

    jpeg_start_decompress(&jpeg_ctx);
    stride = (unsigned) jpeg_ctx.output_width * px;
    if (max_rows > jpeg_ctx.output_height) max_rows = jpeg_ctx.output_height;
    need = stride * max_rows;
    if (!stride || stride / px != (unsigned) jpeg_ctx.output_width || need / stride < max_rows ||
        need > out_cap) {
        /* One strip must fit; report the row width needed. */
        if (row_stride) *row_stride = stride;
        jpeg_abort_decompress(&jpeg_ctx);
        jpeg_destroy_decompress(&jpeg_ctx);
        rc = -2;
        goto finish_early;
    }
    if (row_stride) *row_stride = stride;
    if (out_width) *out_width = (unsigned) jpeg_ctx.output_width;
    if (out_height) *out_height = (unsigned) jpeg_ctx.output_height;

    /* The strip owns a fixed array of pointers. A short read only
     * advances its start, without rebuilding all remaining rows. */
    for (unsigned i = 0; i < max_rows; i++)
        jpeg_rows_tbl[i] = rows + (unsigned long)i * stride;
    while (jpeg_ctx.output_scanline < jpeg_ctx.output_height) {
        unsigned want = jpeg_ctx.output_height - jpeg_ctx.output_scanline;
        JDIMENSION got;
        /* A scanline call may return fewer rows than requested. Fill
         * the rest of the same strip before reusing its storage. */
        unsigned offset = produced % max_rows;
        if (want > max_rows - offset)
            want = max_rows - offset;
        got = jpeg_read_scanlines(&jpeg_ctx, jpeg_rows_tbl + offset, (JDIMENSION) want);
        if (got == 0)
            break;
        crc = jpeg_crc32_run(crc, jpeg_rows_tbl[offset], got * stride);
        produced += got;
    }
    if (produced == jpeg_ctx.output_height) {
        jpeg_finish_decompress(&jpeg_ctx);
        rc = 0;
    } else {
        /* Rows stopped early: the source is unusable (a truncated stream
         * usually still decodes to garbage through the synthetic-EOI
         * path; a stall here is a hard error with msg_code kept). */
        rc = -1;
    }
    jpeg_destroy_decompress(&jpeg_ctx);

finish_early:
    if (out_crc) *out_crc = rc == 0 ? crc : 0;
    if (pool_peak) *pool_peak = jpeg_pool_peak();
    return rc;
}
