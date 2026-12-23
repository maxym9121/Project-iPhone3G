/* Stage 1.2i-3: C side of the OpenSSL armv4 assembly paths. The entry
 * points below are thin: argument passing only, all cipher work happens
 * in research/vendor/openssl-arm/ossl_aes_armv4.S and ossl_chacha_armv4.S
 * (Apache-2.0; see the vendor README for provenance, adaptations and
 * constant-time status). Byte assembly loops are plain loops the same
 * way research/crypto.c avoids libcalls under -ffreestanding. */
#include "cryptoasm.h"
#include "crypto_vectors.h"
#include "cryptoarm_sha256.h"
#include "cryptoarm_poly1305.h"
#include "cryptoarm_ctr.h"
#include "cryptoarm_gcm.h"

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

/* Stage 1.2j-1 assembly entries (sha1_block_data_order /
 * sha256_block_data_order / poly1305_{init,blocks,emit} /
 * gcm_{gmult,ghash}_4bit). */
extern void crypto_ossl_sha1_block_asm(unsigned h[5],
                                       const unsigned char *in,
                                       unsigned nblocks);
extern void crypto_ossl_sha256_block_asm(unsigned h[8],
                                         const unsigned char *in,
                                         unsigned nblocks);
extern void crypto_ossl_poly1305_init_asm(unsigned *ctx,
                                          const unsigned char *key);
extern void crypto_ossl_poly1305_blocks_asm(unsigned *ctx,
                                            const unsigned char *inp,
                                            unsigned len, unsigned pad);
extern void crypto_ossl_poly1305_emit_asm(unsigned *ctx, unsigned char *mac,
                                          const unsigned char *nonce);
extern void crypto_ossl_gmult_asm(unsigned char xi[16], const unsigned *htable);
extern void crypto_ossl_ghash_asm(unsigned char xi[16], const unsigned *htable,
                                  const unsigned char *inp, unsigned len);

static int crypto_ossl_selftest_1_2j(void);
static void crypto_ossl_ghash_full(const unsigned *htable,
                                   const unsigned char *a, unsigned alen,
                                   const unsigned char *c, unsigned clen,
                                   unsigned char s[16]);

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
    return crypto_ossl_selftest_1_2j();
}

/* Stage 1.2j-1 official vectors and asm==C equality for SHA-1, SHA-256,
 * Poly1305, GHASH, AES-CTR and AES-GCM. Error codes 30..59 (90 = guard).
 * The million-byte RFC 6234 tests stay host-only (sha1_selftest /
 * sha256_selftest_big); everything here is sized for the diagnose
 * budget. */
static int crypto_ossl_selftest_1_2j(void)
{
    static const unsigned char SHA1_ABC[20] = {
        0xa9,0x99,0x3e,0x36,0x47,0x06,0x81,0x6a,0xba,0x3e,
        0x25,0x71,0x78,0x50,0xc2,0x6c,0x9c,0xd0,0xd8,0x9d
    };
    static const unsigned char SHA1_448[20] = {
        0x84,0x98,0x3e,0x44,0x1c,0x3b,0xd2,0x6e,0xba,0xae,
        0x4a,0xa1,0xf9,0x51,0x29,0xe5,0xe5,0x46,0x70,0xf1
    };
    static const unsigned char SHA256_ABC[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,
        0x40,0xde,0x5d,0xae,0x22,0x23,0xb0,0x03,0x61,0xa3,
        0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,
        0x15,0xad
    };
    static const unsigned char SHA256_448[32] = {
        0x24,0x8d,0x6a,0x61,0xd2,0x06,0x38,0xb8,0xe5,0xc0,
        0x26,0x93,0x0c,0x3e,0x60,0x39,0xa3,0x3c,0xe4,0x59,
        0x64,0xff,0x21,0x67,0xf6,0xec,0xed,0xd4,0x19,0xdb,
        0x06,0xc1
    };
    static const char M448[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static const char MABC[] = "abc";
    /* RFC 8439 2.5.2 Poly1305 vector (also in poly1305_selftest). */
    static const unsigned char PK252[32] = {
        0x85,0xd6,0xbe,0x78,0x57,0x55,0x6d,0x33,0x7f,0x44,0x52,0xfe,0x42,0xd5,0x06,0xa8,
        0x01,0x03,0x80,0x8a,0xfb,0x0d,0xb2,0xfd,0x4a,0xbf,0xf6,0xaf,0x41,0x49,0xf5,0x1b
    };
    static const char PM252[] = "Cryptographic Forum Research Group";
    static const unsigned char PT252[16] = {
        0xa8,0x06,0x1d,0xc1,0x30,0x51,0x36,0xc6,0xc2,0x2b,0x8b,0xaf,0x0c,0x01,0x27,0xa9
    };
    /* McGrew-Viega GCM spec Appendix B, cases 3 and 4 (GHASH inputs). */
    static const unsigned char H3[16] = {
        0xb8,0x3b,0x53,0x37,0x08,0xbf,0x53,0x5d,0x0a,0xa6,0xe5,0x29,0x80,0xd5,0x3b,0x78
    };
    static const unsigned char C3[64] = {
        0x42,0x83,0x1e,0xc2,0x21,0x77,0x74,0x24,0x4b,0x72,0x21,0xb7,0x84,0xd0,0xd4,0x9c,
        0xe3,0xaa,0x21,0x2f,0x2c,0x02,0xa4,0xe0,0x35,0xc1,0x7e,0x23,0x29,0xac,0xa1,0x2e,
        0x21,0xd5,0x14,0xb2,0x54,0x66,0x93,0x1c,0x7d,0x8f,0x6a,0x5a,0xac,0x84,0xaa,0x05,
        0x1b,0xa3,0x0b,0x39,0x6a,0x0a,0xac,0x97,0x3d,0x58,0xe0,0x91,0x47,0x3f,0x59,0x85
    };
    static const unsigned char A4[20] = {
        0xfe,0xed,0xfa,0xce,0xde,0xad,0xbe,0xef,0xfe,0xed,
        0xfa,0xce,0xde,0xad,0xbe,0xef,0xab,0xad,0xda,0xd2
    };
    static const unsigned char C4[60] = {
        0x42,0x83,0x1e,0xc2,0x21,0x77,0x74,0x24,0x4b,0x72,0x21,0xb7,0x84,0xd0,0xd4,0x9c,
        0xe3,0xaa,0x21,0x2f,0x2c,0x02,0xa4,0xe0,0x35,0xc1,0x7e,0x23,0x29,0xac,0xa1,0x2e,
        0x21,0xd5,0x14,0xb2,0x54,0x66,0x93,0x1c,0x7d,0x8f,0x6a,0x5a,0xac,0x84,0xaa,0x05,
        0x1b,0xa3,0x0b,0x39,0x6a,0x0a,0xac,0x97,0x3d,0x58,0xe0,0x91
    };
    unsigned char d[32], d2[32], tag[16], s[16];
    unsigned htable[GHASH_HTABLE_WORDS], i;
    crypto_ossl_poly1305_ctx pctx;

    /* SHA-1: assembly against the RFC 6234 digests and the portable C. */
    crypto_ossl_sha1_hash((const unsigned char *)MABC, 3, d);
    for (i = 0; i < 20; i++) if (d[i] != SHA1_ABC[i]) return 30;
    sha1((const unsigned char *)MABC, 3, d2);
    for (i = 0; i < 20; i++) if (d[i] != d2[i]) return 30;
    crypto_ossl_sha1_hash((const unsigned char *)M448, 56, d);
    for (i = 0; i < 20; i++) if (d[i] != SHA1_448[i]) return 30;
    sha1((const unsigned char *)M448, 56, d2);
    for (i = 0; i < 20; i++) if (d[i] != d2[i]) return 30;
    /* SHA-256: assembly against the RFC 6234 digests and the portable C. */
    crypto_ossl_sha256_hash((const unsigned char *)MABC, 3, d);
    for (i = 0; i < 32; i++) if (d[i] != SHA256_ABC[i]) return 31;
    sha256((const unsigned char *)MABC, 3, d2);
    for (i = 0; i < 32; i++) if (d[i] != d2[i]) return 31;
    crypto_ossl_sha256_hash((const unsigned char *)M448, 56, d);
    for (i = 0; i < 32; i++) if (d[i] != SHA256_448[i]) return 31;
    sha256((const unsigned char *)M448, 56, d2);
    for (i = 0; i < 32; i++) if (d[i] != d2[i]) return 31;
    /* Poly1305: assembly (init/update/final, one-shot 34-byte message)
     * against the RFC 8439 2.5.2 tag and the portable C. */
    if (crypto_ossl_poly1305_init(&pctx, PK252)) return 32;
    crypto_ossl_poly1305_update(&pctx, (const unsigned char *)PM252, 34);
    crypto_ossl_poly1305_final(&pctx, PK252 + 16, tag);
    for (i = 0; i < 16; i++) if (tag[i] != PT252[i]) return 32;
    cryptoarm_poly1305(PK252, (const unsigned char *)PM252, 34, tag);
    crypto_ossl_poly1305_init(&pctx, PK252);
    crypto_ossl_poly1305_update(&pctx, (const unsigned char *)PM252, 34);
    crypto_ossl_poly1305_final(&pctx, PK252 + 16, s);
    for (i = 0; i < 16; i++) if (tag[i] != s[i]) return 32;
    /* GHASH: armv4 assembly (Htable + gcm_ghash_4bit) against the
     * portable spec reference, McGrew-Viega cases 3 and 4. */
    cryptoarm_ghash_build_htable(H3, htable);
    crypto_ossl_ghash_full(htable, 0, 0, C3, 64, s);
    cryptoarm_ghash(H3, 0, 0, C3, 64, d);
    for (i = 0; i < 16; i++) if (s[i] != d[i]) return 33;
    crypto_ossl_ghash_full(htable, A4, 20, C4, 60, s);
    cryptoarm_ghash(H3, A4, 20, C4, 60, d);
    for (i = 0; i < 16; i++) if (s[i] != d[i]) return 33;
    /* Portable C reference vector suites (also run on the host). */
    if (sha256_selftest()) return 34;
    if (poly1305_selftest()) return 35;
    if (ghash_selftest()) return 36;
    if (ctr_selftest()) return 37;
    if (gcm_selftest()) return 38;
    return 0;
}

/* ---- Stage 1.2j-1 wrappers ------------------------------------------------ */

static void store32_be(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

void crypto_ossl_sha1_hash(const unsigned char *data, unsigned len,
                           unsigned char out[SHA1_DIGEST])
{
    static unsigned tail[128]; /* padding, at most two blocks */
    unsigned h[5];
    unsigned full, rest, ntail, i, j;
    unsigned char *tb;
    h[0] = 0x67452301u;
    h[1] = 0xefcdab89u;
    h[2] = 0x98badcfeu;
    h[3] = 0x10325476u;
    h[4] = 0xc3d2e1f0u;
    full = len >> 6;
    rest = len & 63u;
    if (full) crypto_ossl_sha1_block_asm(h, data, full);
    /* RFC 6234/FIPS 180-4 padding: 0x80, zeros, 64-bit big-endian bit
     * count; everything past `data` goes through the same block assembly. */
    tb = (unsigned char *)tail;
    ntail = (rest < 56) ? 1 : 2;
    for (i = 0; i < 64 * ntail; i++) tb[i] = 0;
    for (i = 0; i < rest; i++) tb[i] = data[(full << 6) + i];
    tb[rest] = 0x80;
    for (i = 0; i < 4; i++) tb[64 * ntail - 8 + i] = 0; /* high count word 0 */
    {
        unsigned long long bits = (unsigned long long)len << 3;
        for (j = 0; j < 4; j++)
            tb[64 * ntail - 4 + j] = (unsigned char)(bits >> (24 - 8 * j));
    }
    crypto_ossl_sha1_block_asm(h, tb, ntail);
    for (i = 0; i < 5; i++) store32_be(out + 4 * i, h[i]);
}

void crypto_ossl_sha256_hash(const unsigned char *data, unsigned len,
                             unsigned char out[SHA256_DIGEST])
{
    static unsigned tail[128]; /* padding, at most two blocks */
    unsigned h[8];
    unsigned full, rest, ntail, i, j;
    unsigned char *tb;
    h[0] = 0x6a09e667u;
    h[1] = 0xbb67ae85u;
    h[2] = 0x3c6ef372u;
    h[3] = 0xa54ff53au;
    h[4] = 0x510e527fu;
    h[5] = 0x9b05688cu;
    h[6] = 0x1f83d9abu;
    h[7] = 0x5be0cd19u;
    full = len >> 6;
    rest = len & 63u;
    if (full) crypto_ossl_sha256_block_asm(h, data, full);
    tb = (unsigned char *)tail;
    ntail = (rest < 56) ? 1 : 2;
    for (i = 0; i < 64 * ntail; i++) tb[i] = 0;
    for (i = 0; i < rest; i++) tb[i] = data[(full << 6) + i];
    tb[rest] = 0x80;
    for (i = 0; i < 4; i++) tb[64 * ntail - 8 + i] = 0;
    {
        unsigned long long bits = (unsigned long long)len << 3;
        for (j = 0; j < 4; j++)
            tb[64 * ntail - 4 + j] = (unsigned char)(bits >> (24 - 8 * j));
    }
    crypto_ossl_sha256_block_asm(h, tb, ntail);
    for (i = 0; i < 8; i++) store32_be(out + 4 * i, h[i]);
}

int crypto_ossl_poly1305_init(crypto_ossl_poly1305_ctx *ctx,
                              const unsigned char key[16])
{
    if (!ctx || !key) return -1;
    /* The assembly zeroes its context itself and stores the masked key
     * words; is_base2_26 is written as 0 (only path on this target). */
    crypto_ossl_poly1305_init_asm(ctx->opaque, key);
    ctx->fill = 0;
    return 0;
}

void crypto_ossl_poly1305_update(crypto_ossl_poly1305_ctx *ctx,
                                 const unsigned char *data, unsigned len)
{
    unsigned i;
    if (!ctx || !data) return;
    while (len) {
        if (ctx->fill == 0 && len >= 16) {
            /* Whole blocks: the implicit 2^128 hibit is on (pad = 1). */
            crypto_ossl_poly1305_blocks_asm(ctx->opaque, data,
                                            len & ~15u, 1u);
            data += len & ~15u;
            len &= 15u;
        } else {
            while (len && ctx->fill < 16) {
                ctx->buf[ctx->fill++] = *data++;
                len--;
            }
            if (ctx->fill == 16) {
                crypto_ossl_poly1305_blocks_asm(ctx->opaque, ctx->buf, 16, 1u);
                ctx->fill = 0;
            }
        }
    }
}

void crypto_ossl_poly1305_final(crypto_ossl_poly1305_ctx *ctx,
                                const unsigned char s[16],
                                unsigned char mac[16])
{
    unsigned i;
    if (!ctx || !s || !mac) return;
    if (ctx->fill) {
        /* Partial tail: append 0x01, zero-pad, NO hibit (pad = 0). */
        for (i = ctx->fill; i < 16; i++) ctx->buf[i] = 0;
        ctx->buf[ctx->fill] = 1;
        crypto_ossl_poly1305_blocks_asm(ctx->opaque, ctx->buf, 16, 0u);
    }
    crypto_ossl_poly1305_emit_asm(ctx->opaque, mac, s);
}

/* GHASH over (a, c) through the armv4 assembly: XOR-absorb the length
 * block per SP 800-38D, one gmult per block. The gmult/ghash asm entries
 * themselves are declared above and defined in ossl_ghash_armv4.S. */
static void crypto_ossl_ghash_full(const unsigned *htable,
                                   const unsigned char *a, unsigned alen,
                                   const unsigned char *c, unsigned clen,
                                   unsigned char s[16]);

void crypto_ossl_ghash_over(const unsigned *htable,
                            const unsigned char *a, unsigned alen,
                            const unsigned char *c, unsigned clen,
                            unsigned char s[16])
{
    crypto_ossl_ghash_full(htable, a, alen, c, clen, s);
}

static void crypto_ossl_ghash_full(const unsigned *htable,
                                   const unsigned char *a, unsigned alen,
                                   const unsigned char *c, unsigned clen,
                                   unsigned char s[16])
{
    unsigned char xi[16];
    unsigned i, n, k;
    unsigned char lenblock[16];
    for (i = 0; i < 16; i++) xi[i] = 0;
    for (i = 0; i < alen; i += 16) {
        n = alen - i;
        if (n > 16) n = 16;
        for (k = 0; k < n; k++) xi[k] ^= a[i + k];
        crypto_ossl_gmult_asm(xi, htable);
    }
    for (i = 0; i < clen; i += 16) {
        n = clen - i;
        if (n > 16) n = 16;
        for (k = 0; k < n; k++) xi[k] ^= c[i + k];
        crypto_ossl_gmult_asm(xi, htable);
    }
    for (k = 0; k < 16; k++) lenblock[k] = 0;
    store32_be(lenblock + 4, alen << 3);
    store32_be(lenblock + 12, clen << 3);
    for (k = 0; k < 16; k++) xi[k] ^= lenblock[k];
    crypto_ossl_gmult_asm(xi, htable);
    for (k = 0; k < 16; k++) s[k] = xi[k];
}
