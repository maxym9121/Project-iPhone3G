/* Stage 1.2j-1: AES-GCM composition (SP 800-38D section 7) over the
 * existing AES paths (portable C and OpenSSL armv4 assembly) and
 * cryptoarm_ghash. Data-plane counter: SP 800-38D increments the right
 * 32 bits of the 16-byte counter block; J0 = IV || 0^31 || 1 for a
 * 12-byte IV, GHASH(H, {}, IV) otherwise (covers the 8-byte IV test
 * case). */
#include "cryptoarm_gcm.h"

static void gcm_block(const cryptoarm_gcm_ctx *ctx, const unsigned char in[16],
                      unsigned char out[16])
{
    if (ctx->use_asm)
        crypto_ossl_aes_encrypt_block(&ctx->octx, in, out);
    else
        aes_encrypt_block(&ctx->aes, in, out);
}

static void ctr32_incr(unsigned char ctr[16])
{
    unsigned i;
    for (i = 16; i > 12; i--) {
        if (++ctr[i - 1]) break;
    }
}

int cryptoarm_gcm_init(cryptoarm_gcm_ctx *ctx, int use_asm,
                       const unsigned char *key, unsigned key_bits)
{
    unsigned char hblock[GHASH_BLOCK];
    unsigned i;
    if (!ctx || !key) return -1;
    ctx->use_asm = use_asm;
    if (use_asm) {
        if (crypto_ossl_aes_expand_key(&ctx->octx, key, key_bits)) return -1;
    } else {
        if (aes_expand_key(&ctx->aes, key, key_bits)) return -1;
    }
    /* H = E(K, 0^128) (SP 800-38D 7.3); the Htable is key-dependent only
     * (built before any message byte exists, see cryptoarm_ghash.h). */
    for (i = 0; i < GHASH_BLOCK; i++) hblock[i] = 0;
    gcm_block(ctx, hblock, hblock);
    for (i = 0; i < GHASH_BLOCK; i++) ctx->h[i] = hblock[i];
    cryptoarm_ghash_build_htable(ctx->h, ctx->htable);
    return 0;
}

static void gcm_j0(const cryptoarm_gcm_ctx *ctx, const unsigned char *iv,
                   unsigned iv_len, unsigned char j0[16])
{
    unsigned i;
    if (iv_len == 12) {
        for (i = 0; i < 12; i++) j0[i] = iv[i];
        j0[12] = 0;
        j0[13] = 0;
        j0[14] = 0;
        j0[15] = 1;
    } else {
        cryptoarm_ghash(ctx->h, 0, 0, iv, iv_len, j0);
    }
}

/* Constant-time 16-byte compare: returns 1 on equal, never early-exits
 * on the secret (the tag). */
static int ct_eq16(const unsigned char *a, const unsigned char *b)
{
    unsigned diff = 0, i;
    for (i = 0; i < 16; i++) diff |= (unsigned)a[i] ^ (unsigned)b[i];
    return diff == 0;
}

/* Tag mask E(K, J0) plus GHASH(H, A, buf) — buf must hold the
 * ciphertext when this runs. The use_asm path runs the armv4 GHASH
 * assembly (gcm_gmult_4bit per block) over the same Htable layout; the
 * C path runs the portable spec reference. */
static void gcm_mask_ghash(const cryptoarm_gcm_ctx *ctx,
                           const unsigned char *aad, unsigned aad_len,
                           const unsigned char *buf, unsigned len,
                           const unsigned char j0[16], unsigned char s[16],
                           unsigned char ctagbuf[16])
{
    gcm_block(ctx, j0, ctagbuf);
    if (ctx->use_asm)
        crypto_ossl_ghash_over(ctx->htable, aad, aad_len, buf, len, s);
    else
        cryptoarm_ghash(ctx->h, aad, aad_len, buf, len, s);
}

/* CTR data plane: XORs buf in place with the keystream from incr32(J0)
 * (SP 800-38D: C = GCTR(K, incr(J0), P)); keystream cache is local. */
static void gcm_ctr_xor(const cryptoarm_gcm_ctx *ctx, unsigned char *buf,
                        unsigned len, const unsigned char j0[16])
{
    unsigned char ek[16];
    unsigned char ctr[16];
    unsigned pos, i;

    for (i = 0; i < 16; i++) ctr[i] = j0[i];
    ctr32_incr(ctr);
    pos = 0;
    for (i = 0; i < len; i++) {
        if (pos == 0) {
            gcm_block(ctx, ctr, ek);
            ctr32_incr(ctr);
        }
        buf[i] ^= ek[pos++];
        if (pos == 16) pos = 0;
    }
}

void cryptoarm_gcm_encrypt(cryptoarm_gcm_ctx *ctx, const unsigned char *iv,
                           unsigned iv_len, const unsigned char *aad,
                           unsigned aad_len, unsigned char *buf, unsigned len,
                           unsigned char tag[GCM_TAG])
{
    unsigned char j0[16], s[16], ctag[16];
    unsigned i;
    gcm_j0(ctx, iv, iv_len, j0);
    gcm_ctr_xor(ctx, buf, len, j0); /* buf now holds the ciphertext */
    gcm_mask_ghash(ctx, aad, aad_len, buf, len, j0, s, ctag);
    for (i = 0; i < 16; i++) tag[i] = (unsigned char)(s[i] ^ ctag[i]);
}

int cryptoarm_gcm_decrypt(cryptoarm_gcm_ctx *ctx, const unsigned char *iv,
                          unsigned iv_len, const unsigned char *aad,
                          unsigned aad_len, unsigned char *buf, unsigned len,
                          const unsigned char tag[GCM_TAG])
{
    unsigned char j0[16], s[16], ctag[16], want[16];
    unsigned i, diff;
    gcm_j0(ctx, iv, iv_len, j0);
    /* GHASH over the ciphertext BEFORE any keystream touches buf. */
    gcm_mask_ghash(ctx, aad, aad_len, buf, len, j0, s, ctag);
    for (i = 0; i < 16; i++) want[i] = (unsigned char)(s[i] ^ ctag[i]);
    diff = 0;
    for (i = 0; i < 16; i++) diff |= (unsigned)want[i] ^ (unsigned)tag[i];
    if (diff) return -1; /* constant-time compare above, one branch here */
    gcm_ctr_xor(ctx, buf, len, j0); /* tag ok: decrypt in place */
    return 0;
}

/* gcm_selftest below uses a local runner over the McGrew-Viega cases;
 * tag checks are constant-time via ct_eq16. */
static int eq16(const unsigned char *a, const unsigned char *b)
{
    return ct_eq16(a, b);
}

static int gcm_case(cryptoarm_gcm_ctx *ctx, int use_asm,
                    const char *khex, unsigned kbits,
                    const char *ivhex, unsigned ivlen,
                    const char *ahex, unsigned alen,
                    const char *phex, const char *thex, unsigned plen)
{
    static unsigned char key[32], iv[GCM_MAX_IV], aad[GCM_MAX_IV], pt[64],
        tag[GCM_TAG], want[GCM_TAG];
    unsigned i;
    unsigned hi, lo;
    /* hex helper inline (same transcription style as cryptoarm_ctr.c) */
    #define SETHEX(dst, src, n)                                    \
        do {                                                       \
            for (i = 0; i < (n); i++) {                            \
                hi = (unsigned)(src)[2 * i];                       \
                lo = (unsigned)(src)[2 * i + 1];                   \
                hi = (hi >= '0' && hi <= '9') ? hi - '0' : (hi & 15) + 9; \
                lo = (lo >= '0' && lo <= '9') ? lo - '0' : (lo & 15) + 9; \
                (dst)[i] = (unsigned char)((hi << 4) | lo);        \
            }                                                      \
        } while (0)
    SETHEX(key, khex, kbits / 8);
    SETHEX(iv, ivhex, ivlen);
    SETHEX(aad, ahex, alen);
    SETHEX(pt, phex, plen);
    SETHEX(want, thex, 16);
    #undef SETHEX
    if (cryptoarm_gcm_init(ctx, use_asm, key, kbits)) return -1;
    cryptoarm_gcm_encrypt(ctx, iv, ivlen, alen ? aad : 0, alen, pt, plen, tag);
    if (!eq16(tag, want)) return 1;
    if (cryptoarm_gcm_init(ctx, use_asm, key, kbits)) return -1;
    if (cryptoarm_gcm_decrypt(ctx, iv, ivlen, alen ? aad : 0, alen, pt, plen,
                              tag)) return 2;
    if (cryptoarm_gcm_init(ctx, use_asm, key, kbits)) return -1;
    cryptoarm_gcm_encrypt(ctx, iv, ivlen, alen ? aad : 0, alen, pt, plen, tag);
    /* Tampered tag must fail (and leave the ciphertext intact). */
    tag[0] ^= 1;
    if (cryptoarm_gcm_decrypt(ctx, iv, ivlen, alen ? aad : 0, alen, pt, plen,
                              tag) == 0) return 3;
    tag[0] ^= 1;
    return 0;
}

static int gcm_vectors(int path);

int gcm_selftest_c(void)
{
    return gcm_vectors(0);
}

int gcm_selftest_asm(void)
{
    return gcm_vectors(1);
}

int gcm_selftest(void)
{
    int rc = gcm_selftest_c();
    if (rc) return rc;
    return gcm_selftest_asm();
}

static int gcm_vectors(int path)
{
    static cryptoarm_gcm_ctx ctx;
    static const char K1[] = "00000000000000000000000000000000";
    static const char K13[] = "00000000000000000000000000000000"
                             "00000000000000000000000000000000";
    static const char K3[] = "feffe9928665731c6d6a8f9467308308";
    static const char K15[] = "feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308";
    static const char IV1[] = "000000000000000000000000";
    static const char IV5[] = "cafebabefacedbad"; /* 8 bytes, case 5 */
    static const char IV3[] = "cafebabefacedbaddecaf888";
    static const char P0[] = ""; /* empty plaintext */
    static const char P1[] = "00000000000000000000000000000000";
    static const char P3[] =
        "d9313225f88406e5a55909c5aff5269a"
        "86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525"
        "b16aedf5aa0de657ba637b391aafd255";
    static const char P4[] =
        "d9313225f88406e5a55909c5aff5269a"
        "86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525"
        "b16aedf5aa0de657ba637b39"; /* 60 bytes */
    static const char A4[] = "feedfacedeadbeeffeedfacedeadbeefabaddad2";
    static const char T1[] = "58e2fccefa7e3061367f1d57a4e7455a";
    static const char T2[] = "ab6e47d42cec13bdf53a67b21257bddf";
    static const char T3[] = "4d5c2af327cd64a62cf35abd2ba6fab4";
    static const char T4[] = "5bc94fbc3221a5db94fae95ae7121a47";
    static const char T5[] = "3612d2e79e3b0785561be14aaca2fccb";
    static const char T13[] = "530f8afbc74536b9a963b4f1c4cb738b";
    static const char T14[] = "d0d1c8a799996bf0265b98b5d48ab919";
    static const char T15[] = "b094dac5d93471bdec1a502270e3cc6c";
    static const char T16[] = "76fc6ece0f4e1768cddf8853bb2d551b";
    int rc;

    rc = gcm_case(&ctx, path, K1, 128, IV1, 12, "", 0, P0, T1, 0);
    if (rc) return 1 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K1, 128, IV1, 12, "", 0, P1, T2, 16);
    if (rc) return 3 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K3, 128, IV3, 12, "", 0, P3, T3, 64);
    if (rc) return 5 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K3, 128, IV3, 12, A4, 20, P4, T4, 60);
    if (rc) return 7 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K3, 128, IV5, 8, A4, 20, P4, T5, 60);
    if (rc) return 9 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K13, 256, IV1, 12, "", 0, P0, T13, 0);
    if (rc) return 11 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K13, 256, IV1, 12, "", 0, P1, T14, 16);
    if (rc) return 13 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K15, 256, IV3, 12, "", 0, P3, T15, 64);
    if (rc) return 15 + path + 100 * rc;
    rc = gcm_case(&ctx, path, K15, 256, IV3, 12, A4, 20, P4, T16, 60);
    if (rc) return 17 + path + 100 * rc;
    return 0;
}
