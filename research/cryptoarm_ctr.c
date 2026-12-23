/* Stage 1.2j-1: AES-CTR core over the existing AES implementations. */
#include "cryptoarm_ctr.h"

static void ctr_incr(unsigned char ctr[16], unsigned width)
{
    unsigned i;
    if (width == CTR_WIDTH_32) {
        /* RFC 3686 section 4 / SP 800-38D: big-endian increment of the
         * least significant 32 bits only. */
        for (i = 16; i > 12; i--) {
            if (++ctr[i - 1]) break;
        }
        /* i==12 with a zero byte means a 2^32 wrap into bytes 12.. — the
         * GCM/RFC 3686 message length limit makes this unreachable for a
         * single counter block chain; left as documented behaviour. */
    } else {
        /* NIST SP 800-38A: big-endian increment of the whole block. */
        for (i = 16; i > 0; i--) {
            if (++ctr[i - 1]) break;
        }
    }
}

int cryptoarm_ctr_init(cryptoarm_ctr_ctx *ctx, int use_asm,
                       const unsigned char *key, unsigned key_bits,
                       const unsigned char icn[16], unsigned ctr_width)
{
    unsigned i;
    if (!ctx || !key || !icn) return -1;
    if (ctr_width != CTR_WIDTH_128 && ctr_width != CTR_WIDTH_32) return -1;
    if (use_asm) {
        if (crypto_ossl_aes_expand_key(&ctx->octx, key, key_bits)) return -1;
    } else {
        if (aes_expand_key(&ctx->aes, key, key_bits)) return -1;
    }
    for (i = 0; i < 16; i++) {
        ctx->icn[i] = icn[i];
        ctx->ctr[i] = icn[i];
        ctx->ek[i] = 0;
    }
    ctx->pos = 0;
    ctx->ctr_width = ctr_width;
    ctx->use_asm = use_asm;
    return 0;
}

static void ctr_block(cryptoarm_ctr_ctx *ctx, const unsigned char ctr[16],
                      unsigned char ek[16])
{
    if (ctx->use_asm)
        crypto_ossl_aes_encrypt_block(&ctx->octx, ctr, ek);
    else
        aes_encrypt_block(&ctx->aes, ctr, ek);
}

void cryptoarm_ctr_xor(cryptoarm_ctr_ctx *ctx, unsigned char *buf, unsigned n)
{
    unsigned i;
    if (!ctx || !buf) return;
    for (i = 0; i < n; i++) {
        if (ctx->pos == 0) {
            ctr_block(ctx, ctx->ctr, ctx->ek);
            ctr_incr(ctx->ctr, ctx->ctr_width);
        }
        buf[i] ^= ctx->ek[ctx->pos++];
        if (ctx->pos == 16) ctx->pos = 0;
    }
}

static int eqn(const unsigned char *a, const unsigned char *b, unsigned n)
{
    unsigned diff = 0, i;
    for (i = 0; i < n; i++) diff |= (unsigned)a[i] ^ (unsigned)b[i];
    return diff == 0;
}

static void sethex(unsigned char *out, const char *hex, unsigned n)
{
    unsigned i, hi, lo;
    for (i = 0; i < n; i++) {
        hi = (unsigned)hex[2 * i];
        lo = (unsigned)hex[2 * i + 1];
        hi = (hi >= '0' && hi <= '9') ? hi - '0' : (hi & 15) + 9;
        lo = (lo >= '0' && lo <= '9') ? lo - '0' : (lo & 15) + 9;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
}

static int ctr_vector(int use_asm, const char *key_hex, unsigned key_bits,
                      const char *icn_hex, unsigned width,
                      const char *pt_hex, const char *ct_hex, unsigned len)
{
    static unsigned char pt[64], ct[64], icn[16], key[32];
    cryptoarm_ctr_ctx ctx;
    sethex(key, key_hex, key_bits / 8);
    sethex(icn, icn_hex, 16);
    sethex(pt, pt_hex, len);
    sethex(ct, ct_hex, len);
    if (cryptoarm_ctr_init(&ctx, use_asm, key, key_bits, icn, width)) return -1;
    cryptoarm_ctr_xor(&ctx, pt, len);
    if (!eqn(pt, ct, len)) return 1; /* ciphertext mismatch */
    if (cryptoarm_ctr_init(&ctx, use_asm, key, key_bits, icn, width)) return -1;
    cryptoarm_ctr_xor(&ctx, pt, len); /* back to the plaintext */
    if (eqn(pt, ct, len)) return 2; /* still ciphertext: decrypt failed */
    return 0;
}

static int ctr_vectors(int path);

int ctr_selftest_c(void)
{
    return ctr_vectors(0);
}

int ctr_selftest_asm(void)
{
    return ctr_vectors(1);
}

int ctr_selftest(void)
{
    int rc = ctr_selftest_c();
    if (rc) return rc;
    return ctr_selftest_asm();
}

static int ctr_vectors(int path)
{
    static const char SP_KEY128[] = "2b7e151628aed2a6abf7158809cf4f3c";
    static const char SP_KEY192[] = "8e73b0f7da0e6452c810f32b809079e562f8ead2522c6b7b";
    static const char SP_KEY256[] = "603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4";
    /* SP 800-38A F.5 shared initial counter and plaintext. */
    static const char SP_ICN[] = "f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff";
    static const char SP_PT[] =
        "6bc1bee22e409f96e93d7e117393172a"
        "ae2d8a571e03ac9c9eb76fac45af8e51"
        "30c81c46a35ce411e5fbc1191a0a52ef"
        "f69f2445df4f9b17ad2b417be66c3710";
    static const char SP_CT128[] =
        "874d6191b620e3261bef6864990db6ce"
        "9806f66b7970fdff8617187bb9fffdff"
        "5ae4df3edbd5d35e5b4f09020db03eab"
        "1e031dda2fbe03d1792170a0f3009cee";
    static const char SP_CT192[] =
        "1abc932417521ca24f2b0459fe7e6e0b"
        "090339ec0aa6faefd5ccc2c6f4ce8e94"
        "1e36b26bd1ebc670d1bd1d665620abf7"
        "4f78a7f6d29809585a97daec58c6b050";
    static const char SP_CT256[] =
        "601ec313775789a5b7a7f504bbf3d228"
        "f443e3ca4d62b59aca84e990cacaf5c5"
        "2b0930daa23de94ce87017ba2d84988d"
        "dfc9c58db67aada613c2dd08457941a6";
    /* RFC 3686 section 6: counter blocks assembled from nonce || IV || 1. */
    static const char R36_KEY1[] = "ae6852f8121067cc4bf7a5765577f39e";
    static const char R36_CB1[] = "00000030000000000000000000000001";
    static const char R36_PT1[] = "53696e676c6520626c6f636b206d7367"; /* "Single block msg" */
    static const char R36_CT1[] = "e4095d4fb7a7b3792d6175a3261311b8";
    static const char R36_KEY3[] = "7691be035e5020a8ac6e618529f9a0dc";
    static const char R36_CB3[] = "00e0017b27777f3f4a1786f000000001";
    static const char R36_PT3[] =
        "000102030405060708090a0b0c0d0e0f"
        "101112131415161718191a1b1c1d1e1f"
        "20212223";
    static const char R36_CT3[] =
        "c1cf48a89f2ffdd9cf4652e9efdb72d7"
        "4540a42bde6d7836d59a5ceaaef31053"
        "25b2072f";
    static const char R36_KEY9[] =
        "ff7a617ce69148e4f1726e2f43581de2"
        "aa62d9f805532edff1eed687fb54153d";
    static const char R36_CB9[] = "001cc5b751a51d70a1c1114800000001";
    static const char R36_PT9[] =
        "000102030405060708090a0b0c0d0e0f"
        "101112131415161718191a1b1c1d1e1f"
        "20212223";
    static const char R36_CT9[] =
        "eb6c52821d0bbbf7ce7594462aca4faa"
        "b407df866569fd07f48cc0b583d6071f"
        "1ec0e6b8";
    int rc;

    rc = ctr_vector(path, SP_KEY128, 128, SP_ICN, CTR_WIDTH_128,
                    SP_PT, SP_CT128, 64);
    if (rc) return 1 + path + 100 * rc;
    rc = ctr_vector(path, SP_KEY192, 192, SP_ICN, CTR_WIDTH_128,
                    SP_PT, SP_CT192, 64);
    if (rc) return 3 + path + 100 * rc;
    rc = ctr_vector(path, SP_KEY256, 256, SP_ICN, CTR_WIDTH_128,
                    SP_PT, SP_CT256, 64);
    if (rc) return 5 + path + 100 * rc;
    rc = ctr_vector(path, R36_KEY1, 128, R36_CB1, CTR_WIDTH_32,
                    R36_PT1, R36_CT1, 16);
    if (rc) return 7 + path + 100 * rc;
    rc = ctr_vector(path, R36_KEY3, 128, R36_CB3, CTR_WIDTH_32,
                    R36_PT3, R36_CT3, 36);
    if (rc) return 9 + path + 100 * rc;
    rc = ctr_vector(path, R36_KEY9, 256, R36_CB9, CTR_WIDTH_32,
                    R36_PT9, R36_CT9, 36);
    if (rc) return 11 + path + 100 * rc;
    return 0;
}
