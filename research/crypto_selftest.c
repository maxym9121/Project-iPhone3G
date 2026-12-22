/* Stage 1.2g-9: official known-answer tests for research/crypto.c, shared
 * by the host benchmark and the guest CryptoTest diagnostic. Returns 0 when
 * every vector passes, or a small deterministic error code naming the
 * failing vector (see the checks below). */
#include "crypto.h"
#include "crypto_vectors.h"

static int equal16(const unsigned char *a, const unsigned char *b)
{
    for (unsigned i = 0; i < 16; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

int crypto_selftest(void)
{
    static const unsigned char CC_TEXT_V[] = CC_TEXT; /* 114 bytes, RFC 8439 */
    aes_ctx ctx;
    unsigned char out[16];
    if (sizeof CC_TEXT_V - 1 != 114) return 9;
    if (aes_expand_key(&ctx, AES_KEY128_V, 128)) return 1;
    aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C128_V)) return 1;
    aes_decrypt_block(&ctx, AES_C128_V, out);
    if (!equal16(out, AES_PT_V)) return 2;
    if (aes_expand_key(&ctx, AES_KEY192_V, 192)) return 3;
    aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C192_V)) return 3;
    aes_decrypt_block(&ctx, AES_C192_V, out);
    if (!equal16(out, AES_PT_V)) return 4;
    if (aes_expand_key(&ctx, AES_KEY256_V, 256)) return 5;
    aes_encrypt_block(&ctx, AES_PT_V, out);
    if (!equal16(out, AES_C256_V)) return 5;
    aes_decrypt_block(&ctx, AES_C256_V, out);
    if (!equal16(out, AES_PT_V)) return 6;
    /* RFC 8439 2.3.2: serialized keystream of the block function. */
    {
        unsigned state[16];
        unsigned char ks[64];
        chacha20_init(state, CC_KEY_V, CC_COUNTER, CC_NONCE_BLOCK_V);
        chacha20_block(state, ks);
        for (unsigned i = 0; i < 64; i++)
            if (ks[i] != CC_KEYSTREAM_V[i]) return 7;
    }
    /* RFC 8439 2.4.2: encrypt the 114-byte message in place. */
    {
        unsigned char msg[114];
        for (unsigned i = 0; i < 114; i++) msg[i] = CC_TEXT_V[i];
        chacha20_xor(msg, 114, CC_KEY_V, CC_COUNTER, CC_NONCE_TEXT_V);
        for (unsigned i = 0; i < 114; i++)
            if (msg[i] != CC_CIPHER_V[i]) return 8;
        chacha20_xor(msg, 114, CC_KEY_V, CC_COUNTER, CC_NONCE_TEXT_V);
        for (unsigned i = 0; i < 114; i++)
            if (msg[i] != CC_TEXT_V[i]) return 8;
    }
    return 0;
}
