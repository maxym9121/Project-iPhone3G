#pragma once
/* Stage 1.2h-1: portable SHA-1 (FIPS 180-1) and HMAC-SHA-1 (RFC 2104)
 * for the DMG decryption tool and future freestanding use. Only
 * unsigned / unsigned char are used, so the file compiles hosted (PC
 * tool) and freestanding (ARMv6 diagnostic) without libc headers.
 * Assumes 32-bit unsigned, same convention as research/crypto.h. */

#define SHA1_DIGEST 20
#define SHA1_HMAC_BLOCK 64

typedef struct {
    unsigned h[5];        /* state words */
    unsigned nbits_lo;    /* message bit count, low 32 bits */
    unsigned nbits_hi;    /* message bit count, high 32 bits */
    unsigned char buf[SHA1_HMAC_BLOCK];
    unsigned fill;        /* bytes buffered in buf */
} sha1_ctx;

void sha1_init(sha1_ctx *c);
void sha1_update(sha1_ctx *c, const unsigned char *data, unsigned len);
void sha1_final(sha1_ctx *c, unsigned char out[SHA1_DIGEST]);
/* One-shot digest of a single message. */
void sha1(const unsigned char *data, unsigned len, unsigned char out[SHA1_DIGEST]);

/* RFC 2104 HMAC over a single message; key longer than the block is
 * pre-hashed as specified. */
void hmac_sha1(const unsigned char *key, unsigned key_len,
               const unsigned char *data, unsigned data_len,
               unsigned char out[SHA1_DIGEST]);

/* Official test vectors: RFC 6234 section 8.5 (SHA-1, transcribed from
 * rfc-editor.org, including the 1,000,000-repeat "a" case) and RFC 2202
 * section 3 cases 1-7 (HMAC-SHA-1, transcribed from rfc-editor.org).
 * Returns 0 on success or a small deterministic error code. */
int sha1_selftest(void);
