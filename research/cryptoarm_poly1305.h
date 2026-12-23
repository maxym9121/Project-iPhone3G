#pragma once
/* Stage 1.2j-1: portable Poly1305 (RFC 8439 section 2.5) C reference for
 * the ARMv6 OpenSSL-assembly comparison. Freestanding: only unsigned /
 * unsigned char / unsigned long long are used (64-bit products map to
 * UMULL on ARMv6), no libc. The optimized measurement path is the
 * OpenSSL armv4 assembly behind crypto_ossl_poly1305_*
 * (research/cryptoasm.h); the two must agree byte for byte. */

#define POLY1305_KEY 32 /* r = key[0..15] clamped, s = key[16..31] */
#define POLY1305_TAG 16

/* One-shot MAC over a single message (RFC 8439 2.5.2 shape). */
void cryptoarm_poly1305(const unsigned char key[POLY1305_KEY],
                        const unsigned char *msg, unsigned len,
                        unsigned char tag[POLY1305_TAG]);

/* Official test vectors: RFC 8439 section 2.5.2 (the 34-byte
 * "Cryptographic Forum Research Group" example) and Appendix A.3 test
 * vectors #1, #2, #4 and #5-#11 (transcribed from rfc-editor.org).
 * Returns 0 on success or a small deterministic error code. */
int poly1305_selftest(void);
