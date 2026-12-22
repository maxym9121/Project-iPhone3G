/* Stage 1.2i-3: C side of the OpenSSL armv4 assembly paths. The entry
 * points below are thin: argument passing only, all cipher work happens
 * in research/vendor/openssl-arm/ossl_aes_armv4.S and ossl_chacha_armv4.S
 * (Apache-2.0; see the vendor README for provenance, adaptations and
 * constant-time status). Byte assembly loops are plain loops the same
 * way research/crypto.c avoids libcalls under -ffreestanding. */
#include "cryptoasm.h"
#include "crypto_vectors.h"

/* Assembly entry points (Mach-O symbols get the leading underscore in
 * the .S files; argument order follows the upstream OpenSSL functions).
 * The AES key argument is an opaque view: [key+0..239] schedule words,
 * [key+240] round count. */
extern void crypto_ossl_aes_encrypt_asm(const unsigned char *in,
                                        unsigned char *out, const unsigned *key);
extern void crypto_ossl_aes_decrypt_asm(const unsigned char *in,
                                        unsigned char *out, const unsigned *key);
extern int crypto_ossl_aes_set_encrypt_key_asm(const unsigned char *userKey,
                                               unsigned bits, unsigned *key);
extern void crypto_ossl_aes_set_enc2dec_key_asm(const unsigned *inp, unsigned *out);
extern void crypto_ossl_chacha20_ctr32_asm(unsigned char *out,
                                           const unsigned char *inp, unsigned len,
                                           const unsigned key[8],
                                           const unsigned counter[4]);

static unsigned load32_le(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) |
           ((unsigned)p[3] << 24);
}

int crypto_ossl_aes_expand_key(crypto_ossl_aes_ctx *ctx,
                               const unsigned char *key, unsigned key_bits)
{
    if (!ctx || !key) return -1;
    if (crypto_ossl_aes_set_encrypt_key_asm(key, key_bits, ctx->rk_enc)) return -1;
    crypto_ossl_aes_set_enc2dec_key_asm(ctx->rk_enc, ctx->rk_dec);
    return 0;
}

void crypto_ossl_aes_encrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[AES_BLOCK],
                                   unsigned char out[AES_BLOCK])
{
    crypto_ossl_aes_encrypt_asm(in, out, ctx->rk_enc);
}

void crypto_ossl_aes_decrypt_block(const crypto_ossl_aes_ctx *ctx,
                                   const unsigned char in[AES_BLOCK],
                                   unsigned char out[AES_BLOCK])
{
    crypto_ossl_aes_decrypt_asm(in, out, ctx->rk_dec);
}

void crypto_ossl_chacha20_xor(unsigned char *buf, unsigned n,
                              const unsigned char key[CHACHA20_KEY],
                              unsigned counter,
                              const unsigned char nonce[CHACHA20_NONCE])
{
    static unsigned char tail[CHACHA20_BLOCK]; /* bounded scratch, see .h */
    unsigned key_words[8], ctr_words[4];
    unsigned full, rest, i;
    if (!buf || !n) return;
    for (i = 0; i < 8; i++) key_words[i] = load32_le(key + 4 * i);
    ctr_words[0] = counter;
    ctr_words[1] = load32_le(nonce);
    ctr_words[2] = load32_le(nonce + 4);
    ctr_words[3] = load32_le(nonce + 8);
    full = n & ~(unsigned)(CHACHA20_BLOCK - 1);
    rest = n - full;
    if (full) {
        crypto_ossl_chacha20_ctr32_asm(buf, buf, full, key_words, ctr_words);
        ctr_words[0] += full / CHACHA20_BLOCK;
    }
    if (rest) {
        /* Zero-padded copy so the assembly always sees a whole block; it
         * writes the full 64 keystream bytes, the tail bytes carry over. */
        for (i = 0; i < CHACHA20_BLOCK; i++) tail[i] = 0;
        for (i = 0; i < rest; i++) tail[i] = buf[full + i];
        crypto_ossl_chacha20_ctr32_asm(tail, tail, CHACHA20_BLOCK,
                                       key_words, ctr_words);
        for (i = 0; i < rest; i++) buf[full + i] = tail[i];
    }
}

static int equal16(const unsigned char *a, const unsigned char *b)
{
    unsigned i;
    for (i = 0; i < 16; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

int crypto_ossl_selftest(void)
{
    static const unsigned char CC_TEXT_V[] = CC_TEXT; /* 114 bytes, RFC 8439 */
    crypto_ossl_aes_ctx ctx;
    unsigned char out[AES_BLOCK];
    unsigned state_check;
    /* The assembly reads the round counts at fixed struct offsets. */
    state_check = (unsigned)sizeof ctx == 488u && (unsigned)sizeof ctx.rk_enc == 240u;
    if (!state_check) return 90;
    if (sizeof CC_TEXT_V - 1 != 114) return 9;
    if (crypto_ossl_aes_expand_key(&ctx, AES_KEY128_V, 128)) return 1;
    crypto_ossl_aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C128_V)) return 1;
    crypto_ossl_aes_decrypt_block(&ctx, AES_C128_V, out);
    if (!equal16(out, AES_PT_V)) return 2;
    if (crypto_ossl_aes_expand_key(&ctx, AES_KEY192_V, 192)) return 3;
    crypto_ossl_aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C192_V)) return 3;
    crypto_ossl_aes_decrypt_block(&ctx, AES_C192_V, out);
    if (!equal16(out, AES_PT_V)) return 4;
    if (crypto_ossl_aes_expand_key(&ctx, AES_KEY256_V, 256)) return 5;
    crypto_ossl_aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C256_V)) return 5;
    crypto_ossl_aes_decrypt_block(&ctx, AES_C256_V, out);
    if (!equal16(out, AES_PT_V)) return 6;
    /* RFC 8439 2.3.2: serialized keystream of the block function. */
    {
        unsigned char ks[CHACHA20_BLOCK];
        unsigned i;
        for (i = 0; i < CHACHA20_BLOCK; i++) ks[i] = 0;
        crypto_ossl_chacha20_xor(ks, CHACHA20_BLOCK, CC_KEY_V, CC_COUNTER,
                                 CC_NONCE_BLOCK_V);
        for (i = 0; i < CHACHA20_BLOCK; i++)
            if (ks[i] != CC_KEYSTREAM_V[i]) return 7;
    }
    /* RFC 8439 2.4.2: encrypt the 114-byte message in place (114 = one
     * full block plus a 50-byte partial, so both wrapper paths run). */
    {
        unsigned char msg[114];
        unsigned i;
        for (i = 0; i < 114; i++) msg[i] = CC_TEXT_V[i];
        crypto_ossl_chacha20_xor(msg, 114, CC_KEY_V, CC_COUNTER, CC_NONCE_TEXT_V);
        for (i = 0; i < 114; i++)
            if (msg[i] != CC_CIPHER_V[i]) return 8;
        crypto_ossl_chacha20_xor(msg, 114, CC_KEY_V, CC_COUNTER, CC_NONCE_TEXT_V);
        for (i = 0; i < 114; i++)
            if (msg[i] != CC_TEXT_V[i]) return 8;
    }
    return 0;
}
