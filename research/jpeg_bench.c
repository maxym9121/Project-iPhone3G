/* Stage 1.2j-3: host-side (PC) corpus generator, correctness gates and
 * benchmark for the vendored IJG libjpeg 9f build. PC reference only --
 * NOT a measurement of the physical iPhone 3G.
 *
 * Deterministic corpus: synthetic images (gradient / LCG noise / checker
 * bands, fixed seed) are encoded by the vendored encoder itself at fixed
 * settings (quality 85, ITU-R YCbCr, baseline or progressive, 4:2:0 or
 * 4:4:4), so the JPEG corpus is exactly reproducible from the same vendor
 * sources; sizes 320x240, 640x480, 1920x1080, 4000x3000 plus three small
 * guest-reference images. The decoder side is research/jpeg_decode.c -
 * the identical sequence the guest diagnostic runs - so guest CRC gates
 * pin guest == host byte for byte (all-integer decode paths on both).
 *
 * Gates before timing: full-buffer decode must equal a 32-row strip
 * decode CRC byte for byte (line-by-line decoding needs no full-image
 * buffer), a repeat decode must reproduce the CRC (determinism), a
 * corrupted stream must change the CRC or fail, and every decode stays
 * inside the arena watermark. Timings are QueryPerformanceCounter, PC
 * category; instruction hooks are a guest metric (native/tests_jpeg.py).
 *
 * Usage: jpeg_bench <corpus_dir>
 * Output lines:
 *   META,<key>,<value>          version, guest reference CRCs, errors
 *   BENCH,<label>,<scale>,<ms>,<pool_peak>,<out_bytes>,<crc>,<ok>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <setjmp.h>
#ifdef _WIN32
#include <windows.h>    /* first: basetsd/rpcndr fix INT32/boolean with jconfig */
#endif
#include "../research/jpeg_api.h"

/* the vendored libjpeg (public API + version strings) */
#include "jpeglib.h"
#include "jversion.h"

/* ---- compile-time knobs (set by research/collect_jpeg.py) ---- */
#ifndef JPEG_BENCH_POOL_BYTES
#define JPEG_BENCH_POOL_BYTES (64u * 1024u * 1024u)
#endif
#define POOL_BYTES JPEG_BENCH_POOL_BYTES

#define N_SIZES 4
static const unsigned SZ_W[N_SIZES] = { 320, 640, 1920, 4000 };
static const unsigned SZ_H[N_SIZES] = { 240, 480, 1080, 3000 };
static const char *SZ_NAME[N_SIZES] = { "320x240", "640x480", "1920x1080",
                                        "4000x3000" };

#define STRIP_ROWS 32

/* host-side buffers (the 4K full RGBA frame is the largest) */
static unsigned char src_rgb[4000u * 3000u * 3u];
static unsigned char full_out[4000u * 3000u * 4u];
static unsigned char scaled_out[500u * 375u * 4u];
static unsigned char strip_out[4000u * STRIP_ROWS * 4u];
static unsigned char file_buf[16u * 1024u * 1024u];
static unsigned char broken_buf[8192];
/* kept from the guest-reference loop for the corruption gate */
static unsigned char guest160_copy[8192];
static unsigned guest160_size;

static unsigned rng_state;

/* deterministic synthetic image: gradient / LCG noise / checker bands */
static void make_test_image(unsigned w, unsigned h, unsigned char *rgb)
{
    unsigned x, y, band, n = 0;
    for (y = 0; y < h; y++) {
        band = (y * 10u) / h;
        for (x = 0; x < w; x++) {
            unsigned r, g, b;
            switch (band % 5u) {
            case 0:
                r = (x * 255u) / (w > 1 ? w - 1 : 1);
                g = (x * 128u) / (w > 1 ? w - 1 : 1);
                b = 255u - r;
                break;
            case 1:
                r = (y * 255u) / (h > 1 ? h - 1 : 1);
                g = 200u;
                b = (y * 64u) / (h > 1 ? h - 1 : 1);
                break;
            case 2:
                rng_state = rng_state * 1664525u + 1013904223u;
                r = rng_state >> 24;
                rng_state = rng_state * 1664525u + 1013904223u;
                g = rng_state >> 24;
                rng_state = rng_state * 1664525u + 1013904223u;
                b = rng_state >> 24;
                break;
            case 3:
                r = ((x / 16u) ^ (y / 16u)) & 1u ? 230u : 25u;
                g = ((x / 16u) ^ (y / 16u)) & 1u ? 120u : 60u;
                b = ((x / 16u) ^ (y / 16u)) & 1u ? 15u : 200u;
                break;
            default:
                r = (unsigned char) (x + y);
                g = (unsigned char) (x * 2u);
                b = (unsigned char) (y * 3u);
                break;
            }
            rgb[n++] = (unsigned char) r;
            rgb[n++] = (unsigned char) g;
            rgb[n++] = (unsigned char) b;
        }
    }
}

static double now_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double) t.QuadPart * 1e9 / (double) f.QuadPart;
#else
    return (double) clock() * 1e9 / CLOCKS_PER_SEC;
#endif
}

/* encode one deterministic image to path with the fixed stage settings;
 * returns the file size (also buffered into file_buf) */
static unsigned encode_one(const char *path, unsigned w, unsigned h,
                           int progressive, int subs420)
{
    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;
    FILE *f;
    unsigned char *scanlines[16];
    jmp_buf jb;
    size_t got;

    jpeg_pool_reset();
    make_test_image(w, h, src_rgb);
    cinfo.err = jpeg_std_error(&jerr);
    if (setjmp(jb)) {
        jpeg_destroy_compress(&cinfo);
        fprintf(stderr, "encode failed: %s\n", path);
        exit(1);
    }
    jpeg_create_compress(&cinfo);
    f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
    jpeg_stdio_dest(&cinfo, f);
    /* the documented cjpeg pattern: source geometry + colorspace first */
    cinfo.input_components = 3;         /* our RGB test image */
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    cinfo.image_width = w;
    cinfo.image_height = h;
    jpeg_set_quality(&cinfo, 85, TRUE);
    jpeg_set_colorspace(&cinfo, JCS_YCbCr);
    cinfo.dct_method = JDCT_ISLOW;
    if (!subs420) {
        /* 4:4:4: every component full resolution; the JCS_YCbCr defaults
         * (2x2,1x1,1x1) are 4:2:0 */
        cinfo.comp_info[0].h_samp_factor = 1;
        cinfo.comp_info[0].v_samp_factor = 1;
        cinfo.comp_info[1].h_samp_factor = 1;
        cinfo.comp_info[1].v_samp_factor = 1;
        cinfo.comp_info[2].h_samp_factor = 1;
        cinfo.comp_info[2].v_samp_factor = 1;
    }
    if (progressive)
        jpeg_simple_progression(&cinfo);
    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height) {
        unsigned i, rows = cinfo.image_height - cinfo.next_scanline;
        if (rows > 16) rows = 16;
        for (i = 0; i < rows; i++)
            scanlines[i] = src_rgb +
                (unsigned long) (cinfo.next_scanline + i) * w * 3u;
        jpeg_write_scanlines(&cinfo, scanlines, (JDIMENSION) rows);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    fclose(f);
    f = fopen(path, "rb");
    if (!f) exit(1);
    got = fread(file_buf, 1, sizeof file_buf, f);
    fclose(f);
    if (!got) exit(1);
    return (unsigned) got;
}

/* correctness + timing for one decode case; returns 0 on any gate
 * violation. src_h is the source image height (upper bound for the
 * full-buffer pass). */
static int bench_decode(const unsigned char *data, unsigned size, int fmt,
                        int scale_denom, unsigned src_h, double *ms_out,
                        unsigned *peak_out, unsigned *out_bytes_out,
                        unsigned *crc_out)
{
    unsigned crc_full, crc_strip, crc2, w, h, stride, peak, err, rw, i;
    unsigned px = jpeg_format_pixels(fmt);
    double t0, t1;
    unsigned reps;

    /* full-buffer decode: correctness reference */
    if (jpeg_decode_mem(data, size, fmt, scale_denom, full_out,
                        sizeof full_out, src_h, &stride, &crc_full,
                        &w, &h, &peak, &err) != 0)
        return 0;
    if (jpeg_crc32(0, full_out, stride * h) != crc_full)
        return 0;
    /* 32-row strip decode must reproduce the same CRC byte for byte */
    if (jpeg_decode_mem(data, size, fmt, scale_denom, strip_out,
                        sizeof strip_out, STRIP_ROWS, &rw, &crc_strip,
                        &w, &h, &peak, &err) != 0)
        return 0;
    if (crc_strip != crc_full || stride != rw)
        return 0;
    /* determinism: same decode again */
    if (jpeg_decode_mem(data, size, fmt, scale_denom, strip_out,
                        sizeof strip_out, STRIP_ROWS, &rw, &crc2,
                        &w, &h, &peak, &err) != 0 || crc2 != crc_full)
        return 0;

    /* timed loop: strip path (the screen-display shape of the API) */
    reps = (unsigned) (0.5e9 / ((double) w * h * 40.0));
    if (reps < 1) reps = 1;
    if (reps > 25) reps = 25;
    t0 = now_ns();
    for (i = 0; i < reps; i++) {
        if (jpeg_decode_mem(data, size, fmt, scale_denom, strip_out,
                            sizeof strip_out, STRIP_ROWS, &rw, &crc2,
                            &w, &h, &peak, &err) != 0 || crc2 != crc_full)
            return 0;
    }
    t1 = now_ns();

    *ms_out = (t1 - t0) / 1e6 / reps;
    *peak_out = peak;
    *crc_out = crc_full;
    *out_bytes_out = w * h * px;
    return 1;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "corpus";
    static const char *enc_name[2] = { "baseline", "progressive" };
    static const char *subs_name[2] = { "420", "444" };
    static const char *fmt_name[4] = { "rgb565", "rgb888", "rgba8888",
                                       "gray" };
    unsigned si, enc, subs, i;
    char path[512];
    FILE *f;
    double ms;
    unsigned peak, obytes, crc, rw, w, h, er, rc, crc0, crc1;

    printf("META,ijg_version,%s\n", JVERSION);
    printf("META,libjpeg_abi,%d\n", JPEG_LIB_VERSION);
    printf("META,pool_bytes,%u\n", (unsigned) jpeg_pool_cap());

    /* guest-reference images: the guest diagnostic embeds these bytes */
    {
        static const struct { const char *name; unsigned w, h; int prog; }
            g[3] = {
                { "guest_base64", 64, 64, 0 },
                { "guest_prog64", 64, 64, 1 },
                { "guest_base160", 160, 120, 0 },
            };
        static const int gfmts[4] = { JPEG_OUT_RGB565, JPEG_OUT_RGB888,
                                      JPEG_OUT_RGBA8888, JPEG_OUT_GRAY };
        for (i = 0; i < 3; i++) {
            size_t got;
            snprintf(path, sizeof path, "%s/%s.jpg", dir, g[i].name);
            encode_one(path, g[i].w, g[i].h, g[i].prog, 1);
            f = fopen(path, "rb");
            if (!f) return 1;
            got = fread(file_buf, 1, sizeof file_buf, f);
            fclose(f);
            if (i == 2) {
                /* keep for the corruption gate below */
                if (got > sizeof guest160_copy) return 1;
                memcpy(guest160_copy, file_buf, got);
                guest160_size = (unsigned) got;
            }
            printf("META,guest_bytes_%s,%u\n", g[i].name, (unsigned) got);
            /* host decode references for the guest gates, every format
             * the guest exercises */
            for (si = 0; si < 4; si++) {
                if (jpeg_decode_mem(file_buf, (unsigned) got, gfmts[si], 1,
                                    strip_out, sizeof strip_out, STRIP_ROWS,
                                    &rw, &crc, &w, &h, &peak, &er) != 0) {
                    printf("META,guest_ref_%s_fmt%s,FAIL\n", g[i].name,
                           fmt_name[gfmts[si]]);
                    return 1;
                }
                printf("META,guest_ref_%s_fmt%s,%u\n", g[i].name,
                       fmt_name[gfmts[si]], crc);
            }
            /* scaled RGB565 references (full-buffer path, small images) */
            for (si = 2; si <= 8; si <<= 1) {
                if (jpeg_decode_mem(file_buf, (unsigned) got,
                                    JPEG_OUT_RGB565, (int) si, scaled_out,
                                    sizeof scaled_out, g[i].h, &rw, &crc,
                                    &w, &h, &peak, &er) != 0) {
                    printf("META,guest_ref_%s_scaled%d,FAIL\n", g[i].name,
                           si);
                    return 1;
                }
                printf("META,guest_ref_%s_scaled%d,%u\n", g[i].name, si,
                       crc);
            }
        }
    }

    /* corpus + benchmark rows */
    for (si = 0; si < N_SIZES; si++) {
        for (enc = 0; enc < 2; enc++) {
            for (subs = 0; subs < 2; subs++) {
                unsigned fsize;
                /* Hold the RGB pixels constant across scan and sampling modes.
                 * The three older guest fixtures retain their pinned stream. */
                rng_state = 0;
                snprintf(path, sizeof path, "%s/%s_%s_%s.jpg", dir,
                         SZ_NAME[si], enc_name[enc], subs_name[subs]);
                fsize = encode_one(path, SZ_W[si], SZ_H[si], (int) enc,
                                   subs == 0);
                for (i = 0; i < 4; i++) {
                    int ok = bench_decode(file_buf, fsize, (int) i, 1,
                                          SZ_H[si], &ms, &peak, &obytes,
                                          &crc);
                    printf("BENCH,%s_%s_%s_%s,1,%.3f,%u,%u,%u,%d\n",
                           SZ_NAME[si], enc_name[enc], subs_name[subs],
                           fmt_name[i], ms, peak, obytes, crc, ok ? 1 : 0);
                }
                if (si == 0) {
                    /* scaled decode costs on the screen-size image */
                    static const int scales[3] = { 2, 4, 8 };
                    for (i = 0; i < 3; i++) {
                        int ok = bench_decode(file_buf, fsize,
                                              JPEG_OUT_RGB565, scales[i],
                                              SZ_H[si], &ms, &peak, &obytes,
                                              &crc);
                        printf("BENCH,%s_%s_%s_rgb565_s%d,%d,%.3f,%u,%u,%u,"
                               "%d\n", SZ_NAME[si], enc_name[enc],
                               subs_name[subs], scales[i], scales[i], ms,
                               peak, obytes, crc, ok ? 1 : 0);
                    }
                }
            }
        }
    }

    /* corruption gate on guest_base160: a flipped byte must change the
     * CRC or fail the decode (huffman streams re-sync, so the usual
     * detection is a garbage image, i.e. a different CRC) */
    if (!guest160_size || guest160_size > 8192) return 1;
    memcpy(broken_buf, guest160_copy, guest160_size);
    if (jpeg_decode_mem(broken_buf, guest160_size, JPEG_OUT_RGB565, 1,
                        strip_out, sizeof strip_out, STRIP_ROWS, &rw, &crc0,
                        &w, &h, &peak, &er) != 0)
        return 1;
    broken_buf[guest160_size / 2] ^= 0xFF;
    rc = (unsigned) jpeg_decode_mem(broken_buf, guest160_size,
                                    JPEG_OUT_RGB565, 1, strip_out,
                                    sizeof strip_out, STRIP_ROWS, &rw, &crc1,
                                    &w, &h, &peak, &er);
    printf("META,corruption_gate,%d\n", (rc != 0 || crc1 != crc0) ? 1 : 0);
    if (rc == 0 && crc1 == crc0) return 1;

    /* error-path reference: not-a-JPEG must fail with a message code */
    {
        unsigned char garbage[64];
        memset(garbage, 0x5A, sizeof garbage);
        rc = (unsigned) jpeg_decode_mem(garbage, sizeof garbage,
                                        JPEG_OUT_RGB565, 1, strip_out,
                                        sizeof strip_out, STRIP_ROWS, &rw,
                                        &crc0, &w, &h, &peak, &er);
        printf("META,garbage_rc,%d\n", (int) rc);
        printf("META,garbage_msg_code,%u\n", er);
        if ((int) rc >= 0) return 1;
    }
    return 0;
}
