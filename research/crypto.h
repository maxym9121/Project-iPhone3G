#pragma once
/* Stage 1.2g-9: portable AES-128/192/256 (FIPS-197 block cipher) and
 * ChaCha20 (RFC 8439) for ARMv6/iOS 4.2.1 freestanding builds. Only
 * unsigned / unsigned char are used so the same file compiles hosted
 * (PC benchmark) and freestanding (guest diagnostic) without libc
 * headers. Assumes 32-bit unsigned on ARMv6 and the host targets. */

#define AES_RK_WORDS 60 /* 4 * (14 + 1), AES-256 key schedule */
#define AES_BLOCK 16

typedef struct {
    unsigned rk[AES_RK_WORDS]; /* encryption round keys, FIPS-197 words */
    unsigned nr;               /* rounds: 10 / 12 / 14 */
} aes_ctx;

/* key_bits must be 128, 192 or 256; returns 0 or -1 on a bad size. */
int aes_expand_key(aes_ctx *ctx, const unsigned char *key, unsigned key_bits);
void aes_encrypt_block(const aes_ctx *ctx, const unsigned char in[AES_BLOCK],
                       unsigned char out[AES_BLOCK]);
void aes_decrypt_block(const aes_ctx *ctx, const unsigned char in[AES_BLOCK],
                       unsigned char out[AES_BLOCK]);

#define CHACHA20_KEY 32
#define CHACHA20_NONCE 12
#define CHACHA20_BLOCK 64

/* state[16] holds the RFC 8439 initial state (words, little-endian inputs). */
void chacha20_init(unsigned state[16], const unsigned char key[CHACHA20_KEY],
                   unsigned counter, const unsigned char nonce[CHACHA20_NONCE]);
/* Serialised keystream block for the given initial state (RFC 8439 2.3). */
void chacha20_block(const unsigned state[16], unsigned char out[CHACHA20_BLOCK]);
/* XOR buf[0..n) with the ChaCha20 stream starting at the given block counter. */
void chacha20_xor(unsigned char *buf, unsigned n,
                  const unsigned char key[CHACHA20_KEY], unsigned counter,
                  const unsigned char nonce[CHACHA20_NONCE]);

/* Official FIPS-197 / RFC 8439 known-answer tests (crypto_selftest.c).
 * Returns 0 on success or a small deterministic error code. */
int crypto_selftest(void);

/* Harness checksum: plain 32-bit sum of bytes. The guest diagnostics return
 * it per probe and the host benchmark prints the same values in META, so the
 * tests can pin guest == host without reimplementing the ciphers. */
unsigned crypto_checksum(const unsigned char *p, unsigned n);
