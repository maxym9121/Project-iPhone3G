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
#include "sha1.h"
#include "cryptoarm_ghash.h"
#include "cryptoarm_sha256.h"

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
 * Returns 90 on a struct layout or size guard mismatch. Since Stage
 * 1.2j-1 it also runs the SHA-1/SHA-256/Poly1305/GHASH assembly below
 * against the portable C references and the official vectors of those
 * primitives, plus cryptoarm_ctr/gcm_selftest() (AES-CTR and AES-GCM
 * over both AES paths). */
int crypto_ossl_selftest(void);

/* ---- Stage 1.2j-1: OpenSSL armv4 SHA-1 / SHA-256 / Poly1305 / GHASH ---- */

/* sha1_block_data_order view: five state words at [c], whole 64-byte
 * blocks only (padding is the C wrapper's job). */
void crypto_ossl_sha1_hash(const unsigned char *data, unsigned len,
                           unsigned char out[SHA1_DIGEST]);

/* sha256_block_data_order view: eight state words at [c]. */
void crypto_ossl_sha256_hash(const unsigned char *data, unsigned len,
                             unsigned char out[SHA256_DIGEST]);

#define POLY1305_OSSL_CTX_WORDS 10 /* asm view: h[5], key[4], is_base2_26 */

typedef struct {
    unsigned opaque[POLY1305_OSSL_CTX_WORDS]; /* asm context, opaque */
    unsigned char buf[16];                    /* partial-block buffer */
    unsigned fill;
} crypto_ossl_poly1305_ctx; /* 60 bytes including buffer */

/* key is the first 16 bytes of the RFC 8439 one-time key (r, clamped by
 * the assembly). Returns 0 or -1. */
int crypto_ossl_poly1305_init(crypto_ossl_poly1305_ctx *ctx,
                              const unsigned char key[16]);
/* Continues the MAC across calls; len may be any size. */
void crypto_ossl_poly1305_update(crypto_ossl_poly1305_ctx *ctx,
                                 const unsigned char *data, unsigned len);
/* s is the second half of the one-time key (added mod 2^128); the
 * assembly always reads all 16 bytes, so s must not be NULL. */
void crypto_ossl_poly1305_final(crypto_ossl_poly1305_ctx *ctx,
                                const unsigned char s[16],
                                unsigned char mac[16]);

/* gcm_gmult_4bit / gcm_ghash_4bit views: Xi is 16 bytes in place,
 * htable is the cryptoarm_ghash_build_htable layout (64 words). */
void crypto_ossl_gmult_asm(unsigned char xi[GHASH_BLOCK],
                           const unsigned *htable);
void crypto_ossl_ghash_asm(unsigned char xi[GHASH_BLOCK],
                           const unsigned *htable,
                           const unsigned char *inp, unsigned len);
/* Full GHASH(H, A, C) over the armv4 assembly (gmult per block plus the
 * length block); htable from cryptoarm_ghash_build_htable. */
void crypto_ossl_ghash_over(const unsigned *htable,
                            const unsigned char *a, unsigned alen,
                            const unsigned char *c, unsigned clen,
                            unsigned char s[GHASH_BLOCK]);
