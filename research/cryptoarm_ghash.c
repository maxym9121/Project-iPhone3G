/* Stage 1.2j-1: GHASH C reference (spec algorithm) and the OpenSSL-
 * compatible Htable builder. The reference multiply is the plain
 * shift-and-reduce loop over the reflected GF(2^128) representation
 * (SP 800-38D section 6.3, "Algorithm 1"-style, MSB-first over X); the
 * table builder is ported from OpenSSL crypto/modes/gcm128.c
 * (gcm_init_4bit, Apache-2.0) with the little-endian dword swap the
 * ARMv4 assembly expects. Deliberately simple: the assembly is the
 * measured path. */
#include "cryptoarm_ghash.h"

typedef unsigned long long u64c;

static void xor16(unsigned char *dst, const unsigned char *src)
{
    unsigned i;
    for (i = 0; i < 16; i++) dst[i] ^= src[i];
}

static int getbit(const unsigned char *p, unsigned idx /* 0 = MSB */)
{
    return (p[idx >> 3] >> (7 - (idx & 7))) & 1;
}

void cryptoarm_gf128_mul(const unsigned char x[GHASH_BLOCK],
                         const unsigned char h[GHASH_BLOCK],
                         unsigned char out[GHASH_BLOCK])
{
    unsigned char v[GHASH_BLOCK];
    unsigned char z[GHASH_BLOCK];
    unsigned i, j;

    for (i = 0; i < 16; i++) { z[i] = 0; v[i] = h[i]; }
    for (i = 0; i < 128; i++) {
        if (getbit(x, i)) xor16(z, v);
        /* v = v >> 1 over the big-endian byte view: v[0] holds the most
         * significant bits, so each byte's new bit 7 is the old bit 0 of
         * the byte BELOW it in significance (v[j-1], ascending j); the
         * discarded value LSB is the old v[15] bit 0. XOR R =
         * 0xe1 || 0^120 when that LSB was 1. */
        {
            unsigned lsb = v[15] & 1u;
            unsigned char carry = 0;
            for (j = 0; j < 16; j++) {
                unsigned char out0 = (unsigned char)(v[j] & 1u);
                v[j] = (unsigned char)((v[j] >> 1) | (unsigned char)(carry << 7));
                carry = out0;
            }
            if (lsb) v[0] ^= 0xe1u;
        }
    }
    for (i = 0; i < 16; i++) out[i] = z[i];
}

static void put32_be(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void load_be64(const unsigned char *p, u64c *v)
{
    unsigned i;
    u64c acc = 0;
    for (i = 0; i < 8; i++) acc = (acc << 8) | p[i];
    *v = acc;
}

void cryptoarm_ghash(const unsigned char h[GHASH_BLOCK],
                     const unsigned char *a, unsigned alen,
                     const unsigned char *c, unsigned clen,
                     unsigned char y[GHASH_BLOCK])
{
    unsigned char buf[GHASH_BLOCK];
    unsigned i, n;

    for (i = 0; i < 16; i++) y[i] = 0;
    for (i = 0; i < alen; i += n) {
        n = alen - i;
        unsigned k;
        if (n > GHASH_BLOCK) n = GHASH_BLOCK;
        for (k = 0; k < n; k++) buf[k] = a[i + k];
        for (k = n; k < GHASH_BLOCK; k++) buf[k] = 0;
        xor16(y, buf);
        cryptoarm_gf128_mul(y, h, y);
    }
    for (i = 0; i < clen; i += n) {
        n = clen - i;
        unsigned k;
        if (n > GHASH_BLOCK) n = GHASH_BLOCK;
        for (k = 0; k < n; k++) buf[k] = c[i + k];
        for (k = n; k < GHASH_BLOCK; k++) buf[k] = 0;
        xor16(y, buf);
        cryptoarm_gf128_mul(y, h, y);
    }
    /* len(A) || len(C), bit lengths, big-endian 64-bit halves. */
    for (i = 0; i < 16; i++) buf[i] = 0;
    put32_be(buf, alen >> 29);
    put32_be(buf + 8, clen >> 29);
    put32_be(buf + 4, alen << 3);
    put32_be(buf + 12, clen << 3);
    xor16(y, buf);
    cryptoarm_gf128_mul(y, h, y);
}

/* REDUCE1BIT from OpenSSL gcm128.c (32-bit branch): V = V*x mod the GCM
 * polynomial, u128 held as {hi, lo} of u64. */
#define REDUCE1BIT(vhi, vlo)                                    \
    do {                                                        \
        u64c t = (u64c)(0xe1000000u & (0u - (unsigned)(vlo & 1)));   \
        vlo = (vhi << 63) | (vlo >> 1);                         \
        vhi = (vhi >> 1) ^ (t << 32);                           \
    } while (0)

void cryptoarm_ghash_build_htable(const unsigned char h[GHASH_BLOCK],
                                  unsigned htable[GHASH_HTABLE_WORDS])
{
    /* Ported from OpenSSL crypto/modes/gcm128.c gcm_init_4bit
     * (openssl-3.5 branch, Apache-2.0), including the ARM little-endian
     * dword swap the armv4 assembly expects: entry j then holds
     * [lo.w0, lo.w1, hi.w0, hi.w1] of the true GF(2^128) value. */
    u64c hi[16], lo[16];
    u64c vh, vl;
    unsigned i;

    hi[0] = 0;
    lo[0] = 0;
    load_be64(h, &vh);
    load_be64(h + 8, &vl);
    hi[8] = vh; lo[8] = vl;
    REDUCE1BIT(vh, vl);
    hi[4] = vh; lo[4] = vl;
    REDUCE1BIT(vh, vl);
    hi[2] = vh; lo[2] = vl;
    REDUCE1BIT(vh, vl);
    hi[1] = vh; lo[1] = vl;
    hi[3] = hi[1] ^ hi[2]; lo[3] = lo[1] ^ lo[2];
    vh = hi[4]; vl = lo[4];
    hi[5] = vh ^ hi[1]; lo[5] = vl ^ lo[1];
    hi[6] = vh ^ hi[2]; lo[6] = vl ^ lo[2];
    hi[7] = vh ^ hi[3]; lo[7] = vl ^ lo[3];
    vh = hi[8]; vl = lo[8];
    for (i = 9; i < 16; i++) {
        unsigned j = i - 8;
        hi[i] = vh ^ hi[j]; lo[i] = vl ^ lo[j];
    }
    /* The swap: store [lo.w0, lo.w1, hi.w0, hi.w1] little-endian. */
    for (i = 0; i < 16; i++) {
        htable[4 * i + 0] = (unsigned)(lo[i] & 0xffffffffu);
        htable[4 * i + 1] = (unsigned)(lo[i] >> 32);
        htable[4 * i + 2] = (unsigned)(hi[i] & 0xffffffffu);
        htable[4 * i + 3] = (unsigned)(hi[i] >> 32);
    }
}

static int eq16(const unsigned char *a, const unsigned char *b)
{
    unsigned diff = 0, i;
    for (i = 0; i < 16; i++) diff |= (unsigned)a[i] ^ (unsigned)b[i];
    return diff == 0;
}

int ghash_selftest(void)
{
    /* McGrew-Viega GCM spec Appendix B values, verbatim. */
    static const unsigned char H3[16] = {
        0xb8,0x3b,0x53,0x37,0x08,0xbf,0x53,0x5d,0x0a,0xa6,0xe5,0x29,0x80,0xd5,0x3b,0x78
    };
    static const unsigned char C3[64] = { /* Test Case 3 ciphertext */
        0x42,0x83,0x1e,0xc2,0x21,0x77,0x74,0x24,0x4b,0x72,0x21,0xb7,0x84,0xd0,0xd4,0x9c,
        0xe3,0xaa,0x21,0x2f,0x2c,0x02,0xa4,0xe0,0x35,0xc1,0x7e,0x23,0x29,0xac,0xa1,0x2e,
        0x21,0xd5,0x14,0xb2,0x54,0x66,0x93,0x1c,0x7d,0x8f,0x6a,0x5a,0xac,0x84,0xaa,0x05,
        0x1b,0xa3,0x0b,0x39,0x6a,0x0a,0xac,0x97,0x3d,0x58,0xe0,0x91,0x47,0x3f,0x59,0x85
    };
    static const unsigned char G3[16] = {
        0x7f,0x1b,0x32,0xb8,0x1b,0x82,0x0d,0x02,0x61,0x4f,0x88,0x95,0xac,0x1d,0x4e,0xac
    };
    static const unsigned char A4[20] = { /* Test Case 4 AAD */
        0xfe,0xed,0xfa,0xce,0xde,0xad,0xbe,0xef,0xfe,0xed,
        0xfa,0xce,0xde,0xad,0xbe,0xef,0xab,0xad,0xda,0xd2
    };
    static const unsigned char C4[60] = { /* Test Case 4 ciphertext */
        0x42,0x83,0x1e,0xc2,0x21,0x77,0x74,0x24,0x4b,0x72,0x21,0xb7,0x84,0xd0,0xd4,0x9c,
        0xe3,0xaa,0x21,0x2f,0x2c,0x02,0xa4,0xe0,0x35,0xc1,0x7e,0x23,0x29,0xac,0xa1,0x2e,
        0x21,0xd5,0x14,0xb2,0x54,0x66,0x93,0x1c,0x7d,0x8f,0x6a,0x5a,0xac,0x84,0xaa,0x05,
        0x1b,0xa3,0x0b,0x39,0x6a,0x0a,0xac,0x97,0x3d,0x58,0xe0,0x91
    };
    static const unsigned char G4[16] = {
        0x69,0x8e,0x57,0xf7,0x0e,0x6e,0xcc,0x7f,0xd9,0x46,0x3b,0x72,0x60,0xa9,0xae,0x5f
    };
    static const unsigned char H14[16] = { /* Test Case 14 H (AES-256, K=0) */
        0xdc,0x95,0xc0,0x78,0xa2,0x40,0x89,0x89,0xad,0x48,0xa2,0x14,0x92,0x84,0x20,0x87
    };
    static const unsigned char C14[16] = {
        0xce,0xa7,0x40,0x3d,0x4d,0x60,0x6b,0x6e,0x07,0x4e,0xc5,0xd3,0xba,0xf3,0x9d,0x18
    };
    static const unsigned char G14[16] = {
        0x83,0xde,0x42,0x5c,0x5e,0xdc,0x5d,0x49,0x8f,0x38,0x2c,0x44,0x10,0x41,0xca,0x92
    };
    static const unsigned char H2[16] = { /* Test Case 2 H (AES-128, K=0) */
        0x66,0xe9,0x4b,0xd4,0xef,0x8a,0x2c,0x3b,0x88,0x4c,0xfa,0x59,0xca,0x34,0x2b,0x2e
    };
    static const unsigned char C2[16] = {
        0x03,0x88,0xda,0xce,0x60,0xb6,0xa3,0x92,0xf3,0x28,0xc2,0xb9,0x71,0xb2,0xfe,0x78
    };
    static const unsigned char G2[16] = {
        0xf3,0x8c,0xbb,0x1a,0xd6,0x92,0x23,0xdc,0xc3,0x45,0x7a,0xe5,0xb6,0xb0,0xf8,0x85
    };
    unsigned char y[16];
    unsigned htable[GHASH_HTABLE_WORDS], i, k, same;

    cryptoarm_ghash(H3, 0, 0, C3, 64, y);
    if (!eq16(y, G3)) return 1;
    cryptoarm_ghash(H3, A4, 20, C4, 60, y);
    if (!eq16(y, G4)) return 2;
    cryptoarm_ghash(H14, 0, 0, C14, 16, y);
    if (!eq16(y, G14)) return 3;
    cryptoarm_ghash(H2, 0, 0, C2, 16, y);
    if (!eq16(y, G2)) return 4;
    /* The multiplicative identity in the GCM bit order is 0x80||0^15
     * (bit 0 = the leftmost block bit); identity*H must give H. */
    {
        unsigned char one[16];
        for (i = 0; i < 16; i++) one[i] = 0;
        one[0] = 0x80;
        cryptoarm_gf128_mul(one, H3, y);
        same = eq16(y, H3);
    }
    /* Table layout cross-check: entry 4 is H*x mod poly (the builder's
     * first REDUCE1BIT; entry 8 stays H itself), reconstructed here from
     * the dword-swapped words and compared with the spec multiply by
     * x = 0x40||0^15 (block bit 1 = the polynomial x). */
    cryptoarm_ghash_build_htable(H3, htable);
    if (htable[0] || htable[1] || htable[2] || htable[3]) return 5;
    if (!same) return 6;
    {
        unsigned char x[16], out[16], hb[16];
        for (i = 0; i < 16; i++) x[i] = 0;
        x[0] = 0x40; /* block bit 1 = the polynomial x */
        cryptoarm_gf128_mul(x, H3, out);
        /* Entry words are [lo.w0, lo.w1, hi.w0, hi.w1] where w0 is the
         * LE-low dword of its u64: value bytes 12..15, 8..11, 4..7, 0..3.
         * The big-endian byte form is w3, w2, w1, w0, each decoded
         * big-endian. */
        for (i = 0; i < 4; i++) {
            unsigned w = htable[4 * 4 + (3 - i)];
            for (k = 0; k < 4; k++)
                hb[4 * i + k] = (unsigned char)(w >> (8 * (3 - k)));
        }
        if (!eq16(out, hb)) return 7;
    }
    return 0;
}
