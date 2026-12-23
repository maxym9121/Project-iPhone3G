/* Stage 1.2j-1: portable SHA-256 C reference. Structure and constants
 * follow RFC 6234 section 8.2 (sha224-256.c), which formalizes FIPS
 * 180-4 section 6.2; only unsigned / unsigned char, no libc. */
#include "cryptoarm_sha256.h"

/* FIPS 180-4 section 4.2.2 constants (RFC 6234 section 8.2, K[64]). */
static const unsigned K256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void store32_be(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static unsigned load32_be(const unsigned char *p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

static void sha256_block(unsigned h[8], const unsigned char *p)
{
    unsigned w[64];
    unsigned a, b, c, d, e, f, g, hh;
    unsigned i, s0, s1, t1, t2;

    for (i = 0; i < 16; i++) w[i] = load32_be(p + 4 * i);
    for (i = 16; i < 64; i++) {
        s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3];
    e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (i = 0; i < 64; i++) {
        s1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25);
        t1 = hh + s1 + ((e & f) ^ ((~e) & g)) + K256[i] + w[i];
        s0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22);
        t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256_init(sha256_ctx *c)
{
    /* FIPS 180-4 section 6.2.2 (RFC 6234 section 6.1, H(0)0..7). */
    c->h[0] = 0x6a09e667u;
    c->h[1] = 0xbb67ae85u;
    c->h[2] = 0x3c6ef372u;
    c->h[3] = 0xa54ff53au;
    c->h[4] = 0x510e527fu;
    c->h[5] = 0x9b05688cu;
    c->h[6] = 0x1f83d9abu;
    c->h[7] = 0x5be0cd19u;
    c->nbits_lo = 0;
    c->nbits_hi = 0;
    c->fill = 0;
}

void sha256_update(sha256_ctx *c, const unsigned char *data, unsigned len)
{
    unsigned i;
    c->nbits_lo += len << 3;
    if (c->nbits_lo < (len << 3)) c->nbits_hi++;
    /* The message can be at most 2^61 bits under this counter width, far
     * beyond any diagnostic input; len itself is bounded by unsigned. */
    if (c->fill) {
        while (len && c->fill < SHA256_BLOCK) {
            c->buf[c->fill++] = *data++;
            len--;
        }
        if (c->fill == SHA256_BLOCK) {
            sha256_block(c->h, c->buf);
            c->fill = 0;
        }
    }
    for (i = 0; i + SHA256_BLOCK <= len; i += SHA256_BLOCK)
        sha256_block(c->h, data + i);
    len -= i;
    for (i = 0; i < len; i++) c->buf[c->fill++] = data[i];
}

void sha256_final(sha256_ctx *c, unsigned char out[SHA256_DIGEST])
{
    unsigned i, hi, lo;
    unsigned char lenb[8];

    lo = c->nbits_lo;
    hi = c->nbits_hi;
    for (i = 0; i < 4; i++) lenb[i] = (unsigned char)(hi >> (24 - 8 * i));
    for (i = 0; i < 4; i++) lenb[4 + i] = (unsigned char)(lo >> (24 - 8 * i));
    /* Padding: 0x80, zeros to the block edge, then the 64-bit big-endian
     * bit count in the last 8 bytes (FIPS 180-4 5.1.1), processed on the
     * buffered bytes directly so no tail is ever left unflushed. */
    c->buf[c->fill++] = 0x80;
    if (c->fill <= 56) {
        while (c->fill < 56) c->buf[c->fill++] = 0;
        for (i = 0; i < 8; i++) c->buf[56 + i] = lenb[i];
        sha256_block(c->h, c->buf);
    } else {
        while (c->fill < SHA256_BLOCK) c->buf[c->fill++] = 0;
        sha256_block(c->h, c->buf);
        for (i = 0; i < 56; i++) c->buf[i] = 0;
        for (i = 0; i < 8; i++) c->buf[56 + i] = lenb[i];
        sha256_block(c->h, c->buf);
    }
    c->fill = 0;
    for (i = 0; i < 8; i++) store32_be(out + 4 * i, c->h[i]);
}

void sha256(const unsigned char *data, unsigned len, unsigned char out[SHA256_DIGEST])
{
    sha256_ctx c;
    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, out);
}

static int hex_digest_eq(const unsigned char *got, const char *hex)
{
    unsigned i;
    for (i = 0; i < SHA256_DIGEST; i++) {
        unsigned hi, lo, v;
        hi = (unsigned)hex[2 * i];
        lo = (unsigned)hex[2 * i + 1];
        hi = (hi >= '0' && hi <= '9') ? hi - '0' : (hi & 15) + 9;
        lo = (lo >= '0' && lo <= '9') ? lo - '0' : (lo & 15) + 9;
        v = (hi << 4) | lo;
        if (got[i] != (unsigned char)v) return 0;
    }
    return 1;
}

int sha256_selftest(void)
{
    /* RFC 6234 section 8.5 hashes[] SHA256 entries, verbatim. */
    static const char MSG_ABC[] = "abc";
    /* TEST2_1: the 448-bit message of FIPS 180-4. */
    static const char MSG_448[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    /* TEST4a TEST4b: an exact multiple of 512 bits, repeated 10 times. */
    static const char MSG_512X[] =
        "0123456701234567012345670123456701234567012345670123456701234567";
    static const char D1[] = "BA7816BF8F01CFEA4141"
        "40DE5DAE2223B00361A396177A9CB410FF61F20015AD";
    static const char D2[] = "248D6A61D20638B8"
        "E5C026930C3E6039A33CE45964FF2167F6ECEDD419DB06C1";
    static const char D4[] = "594847328451BDFA"
        "85056225462CC1D867D877FB388DF0CE35F25AB5562BFBB5";
    unsigned char d[SHA256_DIGEST];
    sha256_ctx c;
    unsigned k;

    if (sizeof MSG_ABC - 1 != 3 || sizeof MSG_448 - 1 != 56) return 90;
    if (sizeof MSG_512X - 1 != 64) return 90;
    sha256((const unsigned char *)MSG_ABC, 3, d);
    if (!hex_digest_eq(d, D1)) return 1;
    sha256((const unsigned char *)MSG_448, 56, d);
    if (!hex_digest_eq(d, D2)) return 2;
    sha256_init(&c);
    for (k = 0; k < 10; k++)
        sha256_update(&c, (const unsigned char *)MSG_512X, 64);
    sha256_final(&c, d);
    if (!hex_digest_eq(d, D4)) return 3;
    return 0;
}

int sha256_selftest_big(void)
{
    /* RFC 6234 section 8.5 test 3: one million "a" bytes. */
    static const char D3[] = "CDC76E5C9914FB92"
        "81A1C7E284D73E67F1809A48A497200E046D39CCC7112CD0";
    static char chunk[1000];
    unsigned char d[SHA256_DIGEST];
    sha256_ctx c;
    unsigned k;

    for (k = 0; k < sizeof chunk; k++) chunk[k] = 'a';
    sha256_init(&c);
    for (k = 0; k < 1000; k++)
        sha256_update(&c, (const unsigned char *)chunk, (unsigned)sizeof chunk);
    sha256_final(&c, d);
    return hex_digest_eq(d, D3) ? 0 : 4;
}
