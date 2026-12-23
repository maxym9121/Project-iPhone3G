/* Host-only shim (PC build of the 1.2j-1 research bench): maps the
 * crypto_ossl_* AES entry points onto the portable C AES so
 * cryptoarm_ctr.c / cryptoarm_gcm.c link and run on x86-64. On the ARMv6
 * guest these symbols are the real OpenSSL armv4 wrappers from
 * research/cryptoasm.c — the shim is never linked there. */
#include "crypto.h"
#include "cryptoasm.h"

int crypto_ossl_aes_expand_key(crypto_ossl_aes_ctx *ctx,
                               const unsigned char *key, unsigned key_bits);
void crypto_ossl_aes_encrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[16],
                                   unsigned char out[16]);

int crypto_ossl_aes_expand_key(crypto_ossl_aes_ctx *ctx,
                               const unsigned char *key, unsigned key_bits)
{
    /* Same layout contract as cryptoasm.c: enc schedule at 0 with rounds
     * at 240, dec schedule at 244. */
    if (aes_expand_key((aes_ctx *)ctx, key, key_bits)) return -1;
    return 0;
}

void crypto_ossl_aes_encrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[16],
                                   unsigned char out[16])
{
    aes_encrypt_block((const aes_ctx *)ctx, in, out);
}


/* GHASH-over shim for the host build: reconstructs H from the Htable
 * (entry 8 holds H itself, per gcm_init_4bit) and runs the portable C
 * reference. Only reachable if someone forced use_asm=1 on the host —
 * the bench never does. */
void crypto_ossl_ghash_over(const unsigned *htable,
                            const unsigned char *a, unsigned alen,
                            const unsigned char *c, unsigned clen,
                            unsigned char s[16]);
void cryptoarm_ghash(const unsigned char h[16], const unsigned char *a,
                     unsigned alen, const unsigned char *c, unsigned clen,
                     unsigned char y[16]);
void crypto_ossl_ghash_over(const unsigned *htable,
                            const unsigned char *a, unsigned alen,
                            const unsigned char *c, unsigned clen,
                            unsigned char s[16])
{
    unsigned char h[16];
    unsigned i, k, w;
    for (i = 0; i < 4; i++) {
        w = htable[4 * 8 + (3 - i)];
        for (k = 0; k < 4; k++)
            h[4 * i + k] = (unsigned char)(w >> (8 * (3 - k)));
    }
    cryptoarm_ghash(h, a, alen, c, clen, s);
}
