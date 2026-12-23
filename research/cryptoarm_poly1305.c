/* Stage 1.2j-1: portable Poly1305 C reference per RFC 8439 section 2.5.
 * Five 26-bit limbs (base 2^26), the same shape the OpenSSL armv4
 * assembly uses, computed with plain 32x32->64 products and serial
 * carries; the multiply/finalize limb algebra follows the public-domain
 * poly1305-donna-32 structure (github.com/floodyberry/poly1305-donna,
 * poly1305_donna32.h) adapted to this file's naming. Deliberately
 * simple: this is the reference, the assembly is the measured path. */
#include "cryptoarm_poly1305.h"

typedef unsigned long long u64c;

#define MASK26 0x03ffffffu

static unsigned load_le32(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) |
           ((unsigned)p[3] << 24);
}

static void store_le32(unsigned char *p, unsigned w)
{
    p[0] = (unsigned char)w;
    p[1] = (unsigned char)(w >> 8);
    p[2] = (unsigned char)(w >> 16);
    p[3] = (unsigned char)(w >> 24);
}

/* RFC 8439 2.5: r is clamped to 0x0ffffffc0ffffffc0ffffffc0fffffff. */
static void poly_clamp_r(const unsigned char kr[16], unsigned r[5])
{
    unsigned t0 = load_le32(kr) & 0x0fffffffu;
    unsigned t1 = load_le32(kr + 4) & 0x0ffffffcu;
    unsigned t2 = load_le32(kr + 8) & 0x0ffffffcu;
    unsigned t3 = load_le32(kr + 12) & 0x0ffffffcu;
    r[0] = t0 & MASK26;
    r[1] = ((t0 >> 26) | (t1 << 6)) & MASK26;
    r[2] = ((t1 >> 20) | (t2 << 12)) & MASK26;
    r[3] = ((t2 >> 14) | (t3 << 18)) & MASK26;
    r[4] = (t3 >> 8) & MASK26;
}

/* h = h * r (mod 2^130 - 5), limbs kept below 2^26 by serial carries. */
static void poly_mul_r(unsigned h[5], const unsigned r[5])
{
    u64c d0, d1, d2, d3, d4, c;

    d0 = (u64c)h[0] * r[0] + (u64c)h[1] * r[4] * 5 +
         (u64c)h[2] * r[3] * 5 + (u64c)h[3] * r[2] * 5 +
         (u64c)h[4] * r[1] * 5;
    d1 = (u64c)h[0] * r[1] + (u64c)h[1] * r[0] + (u64c)h[2] * r[4] * 5 +
         (u64c)h[3] * r[3] * 5 + (u64c)h[4] * r[2] * 5;
    d2 = (u64c)h[0] * r[2] + (u64c)h[1] * r[1] + (u64c)h[2] * r[0] +
         (u64c)h[3] * r[4] * 5 + (u64c)h[4] * r[3] * 5;
    d3 = (u64c)h[0] * r[3] + (u64c)h[1] * r[2] + (u64c)h[2] * r[1] +
         (u64c)h[3] * r[0] + (u64c)h[4] * r[4] * 5;
    d4 = (u64c)h[0] * r[4] + (u64c)h[1] * r[3] + (u64c)h[2] * r[2] +
         (u64c)h[3] * r[1] + (u64c)h[4] * r[0];
    /* Fold 2^130 back in times 5 (d4 holds the 2^104..2^156 range). */
    c = d4 >> 26;
    d4 &= (u64c)MASK26;
    d0 += c * 5;
    /* Serial carry 0..4, residual back into h0 (donna-32 algebra). */
    c = d0 >> 26; h[0] = (unsigned)d0 & MASK26;
    d1 += c; c = d1 >> 26; h[1] = (unsigned)d1 & MASK26;
    d2 += c; c = d2 >> 26; h[2] = (unsigned)d2 & MASK26;
    d3 += c; c = d3 >> 26; h[3] = (unsigned)d3 & MASK26;
    d4 += c;                /* c < 2^26+1 here, d4 < 2^27 total */
    c = d4 >> 26;
    h[4] = (unsigned)d4 & MASK26;
    h[0] += (unsigned)c * 5;
    c = h[0] >> 26; h[0] &= MASK26;
    h[1] += (unsigned)c;    /* < 2^26 + small, no further carry needed */
}

/* Absorb n full 16-byte blocks: n = le_128(chunk) + 2^128. */
static void poly_blocks(unsigned h[5], const unsigned r[5],
                        const unsigned char *m, unsigned nblocks)
{
    unsigned i;
    unsigned t0, t1, t2, t3;

    for (i = 0; i < nblocks; i++) {
        t0 = load_le32(m);
        t1 = load_le32(m + 4);
        t2 = load_le32(m + 8);
        t3 = load_le32(m + 12);
        h[0] += t0 & MASK26;
        h[1] += ((t0 >> 26) | (t1 << 6)) & MASK26;
        h[2] += ((t1 >> 20) | (t2 << 12)) & MASK26;
        h[3] += ((t2 >> 14) | (t3 << 18)) & MASK26;
        h[4] += (t3 >> 8) + (1u << 24); /* implicit 2^128 bit */
        poly_mul_r(h, r);
        m += 16;
    }
}

void cryptoarm_poly1305(const unsigned char key[POLY1305_KEY],
                        const unsigned char *msg, unsigned len,
                        unsigned char tag[POLY1305_TAG])
{
    unsigned r[5], h[5];
    unsigned full, rest, i, t0, t1, t2, t3, carry;
    unsigned g0, g1, g2, g3, g4, mask, s0, s1, s2, s3;
    unsigned char tail[16];

    poly_clamp_r(key, r);
    h[0] = h[1] = h[2] = h[3] = h[4] = 0;

    full = len >> 4;
    rest = len & 15u;
    poly_blocks(h, r, msg, full);

    if (rest) {
        /* Last chunk of len<16: append 0x01, zero-pad, NO 2^128 bit. */
        for (i = 0; i < 16; i++) tail[i] = 0;
        for (i = 0; i < rest; i++) tail[i] = msg[(full << 4) + i];
        tail[rest] = 1;
        t0 = load_le32(tail);
        t1 = load_le32(tail + 4);
        t2 = load_le32(tail + 8);
        t3 = load_le32(tail + 12);
        h[0] += t0 & MASK26;
        h[1] += ((t0 >> 26) | (t1 << 6)) & MASK26;
        h[2] += ((t1 >> 20) | (t2 << 12)) & MASK26;
        h[3] += ((t2 >> 14) | (t3 << 18)) & MASK26;
        h[4] += t3 >> 8;
        poly_mul_r(h, r);
    }

    /* Finalize (donna-32): full carry chain, then constant-time select of
     * h or h-(2^130-5); no secret-dependent branches. */
    carry = h[0] >> 26; h[0] &= MASK26;
    h[1] += carry; carry = h[1] >> 26; h[1] &= MASK26;
    h[2] += carry; carry = h[2] >> 26; h[2] &= MASK26;
    h[3] += carry; carry = h[3] >> 26; h[3] &= MASK26;
    h[4] += carry;
    carry = h[4] >> 26; h[4] &= MASK26;
    h[0] += carry * 5;
    carry = h[0] >> 26; h[0] &= MASK26;
    h[1] += carry;

    g0 = h[0] + 5; carry = g0 >> 26; g0 &= MASK26;
    g1 = h[1] + carry; carry = g1 >> 26; g1 &= MASK26;
    g2 = h[2] + carry; carry = g2 >> 26; g2 &= MASK26;
    g3 = h[3] + carry; carry = g3 >> 26; g3 &= MASK26;
    g4 = h[4] + carry - (1u << 26);
    /* If g4's top bit set, h was already below 2^130-5: keep h. */
    mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= MASK26;
    mask = ~mask;
    h[0] = (h[0] & mask) | g0;
    h[1] = (h[1] & mask) | g1;
    h[2] = (h[2] & mask) | g2;
    h[3] = (h[3] & mask) | g3;
    h[4] = (h[4] & mask) | g4;

    /* h = h + s (mod 2^128), serialized little-endian (RFC 8439 2.5). */
    t0 = h[0] | (h[1] << 26);
    t1 = (h[1] >> 6) | (h[2] << 20);
    t2 = (h[2] >> 12) | (h[3] << 14);
    t3 = (h[3] >> 18) | (h[4] << 8);
    s0 = load_le32(key + 16);
    s1 = load_le32(key + 20);
    s2 = load_le32(key + 24);
    s3 = load_le32(key + 28);
    t0 += s0; carry = (t0 < s0);
    t1 += s1 + carry; carry = (t1 < s1);
    t2 += s2 + carry; carry = (t2 < s2);
    t3 += s3 + carry;
    store_le32(tag, t0);
    store_le32(tag + 4, t1);
    store_le32(tag + 8, t2);
    store_le32(tag + 12, t3);
}

/* Constant-time 16-byte compare for the tag checks below. */
static int tag_eq16(const unsigned char *a, const unsigned char *b)
{
    unsigned diff = 0, i;
    for (i = 0; i < 16; i++) diff |= (unsigned)a[i] ^ (unsigned)b[i];
    return diff == 0;
}

int poly1305_selftest(void)
{
    /* RFC 8439 2.5.2: key material, 34-byte message, tag. */
    static const unsigned char K252[32] = {
        0x85,0xd6,0xbe,0x78,0x57,0x55,0x6d,0x33,0x7f,0x44,0x52,0xfe,0x42,0xd5,0x06,0xa8,
        0x01,0x03,0x80,0x8a,0xfb,0x0d,0xb2,0xfd,0x4a,0xbf,0xf6,0xaf,0x41,0x49,0xf5,0x1b
    };
    static const char MSG252[] = "Cryptographic Forum Research Group";
    static const unsigned char T252[16] = {
        0xa8,0x06,0x1d,0xc1,0x30,0x51,0x36,0xc6,0xc2,0x2b,0x8b,0xaf,0x0c,0x01,0x27,0xa9
    };
    /* RFC 8439 A.3 test vector #4: 127-byte "Twas brillig" text. */
    static const unsigned char K4[32] = {
        0x1c,0x92,0x40,0xa5,0xeb,0x55,0xd3,0x8a,0xf3,0x33,0x88,0x86,0x04,0xf6,0xb5,0xf0,
        0x47,0x39,0x17,0xc1,0x40,0x2b,0x80,0x09,0x9d,0xca,0x5c,0xbc,0x20,0x70,0x75,0xc0
    };
    static const unsigned char MSG4[127] = {
        0x27,0x54,0x77,0x61,0x73,0x20,0x62,0x72,0x69,0x6c,0x6c,0x69,0x67,0x2c,0x20,0x61,
        0x6e,0x64,0x20,0x74,0x68,0x65,0x20,0x73,0x6c,0x69,0x74,0x68,0x79,0x20,0x74,0x6f,
        0x76,0x65,0x73,0x0a,0x44,0x69,0x64,0x20,0x67,0x79,0x72,0x65,0x20,0x61,0x6e,0x64,
        0x20,0x67,0x69,0x6d,0x62,0x6c,0x65,0x20,0x69,0x6e,0x20,0x74,0x68,0x65,0x20,0x77,
        0x61,0x62,0x65,0x3a,0x0a,0x41,0x6c,0x6c,0x20,0x6d,0x69,0x6d,0x73,0x79,0x20,0x77,
        0x65,0x72,0x65,0x20,0x74,0x68,0x65,0x20,0x62,0x6f,0x72,0x6f,0x67,0x6f,0x76,0x65,
        0x73,0x2c,0x0a,0x41,0x6e,0x64,0x20,0x74,0x68,0x65,0x20,0x6d,0x6f,0x6d,0x65,0x20,
        0x72,0x61,0x74,0x68,0x73,0x20,0x6f,0x75,0x74,0x67,0x72,0x61,0x62,0x65,0x2e
    };
    static const unsigned char T4[16] = {
        0x45,0x41,0x66,0x9a,0x7e,0xaa,0xee,0x61,0xe7,0x08,0xdc,0x7c,0xbc,0xc5,0xeb,0x62
    };
    /* RFC 8439 A.3 test vectors #5-#9: R, S, data, tag hex, verbatim. */
    static const unsigned char K5[32] = { /* R=02.. S=00.. */
        0x02,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0x00,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char D5[16] = {
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff
    };
    static const unsigned char T5[16] = {
        0x03,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char K6[32] = {
        0x02,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff
    };
    static const unsigned char D6[16] = {
        0x02,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char T6[16] = {
        0x03,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char K7[32] = {
        0x01,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0x00,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char D7[48] = {
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xf0,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0x11,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char T7[16] = {
        0x05,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char D8[48] = {
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xfb,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,0xfe,
        0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01
    };
    static const unsigned char T8[16] = {
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char K9[32] = {
        0x02,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0x00,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const unsigned char D9[16] = {
        0xfd,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff
    };
    static const unsigned char T9[16] = {
        0xfa,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff
    };
    unsigned char tag[16];
    unsigned char zeros32[32], zeros64[64], zeros16[16];
    unsigned i;
    /* RFC 8439 A.3 test vector #2: r = 0, s = 36e5f6b5..., the 375-byte
     * IETF submission statement; tag == s. The message is plain ASCII and
     * transcribed verbatim from the RFC (three escaped quotes). */
    static const char MSG2[] =
        "Any submission to the IETF intended by the Contributor for publi"
        "cation as all or part of an IETF Internet-Draft or RFC and any s"
        "tatement made within the context of an IETF activity is consider"
        "ed an \"IETF Contribution\". Such statements include oral statemen"
        "ts in IETF sessions, as well as written and electronic communica"
        "tions made at any time or place, which are addressed to";
    static const unsigned char S2[16] = {
        0x36,0xe5,0xf6,0xb5,0xc5,0xe0,0x60,0x70,0xf0,0xef,0xca,0x96,0x22,0x7a,0x86,0x3e
    };

    if (sizeof MSG252 - 1 != 34) return 90;
    if (sizeof MSG2 - 1 != 375 || sizeof MSG4 != 127) return 90;
    for (i = 0; i < 32; i++) zeros32[i] = 0;
    for (i = 0; i < 64; i++) zeros64[i] = 0;
    for (i = 0; i < 16; i++) zeros16[i] = 0;

    cryptoarm_poly1305(K252, (const unsigned char *)MSG252, 34, tag);
    if (!tag_eq16(tag, T252)) return 1;
    cryptoarm_poly1305(zeros32, zeros64, 64, tag);
    if (!tag_eq16(tag, zeros16)) return 2;
    /* A.3 #2: split updates are covered through the assembly wrapper; the
     * C reference takes the whole 375-byte text at once. */
    {
        unsigned char key2[32];
        for (i = 0; i < 16; i++) key2[i] = 0;
        for (i = 0; i < 16; i++) key2[16 + i] = S2[i];
        cryptoarm_poly1305(key2, (const unsigned char *)MSG2, 375, tag);
        if (!tag_eq16(tag, S2)) return 3;
    }
    cryptoarm_poly1305(K4, MSG4, 127, tag);
    if (!tag_eq16(tag, T4)) return 4;
    cryptoarm_poly1305(K5, D5, 16, tag);
    if (!tag_eq16(tag, T5)) return 5;
    cryptoarm_poly1305(K6, D6, 16, tag);
    if (!tag_eq16(tag, T6)) return 6;
    cryptoarm_poly1305(K7, D7, 48, tag);
    if (!tag_eq16(tag, T7)) return 7;
    cryptoarm_poly1305(K7, D8, 48, tag);
    if (!tag_eq16(tag, T8)) return 8;
    cryptoarm_poly1305(K9, D9, 16, tag);
    if (!tag_eq16(tag, T9)) return 9;
    return 0;
}
