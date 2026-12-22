#pragma once
/* Stage 1.2i-3: OpenSSL armv4 assembly paths (AES T-table core, ChaCha20
 * scalar core) behind project-named entry points. The assembly lives in
 * research/vendor/openssl-arm/ (Apache-2.0, provenance and constant-time
 * notes in its README.md); this header mirrors the research/crypto.h
 * API shapes so the official FIPS-197 / RFC 8439 vectors run through
 * both implementations. Freestanding, only unsigned / unsigned char.
 *
 * The AES context keeps the encryption schedule at offset 0 with the
 * round count at offset 240 and the decryption schedule at offset 244
 * with a second round count at offset 484, exactly the layout the
 * OpenSSL AES_KEY views expect ([key+240] is read/written as "rounds"),
 * so the assembly is called on plain struct addresses. The decryption
 * schedule is a transformed copy (AES_set_enc2dec_key), hence the
 * doubled size compared to the portable aes_ctx.
 *
 * Counter note: the ChaCha20 wrapper advances the 32-bit block counter
 * across calls of one buffer only (like the assembly itself); there is
 * no carry into the nonce word at 2^32 blocks, which needs >=256 GiB of
 * stream and is out of scope here. */

#include "crypto.h"

typedef struct {
    unsigned rk_enc[AES_RK_WORDS]; /* OpenSSL AES_KEY.rd_key for encryption */
    unsigned nr_enc;               /* AES_KEY.rounds at offset 240 */
    unsigned rk_dec[AES_RK_WORDS]; /* encryption-to-decryption transformed */
    unsigned nr_dec;               /* rounds view for the decrypt path */
} crypto_ossl_aes_ctx;

/* key_bits must be 128, 192 or 256; returns 0 or -1 on a bad size. */
int crypto_ossl_aes_expand_key(crypto_ossl_aes_ctx *ctx,
                               const unsigned char *key, unsigned key_bits);
void crypto_ossl_aes_encrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[AES_BLOCK],
                                   unsigned char out[AES_BLOCK]);
void crypto_ossl_aes_decrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[AES_BLOCK],
                                   unsigned char out[AES_BLOCK]);

/* XOR buf[0..n) in place with the ChaCha20 stream (RFC 8439, key, block
 * counter start and 12-byte nonce; little-endian word assembly is done
 * here in C, the core runs in assembly). Any n > 0: full blocks go
 * through the assembly, a remaining partial block is handled on a
 * bounded 64-byte static scratch. */
void crypto_ossl_chacha20_xor(unsigned char *buf, unsigned n,
                              const unsigned char key[CHACHA20_KEY],
                              unsigned counter,
                              const unsigned char nonce[CHACHA20_NONCE]);

/* Same official vectors as crypto_selftest(), driven through the
 * functions above. Returns 0 on success or the small deterministic
 * error code of the failing vector (same numbering as crypto_selftest).
 * Returns 90 on a struct layout or size guard mismatch. */
int crypto_ossl_selftest(void);
