/* Stage 1.2j-3: memory data source for the vendored IJG libjpeg 9f.
 *
 * Replaces jdatasrc.c at build level (that module also carries
 * jpeg_stdio_src with fread/fseek, which the freestanding guest must not
 * reference). The pattern is the documented in-memory source from the IJG
 * library documentation: fill_input_buffer is a no-op that fakes EOI when
 * the buffer runs dry, so a truncated stream terminates the decoder with
 * a diagnosable problem instead of hanging. We do not use the
 * suspend-resume data source: our callers always hold the whole JPEG in
 * memory. */
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jerror.h"

typedef struct {
    struct jpeg_source_mgr pub;         /* public fields */
    const unsigned char *next_in;       /* remaining stream */
    unsigned long remaining;
} jpegmem_source_mgr;

typedef jpegmem_source_mgr *jpegmem_src_ptr;

static void init_source(j_decompress_ptr cinfo)
{
    (void) cinfo;                       /* no per-source setup */
}

static boolean fill_input_buffer(j_decompress_ptr cinfo)
{
    jpegmem_src_ptr src = (jpegmem_src_ptr) cinfo->src;
    static const unsigned char eoi[2] = { (unsigned char) 0xFF,
                                          (unsigned char) JPEG_EOI };
    if (src->remaining == 0) {
        /* Documented behavior: insert a synthetic EOI, one warning, and
         * let the parser end the stream cleanly. */
        WARNMS(cinfo, JWRN_JPEG_EOF);
        src->pub.next_input_byte = eoi;
        src->pub.bytes_in_buffer = 2;
    } else {
        src->pub.next_input_byte = src->next_in;
        src->pub.bytes_in_buffer = (size_t) src->remaining;
    }
    return TRUE;
}

static void skip_input_data(j_decompress_ptr cinfo, long num_bytes)
{
    jpegmem_src_ptr src = (jpegmem_src_ptr) cinfo->src;
    if (num_bytes <= 0)
        return;
    if ((unsigned long) num_bytes > src->remaining)
        num_bytes = (long) src->remaining;
    src->next_in += num_bytes;
    src->remaining -= (unsigned long) num_bytes;
    src->pub.next_input_byte += num_bytes;
    src->pub.bytes_in_buffer -= (size_t) num_bytes;
}

static void term_source(j_decompress_ptr cinfo)
{
    (void) cinfo;                       /* nothing to close */
}

void jpeg_memsrc_init(j_decompress_ptr cinfo, const unsigned char *data,
                      unsigned long size)
{
    jpegmem_src_ptr src;
    if (cinfo->src == NULL) {
        /* allocated once per decompress cycle from the JPOOL_PERMANENT */
        cinfo->src = (struct jpeg_source_mgr *) (*cinfo->mem->alloc_small)
            ((j_common_ptr) cinfo, JPOOL_PERMANENT,
             SIZEOF(jpegmem_source_mgr));
    }
    src = (jpegmem_src_ptr) cinfo->src;
    src->pub.init_source = init_source;
    src->pub.fill_input_buffer = fill_input_buffer;
    src->pub.skip_input_data = skip_input_data;
    src->pub.resync_to_restart = jpeg_resync_to_restart;
    src->pub.term_source = term_source;
    src->next_in = data;
    src->remaining = size;
    src->pub.bytes_in_buffer = 0;       /* forces fill on first need */
    src->pub.next_input_byte = NULL;
}
