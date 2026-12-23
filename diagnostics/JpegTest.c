#include "legacy.h"
#include "../research/jpeg_api.h"
#include "../research/jpeg_sjlj.h"
#include "../research/jpeg_guest_images.h"
#include "../research/jpeg_guest_crcs.h"

/* Stage 1.2j-3: on-device JPEG decode checks over the vendored IJG libjpeg
 * 9f plus probe entry points for the Unicorn instruction meter
 * (native/tests_jpeg.py). The decode sequence lives in
 * research/jpeg_decode.c - the identical sequence the host benchmark
 * (research/collect_jpeg.py) runs - so the CRC constants from
 * jpeg_guest_crcs.h pin guest == host byte for byte, including the
 * RGB565/RGB888/RGBA8888/GRAY outputs, the scaled 1/2..1/8 decodes and the
 * progressive file. Static buffers only: decode memory comes from the
 * JPEG_POOL_BYTES arena (research/jpeg_mempool.c), the output is consumed
 * in strips of at most 32 rows, and the peak arena mark must stay inside
 * the pool (checked per decode).
 *
 * Probes (one decode each, result in r0; names follow the project Mach-O
 * convention - Meter calls them by the fully emitted symbol):
 *   __jpeg_image_bytes(id)          embedded stream size
 *   __jpeg_full(id, fmt)            full-buffer decode -> CRC32 (0 on error)
 *   __jpeg_strip(id, fmt, rows)     strip decode, `rows` per call -> CRC32
 *   __jpeg_scaled(id, denom)        scaled RGB565 decode 1/denom -> CRC32
 *   __jpeg_corrupt(id, off)         RGB565 decode of a flipped-byte copy
 *   __jpeg_last_rc/msg/peak/dims/stride()  state of the last decode
 *   __jpeg_sjlj()                   setjmp/longjmp round trip -> 777
 *   __jpeg_pool_cap_p()             arena capacity
 *   diagnose()                      all gates, 0 = PASS
 */

#define OUT_BYTES  (160u * 120u * 4u)       /* largest guest frame, RGBA8888 */
#define STRIP_ROWS 32u
#define STRIP_BYTES (160u * STRIP_ROWS * 4u)
#define SCALED_BYTES (80u * 60u * 4u)       /* 1/2 of 160x120, RGBA8888 */
#define MUT_BYTES  8192u

static unsigned char g_out[OUT_BYTES];
static unsigned char g_strip[STRIP_BYTES];
static unsigned char g_scaled[SCALED_BYTES];
static unsigned char g_mut[MUT_BYTES];

static int g_rc;
static unsigned g_msg, g_w, g_h, g_stride, g_peak;

struct guest_image {
    const unsigned char *data;
    unsigned bytes;
    unsigned w, h;
};

static const struct guest_image IMAGES[3] = {
    { jpeg_guest_guest_base64, JPEG_GUEST_GUEST_BASE64_BYTES, 64u, 64u },
    { jpeg_guest_guest_prog64, JPEG_GUEST_GUEST_PROG64_BYTES, 64u, 64u },
    { jpeg_guest_guest_base160, JPEG_GUEST_GUEST_BASE160_BYTES, 160u, 120u },
};

/* one decode, remembering its state for the *_last_* probes */
static unsigned decode_state(int rc, unsigned crc)
{
    return rc == 0 && g_peak > 0 && g_peak <= jpeg_pool_cap() ? crc : 0u;
}

static unsigned run_full(const struct guest_image *img, int fmt)
{
    unsigned crc, peak;
    g_rc = jpeg_decode_mem(img->data, img->bytes, fmt, 1, g_out,
                           sizeof g_out, img->h, &g_stride, &crc,
                           &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return decode_state(g_rc, crc);
}

static unsigned run_strip(const struct guest_image *img, int fmt,
                          unsigned rows)
{
    unsigned crc, peak;
    g_rc = jpeg_decode_mem(img->data, img->bytes, fmt, 1, g_strip,
                           sizeof g_strip, rows, &g_stride, &crc,
                           &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return decode_state(g_rc, crc);
}

static unsigned run_scaled(const struct guest_image *img, int denom)
{
    unsigned crc, peak;
    g_rc = jpeg_decode_mem(img->data, img->bytes, JPEG_OUT_RGB565, denom,
                           g_scaled, sizeof g_scaled, img->h, &g_stride,
                           &crc, &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return decode_state(g_rc, crc);
}

/* ---- meter probes: one call each, result in r0 ------------------------- */

unsigned _jpeg_image_bytes(unsigned id)
{
    if (id >= 3u) return 0;
    return IMAGES[id].bytes;
}

unsigned _jpeg_full(unsigned id, unsigned fmt)
{
    if (id >= 3u) return 0;
    return run_full(&IMAGES[id], (int) fmt);
}

unsigned _jpeg_reference(unsigned id)
{
    unsigned crc;
    jpeg_table_reference = 1;
    crc = _jpeg_full(id, JPEG_OUT_RGB565);
    jpeg_table_reference = 0;
    return crc;
}

unsigned _jpeg_strip(unsigned id, unsigned fmt, unsigned rows)
{
    if (id >= 3u || rows == 0u || rows > STRIP_ROWS) return 0;
    return run_strip(&IMAGES[id], (int) fmt, rows);
}

unsigned _jpeg_scaled(unsigned id, unsigned denom)
{
    if (id >= 3u) return 0;
    return run_scaled(&IMAGES[id], (int) denom);
}

unsigned _jpeg_corrupt(unsigned id, unsigned offset)
{
    const struct guest_image *img;
    unsigned crc, peak, i;
    if (id >= 3u || offset >= IMAGES[id].bytes || IMAGES[id].bytes > MUT_BYTES)
        return 0;
    img = &IMAGES[id];
    for (i = 0; i < img->bytes; i++)
        g_mut[i] = img->data[i];
    g_mut[offset] ^= 0xFFu;
    g_rc = jpeg_decode_mem(g_mut, img->bytes, JPEG_OUT_RGB565, 1, g_out,
                           sizeof g_out, img->h, &g_stride, &crc,
                           &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return decode_state(g_rc, crc);
}

unsigned _jpeg_truncated(unsigned id, unsigned keep)
{
    const struct guest_image *img;
    unsigned crc, peak;
    if (id >= 3u || keep == 0u || keep >= IMAGES[id].bytes) return 0;
    img = &IMAGES[id];
    g_rc = jpeg_decode_mem(img->data, keep, JPEG_OUT_RGB565, 1, g_out,
                           sizeof g_out, img->h, &g_stride, &crc,
                           &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return decode_state(g_rc, crc);
}

unsigned _jpeg_last_rc(void)      { return (unsigned) g_rc; }
unsigned _jpeg_last_msg(void)     { return g_msg; }
unsigned _jpeg_last_peak(void)    { return g_peak; }
unsigned _jpeg_last_stride(void)  { return g_stride; }
unsigned _jpeg_last_dims(void)    { return (g_w << 16) | (g_h & 0xFFFFu); }

/* garbage input probe: the decoder must fail cleanly through the longjmp
 * error path with the pinned message code; returns 1 on pass */
unsigned _jpeg_garbage(void)
{
    static unsigned char garbage[64];
    unsigned i, crc, peak;
    for (i = 0; i < sizeof garbage; i++)
        garbage[i] = 0x5Au;
    g_rc = jpeg_decode_mem(garbage, sizeof garbage, JPEG_OUT_RGB565, 1,
                           g_out, sizeof g_out, 64u, &g_stride, &crc,
                           &g_w, &g_h, &peak, &g_msg);
    g_peak = peak;
    return (g_rc == JPEG_GARBAGE_RC && g_msg == JPEG_GARBAGE_MSG) ? 1u : 0u;
}

unsigned _jpeg_sjlj(void)
{
    static jpeg_jmp_buf sjb;
    volatile unsigned state = 0;
    if (jpeg_setjmp(sjb) == 0) {
        state = 1;
        jpeg_longjmp(sjb, 5);
    }
    return state == 1u ? 777u : 778u;
}

unsigned _jpeg_pool_cap_p(void)
{
    return (unsigned) jpeg_pool_cap();
}

/* ---- PASS/FAIL gate ------------------------------------------------------ */

static int check_image(unsigned id, unsigned crc565)
{
    const struct guest_image *img = &IMAGES[id];
    if (run_full(img, JPEG_OUT_RGB565) != crc565) return 1;
    /* line-by-line decoding in 32-row strips must reproduce the same
     * bytes (O(strip) memory, never a full-image buffer requirement) */
    if (run_strip(img, JPEG_OUT_RGB565, STRIP_ROWS) != crc565) return 2;
    if (run_full(img, JPEG_OUT_RGB888) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_RGB888 :
         id == 1u ? JPEG_CRC_GUEST_PROG64_RGB888 :
                    JPEG_CRC_GUEST_BASE160_RGB888)) return 3;
    if (run_full(img, JPEG_OUT_RGBA8888) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_RGBA8888 :
         id == 1u ? JPEG_CRC_GUEST_PROG64_RGBA8888 :
                    JPEG_CRC_GUEST_BASE160_RGBA8888)) return 4;
    if (run_full(img, JPEG_OUT_GRAY) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_GRAY :
         id == 1u ? JPEG_CRC_GUEST_PROG64_GRAY :
                    JPEG_CRC_GUEST_BASE160_GRAY)) return 5;
    if (run_scaled(img, 2) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_SCALED2 :
         id == 1u ? JPEG_CRC_GUEST_PROG64_SCALED2 :
                    JPEG_CRC_GUEST_BASE160_SCALED2)) return 6;
    if (run_scaled(img, 8) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_SCALED8 :
         id == 1u ? JPEG_CRC_GUEST_PROG64_SCALED8 :
                    JPEG_CRC_GUEST_BASE160_SCALED8)) return 7;
    if (run_scaled(img, 4) !=
        (id == 0u ? JPEG_CRC_GUEST_BASE64_SCALED4 :
         id == 1u ? JPEG_CRC_GUEST_PROG64_SCALED4 :
                    JPEG_CRC_GUEST_BASE160_SCALED4)) return 9;
    /* every decode stayed inside the arena */
    if (g_peak > jpeg_pool_cap()) return 8;
    return 0;
}

static int boundaries(void)
{
    const struct guest_image *img = &IMAGES[0];
    static const unsigned char overskip[] = {255,216,255,225,255,255,0,1};
    unsigned stride, crc, w, h, peak, msg;
    unsigned char buf[130];
    int rc;
    buf[0] = 0x35; buf[129] = 0xC7;
    rc = jpeg_decode_mem(img->data, img->bytes, JPEG_OUT_RGB565, 1, buf+1,
                         128, 1, &stride, &crc, &w, &h, &peak, &msg);
    if (rc || stride != 128 || w != 64 || h != 64 ||
        crc != JPEG_CRC_GUEST_BASE64_RGB565 || buf[0] != 0x35 ||
        buf[129] != 0xC7) return 45;
    buf[1] = 0xCC;
    rc = jpeg_decode_mem(img->data, img->bytes, JPEG_OUT_RGB565, 1, buf+1,
                         127, 1, &stride, &crc, &w, &h, &peak, &msg);
    if (rc != -2 || buf[1] != 0xCC || stride != 128 || crc) return 46;
    rc = jpeg_decode_mem(overskip, sizeof overskip, JPEG_OUT_RGB565, 1,
                         buf+1, 128, 1, &stride, &crc, &w, &h, &peak, &msg);
    if (rc != -1 || !msg || crc) return 47;
    if (_jpeg_reference(0) != JPEG_CRC_GUEST_BASE64_RGB565) return 48;
    return 0;
}

int diagnose(void)
{
    unsigned id;
    int bad;

    if (_jpeg_image_bytes(0u) != JPEG_GUEST_GUEST_BASE64_BYTES ||
        _jpeg_image_bytes(1u) != JPEG_GUEST_GUEST_PROG64_BYTES ||
        _jpeg_image_bytes(2u) != JPEG_GUEST_GUEST_BASE160_BYTES) return 1;
    if (_jpeg_sjlj() != 777u) return 2;
    if (_jpeg_pool_cap_p() < OUT_BYTES) return 3;

    for (id = 0; id < 3u; id++) {
        unsigned crc565 = id == 0u ? JPEG_CRC_GUEST_BASE64_RGB565 :
                          id == 1u ? JPEG_CRC_GUEST_PROG64_RGB565 :
                                     JPEG_CRC_GUEST_BASE160_RGB565;
        bad = check_image(id, crc565);
        if (bad) return (int) (10u + id * 10u + (unsigned) bad);
    }
    /* the progressive file (id 1) decoded through the multi-scan path
     * with the baseline pipeline above; its CRC gates are the
     * JPEG_CRC_GUEST_PROG64_* constants checked in the loop */

    /* a flipped stream byte must not reproduce the correct image */
    if (_jpeg_corrupt(0u, JPEG_GUEST_GUEST_BASE64_BYTES / 2u) ==
        JPEG_CRC_GUEST_BASE64_RGB565) return 41;
    if (_jpeg_corrupt(2u, 0u) == JPEG_CRC_GUEST_BASE160_RGB565) return 42;
    /* a truncated stream must not hang and must not reproduce the image
     * (the memory source inserts a synthetic EOI and the decoder reports
     * garbage or an error) */
    if (_jpeg_truncated(0u, 1000u) == JPEG_CRC_GUEST_BASE64_RGB565) return 43;
    /* garbage input: clean error_exit through longjmp with a message code */
    if (_jpeg_garbage() != 1u) return 44;
    return boundaries();
}
