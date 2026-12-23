#pragma once
/* Stage 1.2j-1: portable SHA-256 (FIPS 180-4 section 6.2) C reference for
 * the ARMv6 OpenSSL-assembly comparison. Freestanding: only unsigned /
 * unsigned char are used, so the file compiles hosted (PC tool) and
 * freestanding (guest diagnostic) without libc headers. Assumes 32-bit
 * unsigned, same convention as research/crypto.h.
 *
 * This is deliberately the plain reference implementation: the optimized
 * path for measurements is the OpenSSL armv4 assembly behind
 * crypto_ossl_sha256_* (research/cryptoasm.h); the two must agree byte
 * for byte. */

#define SHA256_DIGEST 32
#define SHA256_BLOCK 64

typedef struct {
    unsigned h[8];        /* state words, FIPS 180-4 6.2.2 */
    unsigned nbits_lo;    /* message bit count, low 32 bits */
    unsigned nbits_hi;    /* message bit count, high 32 bits */
    unsigned char buf[SHA256_BLOCK];
    unsigned fill;        /* bytes buffered in buf */
} sha256_ctx;

void sha256_init(sha256_ctx *c);
void sha256_update(sha256_ctx *c, const unsigned char *data, unsigned len);
void sha256_final(sha256_ctx *c, unsigned char out[SHA256_DIGEST]);
/* One-shot digest of a single message. */
void sha256(const unsigned char *data, unsigned len,
            unsigned char out[SHA256_DIGEST]);

/* Official test vectors: RFC 6234 section 8.5 "hashes[]" SHA256 entries
 * (transcribed from rfc-editor.org; the same three messages are the
 * examples of FIPS 180-4 section 6.2: "abc", the 448-bit message and the
 * one-million-"a" message). Covers tests 1, 2 and 4 (the 640-byte
 * TEST4 repeated ten times, an exact 512-bit multiple).
 * Returns 0 on success or a small deterministic error code. */
int sha256_selftest(void);

/* The RFC 6234 test 3 (one million "a" bytes) at host cost only: the
 * guest diagnostic cannot afford 15625 block iterations per run. */
int sha256_selftest_big(void);
