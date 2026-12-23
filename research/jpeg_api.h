/* Stage 1.2j-3: shared freestanding decode API over the vendored IJG
 * libjpeg 9f. One header for the guest diagnostic (diagnostics/JpegTest.c),
 * the host benchmark (research/jpeg_bench.c) and the test collector; the
 * decode core itself is research/jpeg_decode.c so guest and host run the
 * identical call sequence over the identical vendored sources. All sizes
 * are plain unsigned (32-bit) for identical host/guest semantics.
 *
 * Output formats: pixel formats are the project's screen-facing choices
 * (RGB565 is half the bytes of RGBA8888 for the 320x480 panel). RGB565 is
 * stored as one little-endian halfword per pixel: bits 15..11 red,
 * 10..5 green, 4..0 blue, computed from the standard fixed-point ITU-R
 * BT.601 YCbCr mapping (research/jpeg_colorout.c). JPEG_OUT_GRAY returns
 * the luminance plane directly (libjpeg JCS_GRAYSCALE path: chroma planes
 * are not decoded, making it the no-conversion baseline for hooks).
 */
#ifndef JPEG_API_H
#define JPEG_API_H

#define JPEG_OUT_RGB565   0
#define JPEG_OUT_RGB888   1
#define JPEG_OUT_RGBA8888 2
#define JPEG_OUT_GRAY     3

/* Bytes per pixel of each output format. */
unsigned jpeg_format_pixels(int fmt);

/* Select the output format for the next decode (read by the color
 * deconverter at jpeg_start_decompress). */
void jpeg_out_set_format(int fmt);

/* Memory data source (research/jpeg_srcmem.c); called by the decode core
 * after jpeg_create_decompress. j_decompress_ptr in jpeglib.h terms. */
struct jpeg_decompress_struct;
void jpeg_memsrc_init(struct jpeg_decompress_struct *cinfo,
                      const unsigned char *data, unsigned long size);

/* Decode one JPEG held in memory.
 *
 *   data,size   - JPEG stream (already fully in memory)
 *   fmt         - JPEG_OUT_* above
 *   scale_denom - 1 (full), 2, 4 or 8 (scaled DCT, libjpeg mechanism)
 *   rows        - caller strip buffer
 *   out_cap     - capacity of `rows` in bytes
 *   max_rows    - rows per jpeg_read_scanlines call, 1..JPEG_MAX_STRIP_ROWS;
 *                 decoding is strictly line-by-line. Strips use 32; for a
 *                 single full-size buffer pass the image height and a
 *                 capacity that fits it.
 *   row_stride  - returns the bytes-per-row actually used (also the CRC
 *                 granularity: the CRC runs over every row as it is
 *                 produced, so the CRC is independent of the strip height
 *                 and strip == full decode byte for byte)
 *
 * Outputs: on success *out_crc holds the CRC32 (poly 0xEDB88320 reflected,
 * init/xorout 0xFFFFFFFF) over the whole output image, *out_width/
 * *out_height the decoded dimensions after scaling, *pool_peak the peak
 * bytes of the decode arena (research/jpeg_mempool.c). On failure
 * *err_code holds the libjpeg message code (decoder errors) or 0.
 *
 * Returns 0 on success, negative on failure:
 *   -1 decoder error (see *err_code)
 *   -2 caller strip buffer too small for one strip (*row_stride = needed
 *      bytes per row)
 *   -3 bad arguments (null pointers, max_rows out of range)
 *   -4 unsupported scale_denom or format
 */
int jpeg_decode_mem(const unsigned char *data, unsigned size, int fmt,
                    int scale_denom, unsigned char *rows, unsigned out_cap,
                    unsigned max_rows, unsigned *row_stride, unsigned *out_crc,
                    unsigned *out_width, unsigned *out_height,
                    unsigned *pool_peak, unsigned *err_code);

#ifdef JPEG_FREESTANDING
/* Nonzero selects the table-based RGB565 reference for comparison. */
extern int jpeg_table_reference;
void jpeg565_armv6(unsigned char *dst, const unsigned char *y,
                   const unsigned char *cb, const unsigned char *cr, unsigned width);
#endif

/* Arena controls (research/jpeg_mempool.c): reset drops all allocations
 * (clearing the peak mark), peak reports the high-water mark, cap the pool
 * capacity the binary was built with. */
void jpeg_pool_reset(void);
unsigned long jpeg_pool_peak(void);
unsigned long jpeg_pool_cap(void);

/* CRC32 (poly 0xEDB88320 reflected, init/xorout 0xFFFFFFFF) over n bytes;
 * pass the previous result to continue a stream. */
unsigned jpeg_crc32(unsigned crc, const unsigned char *p, unsigned n);

/* Rows-per-batch limit of the internal row-pointer table (one
 * jpeg_read_scanlines call). Strips use 32; a full-buffer decode passes
 * the image height, so the table covers the JPEG height maximum the
 * project benchmarks need (up to 4000x3000). */
#ifdef JPEG_FREESTANDING
#define JPEG_MAX_STRIP_ROWS 128
#else
#define JPEG_MAX_STRIP_ROWS 4096
#endif

#endif /* JPEG_API_H */
