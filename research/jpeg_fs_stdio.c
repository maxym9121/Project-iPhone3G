/* Stage 1.2j-3: freestanding stdio sink for the vendored jerror.c.
 *
 * jerror.c (vendored unchanged) prints one "%s\n" line to stderr in its
 * output_message; the guest has no console. This file provides the
 * stderr object and a bounded fprintf that recognizes the "%s\n" shape
 * used by output_message and keeps the last message in a static ring for
 * host-side debugging; on the device the diagnosable fact is the libjpeg
 * message code (cinfo->err->msg_code), not the text. Host builds never
 * compile this file (collect_jpeg.py build list) - they use the real
 * stdio. */
#include "jinclude.h"
#include "jpeg_api.h"
#include "jpeglib.h"

static char jpeg_err_sink[160];

FILE *stderr = (FILE *) 0;      /* object identity only; never dereferenced */

int fprintf(FILE *ignore, const char *fmt, ...)
{
    (void) ignore;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    /* output_message passes exactly "%s\n"; keep the message text. */
    if (fmt[0] == '%' && fmt[1] == 's' && fmt[2] == '\n') {
        const char *msg = __builtin_va_arg(ap, const char *);
        unsigned i = 0;
        while (msg[i] && i < sizeof jpeg_err_sink - 1) {
            jpeg_err_sink[i] = msg[i];
            i++;
        }
        jpeg_err_sink[i] = 0;
    }
    __builtin_va_end(ap);
    return 0;
}

const char *jpeg_err_last_message(void)
{
    return jpeg_err_sink;
}

/* Standard strncpy semantics (ERREXITS in jerror.h pads the message
 * parameter buffer up to JMSG_STR_PARM_MAX); guest-only glue, host builds
 * use the real string.h. */
char *strncpy(char *dst, const char *src, size_t n)
{
    char *start = dst;
    while (n > 0 && *src) {
        *dst++ = *src++;
        n--;
    }
    while (n > 0) {
        *dst++ = 0;             /* documented zero padding */
        n--;
    }
    return start;
}

/* freestanding stand-in for jerror.c's default error_exit tail; the
 * decode core overrides error_exit before the first error, so this is a
 * documented, never-returning sink (see research/jpeg_fscompat/stdlib.h). */
void jpeg_fs_exit(int code)
{
    (void) code;
    for (;;) {
        /* unreachable in the diagnostic pipeline */
    }
}

/* Minimal sprintf for jerror.c format_message(): covers the conversion
 * set jerror's message table actually uses (%s %d %u %c %%), writing
 * through a tiny decimal formatter. Bounded by the caller buffer rules of
 * the library (JMSG_LENGTH_MAX); keeps the guest able to build the full
 * diagnostic text for the static sink even though nothing prints. */
static char *jpeg_fs_put(char *s, const char *e, const char *text)
{
    while (*text && s < e)
        *s++ = *text++;
    return s;
}

static char *jpeg_fs_put_int(char *s, const char *e, long v)
{
    char tmp[12];
    unsigned long m;
    int i = 0, neg = v < 0;
    m = neg ? (unsigned long) -(v + 1) + 1ul : (unsigned long) v;
    do {
        tmp[i++] = (char) ('0' + (int) (m % 10u));
        m /= 10u;
    } while (m && i < (int) sizeof tmp);
    if (neg && s < e)
        *s++ = '-';
    while (i > 0 && s < e)
        *s++ = tmp[--i];
    return s;
}

int sprintf(char *s, const char *fmt, ...)
{
    char *end = s + JMSG_LENGTH_MAX - 1;        /* JMSG_LENGTH_MAX bound, room for NUL */
    char *start = s;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    while (*fmt && s < end) {
        if (*fmt != '%') {
            *s++ = *fmt++;
        } else {
            fmt++;
            switch (*fmt) {
            case 's': {
                const char *t = __builtin_va_arg(ap, const char *);
                s = jpeg_fs_put(s, end, t ? t : "");
                break;
            }
            case 'd':
                s = jpeg_fs_put_int(s, end,
                                    (long) __builtin_va_arg(ap, int));
                break;
            case 'u':
                s = jpeg_fs_put_int(s, end,
                                    (long) __builtin_va_arg(ap, unsigned));
                break;
            case 'c':
                *s++ = (char) __builtin_va_arg(ap, int);
                break;
            case '%':
                *s++ = '%';
                break;
            default:
                *s++ = '%';
                if (s < end)
                    *s++ = *fmt;
                break;
            }
            fmt++;
        }
    }
    *s = 0;
    __builtin_va_end(ap);
    return (int) (s - start);
}
