#pragma once
/* Stage 1.2j-1: portable AES-CTR over the two existing AES paths — the
 * portable C of research/crypto.c and the OpenSSL armv4 assembly behind
 * research/cryptoasm.h. Freestanding, no libc.
 *
 * Counter convention (both supported, chosen per call):
 *  - width 128 (NIST SP 800-38A F.5): the whole 128-bit counter block
 *    increments big-endian from the given initial counter block;
 *  - width 32 (RFC 3686 section 4, GCM): only the least significant
 *    32 bits of the block increment big-endian; the caller supplies the
 *    whole initial counter block (RFC 3686: nonce || IV || counter=1).
 * The keystream state (16-byte encrypted counter + position) continues
 * across calls of one message; a fresh message re-inits the context.
 * Static scratch: one 16-byte keystream block per context, bounded. */

#include "crypto.h"
#include "cryptoasm.h"

#define CTR_WIDTH_128 128u
#define CTR_WIDTH_32 32u

typedef struct {
    aes_ctx aes;               /* portable C schedule (244 bytes) */
    crypto_ossl_aes_ctx octx;  /* OpenSSL armv4 schedule (488 bytes) */
    unsigned char ctr[16];     /* current counter block */
    unsigned char ek[16];      /* encrypted counter (keystream cache) */
    unsigned pos;              /* bytes of ek already consumed */
    unsigned char icn[16];     /* initial counter block */
    unsigned ctr_width;        /* CTR_WIDTH_128 or CTR_WIDTH_32 */
    int use_asm;               /* block source: 1 = armv4 asm, 0 = portable C */
} cryptoarm_ctr_ctx;           /* 792 bytes; growth documented in README */

/* key_bits must be 128, 192 or 256; icn is the initial counter block.
 * Returns 0 or -1 on bad parameters. */
int cryptoarm_ctr_init(cryptoarm_ctr_ctx *ctx, int use_asm,
                       const unsigned char *key, unsigned key_bits,
                       const unsigned char icn[16], unsigned ctr_width);

/* XOR buf[0..n) with the AES-CTR keystream in place, continuing the
 * stream across calls (one message per init). */
void cryptoarm_ctr_xor(cryptoarm_ctr_ctx *ctx, unsigned char *buf,
                       unsigned n);

/* Official vectors: NIST SP 800-38A F.5.1/F.5.3/F.5.5 (CTR-AES-128/192/
 * 256, four blocks each, 128-bit counter) and RFC 3686 section 6 test
 * vectors #1, #3 and #9 (16/36 bytes, 32-bit counter), transcribed from
 * the publications. Each variant runs the vectors through ONE block path
 * (_c = portable AES, _asm = armv4 assembly); ctr_selftest() = both, so
 * the guest diagnostic gates them together. Returns 0 or a small
 * deterministic error code. */
int ctr_selftest_c(void);
int ctr_selftest_asm(void);
int ctr_selftest(void);
