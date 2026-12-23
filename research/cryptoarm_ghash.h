#pragma once
/* Stage 1.2j-1: GHASH (SP 800-38D section 7.1 / McGrew-Viega GCM spec)
 * C reference plus the key-dependent table builder for the OpenSSL armv4
 * assembly. Freestanding: only unsigned / unsigned char / unsigned long
 * long, no libc.
 *
 * Table note: cryptoarm_ghash_build_htable derives 16 entries from H once
 * per key (gcm_init_4bit of OpenSSL crypto/modes/gcm128.c, Apache-2.0,
 * including the little-endian dword order the armv4 assembly expects).
 * The table is key-dependent but NOT data-dependent: it is built from the
 * key material only, before any message byte is seen. */

#define GHASH_BLOCK 16
#define GHASH_HTABLE_WORDS 64 /* 16 entries x 4 words, asm layout */

/* Spec reference: multiply X by H in GF(2^128) (SP 800-38D algorithm,
 * MSB-first bit order, R = 0xe1 || 0^120). */
void cryptoarm_gf128_mul(const unsigned char x[GHASH_BLOCK],
                         const unsigned char h[GHASH_BLOCK],
                         unsigned char out[GHASH_BLOCK]);

/* Spec reference: GHASH(H, A, C) — XOR-absorb A then C in 16-byte blocks
 * (zero-padded tails) and the 64-bit bit-length block, multiplying by H
 * after every block. Any alen/clen >= 0; y receives the 16-byte result. */
void cryptoarm_ghash(const unsigned char h[GHASH_BLOCK],
                     const unsigned char *a, unsigned alen,
                     const unsigned char *c, unsigned clen,
                     unsigned char y[GHASH_BLOCK]);

/* Build the 16-entry Htable for the OpenSSL armv4 gcm_gmult_4bit /
 * gcm_ghash_4bit (crypto_ossl_gmult_asm / crypto_ossl_ghash_asm). */
void cryptoarm_ghash_build_htable(const unsigned char h[GHASH_BLOCK],
                                  unsigned htable[GHASH_HTABLE_WORDS]);

/* Official vectors: McGrew-Viega "The Galois/Counter Mode of Operation
 * (GCM)" Appendix B (gcm-revised-spec, NIST proposedmodes, fetched via
 * web.archive.org) test cases 2, 3, 4 and 14 — each pins
 * GHASH(H, A, C) for an explicit H, A and C. Returns 0 on success or a
 * small deterministic error code. */
int ghash_selftest(void);
