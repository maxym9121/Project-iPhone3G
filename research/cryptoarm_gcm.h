#pragma once
/* Stage 1.2j-1: AES-GCM composition (SP 800-38D section 7) over the
 * existing AES paths and GHASH — CTR (32-bit counter, SP 800-38D
 * increment) + cryptoarm_ghash. Freestanding, no libc.
 *
 * Memory: the context keeps the portable AES schedule AND the OpenSSL
 * armv4 schedule (both variants are required on the same vectors for the
 * asm==C equality checks), plus the 256-byte Htable — 1000 bytes total
 * (vs 244/488/64 of the ciphers alone); growth documented in the vendor
 * README and STATUS.
 *
 * Only the 12-byte-IV fast path of SP 800-38D (J0 = IV || 0^31 || 1) and
 * the general GHASH-derived J0 for other IV lengths are implemented; the
 * tag comparison is constant-time (no early exit on mismatch). */

#include "crypto.h"
#include "cryptoasm.h"
#include "cryptoarm_ghash.h"

#define GCM_TAG 16
#define GCM_MAX_IV 60 /* diagnostic bound; spec allows any IV length */

typedef struct {
    unsigned htable[GHASH_HTABLE_WORDS]; /* 256 bytes, key-dependent */
    aes_ctx aes;               /* portable C schedule */
    crypto_ossl_aes_ctx octx;  /* OpenSSL armv4 schedule */
    int use_asm;               /* block source for CTR and the tag mask */
    unsigned char h[GHASH_BLOCK];
} cryptoarm_gcm_ctx;           /* 1008 bytes total; see README */

/* key_bits must be 128, 192 or 256. Returns 0 or -1 on bad parameters. */
int cryptoarm_gcm_init(cryptoarm_gcm_ctx *ctx, int use_asm,
                       const unsigned char *key, unsigned key_bits);

/* Encrypt buf[0..len) in place and write the tag. iv_len may be 8, 12 or
 * any value up to GCM_MAX_IV (SP 800-38D); aad may be NULL when
 * aad_len == 0. */
void cryptoarm_gcm_encrypt(cryptoarm_gcm_ctx *ctx, const unsigned char *iv,
                           unsigned iv_len, const unsigned char *aad,
                           unsigned aad_len, unsigned char *buf, unsigned len,
                           unsigned char tag[GCM_TAG]);

/* Verify the tag (constant-time) and, only on success, decrypt buf in
 * place. Returns 0 on success, -1 on any bad tag (buf untouched then). */
int cryptoarm_gcm_decrypt(cryptoarm_gcm_ctx *ctx, const unsigned char *iv,
                          unsigned iv_len, const unsigned char *aad,
                          unsigned aad_len, unsigned char *buf, unsigned len,
                          const unsigned char tag[GCM_TAG]);

/* Official vectors: McGrew-Viega GCM spec Appendix B test cases 1-5
 * (AES-128, including the 8-byte IV of case 5 and the 20-byte AAD of
 * case 4) and 13-16 (AES-256), transcribed from the publication; every
 * case runs encrypt + tag check + decrypt + tamper-fail through ONE
 * block path (_c = portable AES, _asm = armv4 assembly); gcm_selftest()
 * = both. Returns 0 or a small deterministic error code. */
int gcm_selftest_c(void);
int gcm_selftest_asm(void);
int gcm_selftest(void);
