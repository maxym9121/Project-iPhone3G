/* Portable SHA-1 (FIPS 180-1) and HMAC-SHA-1 (RFC 2104).
 * Companion to research/crypto.c: freestanding-safe C, only unsigned /
 * unsigned char arithmetic, big-endian packing done by hand so neither
 * host nor ARMv6 endianness assumptions are hidden in casts. */
#include "sha1.h"

#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static unsigned load_be32(const unsigned char *p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

static void store_be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

void sha1_init(sha1_ctx *c)
{
    c->h[0] = 0x67452301u;
    c->h[1] = 0xEFCDAB89u;
    c->h[2] = 0x98BADCFEu;
    c->h[3] = 0x10325476u;
    c->h[4] = 0xC3D2E1F0u;
    c->nbits_lo = 0;
    c->nbits_hi = 0;
    c->fill = 0;
}

static void sha1_block(sha1_ctx *c, const unsigned char *p)
{
    unsigned w[80], a, b, cc, d, e, f, k, t, i;

    for (i = 0; i < 16; i++)
        w[i] = load_be32(p + 4 * i);
    for (i = 16; i < 80; i++) {
        t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
        w[i] = ROTL(t, 1);
    }
    a = c->h[0];
    b = c->h[1];
    cc = c->h[2];
    d = c->h[3];
    e = c->h[4];
    for (i = 0; i < 80; i++) {
        if (i < 20) {
            f = (b & cc) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ cc ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & cc) | (b & d) | (cc & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ cc ^ d;
            k = 0xCA62C1D6u;
        }
        t = ROTL(a, 5) + f + e + k + w[i];
        e = d;
        d = cc;
        cc = ROTL(b, 30);
        b = a;
        a = t;
    }
    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += cc;
    c->h[3] += d;
    c->h[4] += e;
}

void sha1_update(sha1_ctx *c, const unsigned char *data, unsigned len)
{
    unsigned take, i;

    c->nbits_lo += len * 8u;
    if (c->nbits_lo < len * 8u)
        c->nbits_hi++;
    while (len) {
        take = SHA1_HMAC_BLOCK - c->fill;
        if (take > len)
            take = len;
        for (i = 0; i < take; i++)
            c->buf[c->fill + i] = data[i];
        c->fill += take;
        data += take;
        len -= take;
        if (c->fill == SHA1_HMAC_BLOCK) {
            sha1_block(c, c->buf);
            c->fill = 0;
        }
    }
}

void sha1_final(sha1_ctx *c, unsigned char out[SHA1_DIGEST])
{
    unsigned char pad[SHA1_HMAC_BLOCK * 2];
    unsigned i, zeros, lo = c->nbits_lo, hi = c->nbits_hi;

    /* Padding: one 0x80, zeros to 56 mod 64, then the 64-bit big-endian
     * bit count. Total appended is 64 or 128 bytes. */
    zeros = (c->fill < 56) ? (55 - c->fill) : (119 - c->fill);
    pad[0] = 0x80;
    for (i = 1; i <= zeros; i++)
        pad[i] = 0;
    pad[zeros + 1] = (unsigned char)(hi >> 24);
    pad[zeros + 2] = (unsigned char)(hi >> 16);
    pad[zeros + 3] = (unsigned char)(hi >> 8);
    pad[zeros + 4] = (unsigned char)hi;
    pad[zeros + 5] = (unsigned char)(lo >> 24);
    pad[zeros + 6] = (unsigned char)(lo >> 16);
    pad[zeros + 7] = (unsigned char)(lo >> 8);
    pad[zeros + 8] = (unsigned char)lo;
    sha1_update(c, pad, zeros + 9);
    for (i = 0; i < 5; i++)
        store_be32(out + 4 * i, c->h[i]);
}

void sha1(const unsigned char *data, unsigned len, unsigned char out[SHA1_DIGEST])
{
    sha1_ctx c;
    sha1_init(&c);
    sha1_update(&c, data, len);
    sha1_final(&c, out);
}

void hmac_sha1(const unsigned char *key, unsigned key_len,
               const unsigned char *data, unsigned data_len,
               unsigned char out[SHA1_DIGEST])
{
    unsigned char k[SHA1_HMAC_BLOCK], pad[SHA1_HMAC_BLOCK];
    unsigned char khash[SHA1_DIGEST];
    sha1_ctx c;
    unsigned i;

    for (i = 0; i < SHA1_HMAC_BLOCK; i++)
        k[i] = 0;
    if (key_len > SHA1_HMAC_BLOCK) {
        sha1(key, key_len, khash);
        for (i = 0; i < SHA1_DIGEST; i++)
            k[i] = khash[i];
    } else {
        for (i = 0; i < key_len; i++)
            k[i] = key[i];
    }
    for (i = 0; i < SHA1_HMAC_BLOCK; i++)
        pad[i] = (unsigned char)(k[i] ^ 0x36);
    sha1_init(&c);
    sha1_update(&c, pad, SHA1_HMAC_BLOCK);
    sha1_update(&c, data, data_len);
    sha1_final(&c, khash);
    for (i = 0; i < SHA1_HMAC_BLOCK; i++)
        pad[i] = (unsigned char)(k[i] ^ 0x5c);
    sha1_init(&c);
    sha1_update(&c, pad, SHA1_HMAC_BLOCK);
    sha1_update(&c, khash, SHA1_DIGEST);
    sha1_final(&c, out);
}

int sha1_selftest(void)
{
    /* Official vectors transcribed from primary sources: RFC 6234
     * section 8.5 for SHA-1 (tests 1-4; test 3 is the 1,000,000-repeat
     * "a" case run through chunked updates so the streaming path is
     * covered) and RFC 2202 section 3 cases 1-7 for HMAC-SHA-1. */
    static const char *t2 =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static const char *t22 =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
        "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    static const char *t4 =
        "01234567012345670123456701234567"
        "01234567012345670123456701234567";
    static const char *h2 = "what do ya want for nothing?";
    static const char *h6 =
        "Test Using Larger Than Block-Size Key - Hash Key First";
    static const char *h7 =
        "Test Using Larger Than Block-Size Key and Larger "
        "Than One Block-Size Data";
    static const char abc_sha1[SHA1_DIGEST] = {
        0xA9, 0x99, 0x3E, 0x36, 0x47, 0x06, 0x81, 0x6A, 0xBA, 0x3E,
        0x25, 0x71, 0x78, 0x50, 0xC2, 0x6C, 0x9C, 0xD0, 0xD8, 0x9D};
    static const char t2_sha1[SHA1_DIGEST] = {
        0x84, 0x98, 0x3E, 0x44, 0x1C, 0x3B, 0xD2, 0x6E, 0xBA, 0xAE,
        0x4A, 0xA1, 0xF9, 0x51, 0x29, 0xE5, 0xE5, 0x46, 0x70, 0xF1};
    static const char t22_sha1[SHA1_DIGEST] = {
        0xA4, 0x9B, 0x24, 0x46, 0xA0, 0x2C, 0x64, 0x5B, 0xF4, 0x19,
        0xF9, 0x95, 0xB6, 0x70, 0x91, 0x25, 0x3A, 0x04, 0xA2, 0x59};
    static const char t3_sha1[SHA1_DIGEST] = {
        0x34, 0xAA, 0x97, 0x3C, 0xD4, 0xC4, 0xDA, 0xA4, 0xF6, 0x1E,
        0xEB, 0x2B, 0xDB, 0xAD, 0x27, 0x31, 0x65, 0x34, 0x01, 0x6F};
    static const char t4_sha1[SHA1_DIGEST] = {
        0xDE, 0xA3, 0x56, 0xA2, 0xCD, 0xDD, 0x90, 0xC7, 0xA7, 0xEC,
        0xED, 0xC5, 0xEB, 0xB5, 0x63, 0x93, 0x4F, 0x46, 0x04, 0x52};
    static const char h1_mac[SHA1_DIGEST] = {
        0xB6, 0x17, 0x31, 0x86, 0x55, 0x05, 0x72, 0x64, 0xE2, 0x8B,
        0xC0, 0xB6, 0xFB, 0x37, 0x8C, 0x8E, 0xF1, 0x46, 0xBE, 0x00};
    static const char h2_mac[SHA1_DIGEST] = {
        0xEF, 0xFC, 0xDF, 0x6A, 0xE5, 0xEB, 0x2F, 0xA2, 0xD2, 0x74,
        0x16, 0xD5, 0xF1, 0x84, 0xDF, 0x9C, 0x25, 0x9A, 0x7C, 0x79};
    static const char h3_mac[SHA1_DIGEST] = {
        0x12, 0x5D, 0x73, 0x42, 0xB9, 0xAC, 0x11, 0xCD, 0x91, 0xA3,
        0x9A, 0xF4, 0x8A, 0xA1, 0x7B, 0x4F, 0x63, 0xF1, 0x75, 0xD3};
    static const char h4_mac[SHA1_DIGEST] = {
        0x4C, 0x90, 0x07, 0xF4, 0x02, 0x62, 0x50, 0xC6, 0xBC, 0x84,
        0x14, 0xF9, 0xBF, 0x50, 0xC8, 0x6C, 0x2D, 0x72, 0x35, 0xDA};
    static const char h5_mac[SHA1_DIGEST] = {
        0x4C, 0x1A, 0x03, 0x42, 0x4B, 0x55, 0xE0, 0x7F, 0xE7, 0xF2,
        0x7B, 0xE1, 0xD5, 0x8B, 0xB9, 0x32, 0x4A, 0x9A, 0x5A, 0x04};
    static const char h6_mac[SHA1_DIGEST] = {
        0xAA, 0x4A, 0xE5, 0xE1, 0x52, 0x72, 0xD0, 0x0E, 0x95, 0x70,
        0x56, 0x37, 0xCE, 0x8A, 0x3B, 0x55, 0xED, 0x40, 0x21, 0x12};
    static const char h7_mac[SHA1_DIGEST] = {
        0xE8, 0xE9, 0x9D, 0x0F, 0x45, 0x23, 0x7D, 0x78, 0x6D, 0x6B,
        0xBA, 0xA7, 0x96, 0x5C, 0x78, 0x08, 0xBB, 0xFF, 0x1A, 0x91};
    static unsigned char million[1000];
    unsigned char key[80], data[50], md[SHA1_DIGEST];
    sha1_ctx c;
    unsigned i, n;

    sha1((const unsigned char *)"abc", 3, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)abc_sha1[i]) return 1;
    sha1((const unsigned char *)t2, 56, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)t2_sha1[i]) return 2;
    for (i = 0; i < 1000; i++)
        million[i] = 'a';
    sha1_init(&c);
    for (n = 0; n < 1000; n++)
        sha1_update(&c, million, 1000);
    sha1_final(&c, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)t3_sha1[i]) return 3;
    sha1((const unsigned char *)t22, 112, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)t22_sha1[i]) return 4;
    sha1_init(&c);
    for (n = 0; n < 10; n++)
        sha1_update(&c, (const unsigned char *)t4, 64);
    sha1_final(&c, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)t4_sha1[i]) return 5;

    for (i = 0; i < 20; i++)
        key[i] = 0x0b;
    hmac_sha1(key, 20, (const unsigned char *)"Hi There", 8, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h1_mac[i]) return 6;
    hmac_sha1((const unsigned char *)"Jefe", 4,
              (const unsigned char *)h2, 28, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h2_mac[i]) return 7;
    for (i = 0; i < 20; i++)
        key[i] = 0xaa;
    for (i = 0; i < 50; i++)
        data[i] = 0xdd;
    hmac_sha1(key, 20, data, 50, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h3_mac[i]) return 8;
    for (i = 0; i < 25; i++)
        key[i] = (unsigned char)(i + 1);
    for (i = 0; i < 50; i++)
        data[i] = 0xcd;
    hmac_sha1(key, 25, data, 50, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h4_mac[i]) return 9;
    for (i = 0; i < 20; i++)
        key[i] = 0x0c;
    hmac_sha1(key, 20, (const unsigned char *)"Test With Truncation", 20, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h5_mac[i]) return 10;
    for (i = 0; i < 80; i++)
        key[i] = 0xaa;
    hmac_sha1(key, 80, (const unsigned char *)h6, 54, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h6_mac[i]) return 11;
    hmac_sha1(key, 80, (const unsigned char *)h7, 73, md);
    for (i = 0; i < SHA1_DIGEST; i++)
        if (md[i] != (unsigned char)h7_mac[i]) return 12;
    return 0;
}
