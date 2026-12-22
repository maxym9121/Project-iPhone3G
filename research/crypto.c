/* Stage 1.2g-9: portable AES-128/192/256 and ChaCha20. The AES is the
 * FIPS-197 byte-oriented form: state held column-major in a flat 16-byte
 * array (state[r + 4*c] = row r, column c), the compact MixColumns over
 * xtime and the classic inverse cipher driven by the encryption schedule.
 * ChaCha20 follows RFC 8439 section 2.3. No libc calls: every loop is a
 * plain byte loop so clang cannot lower them to libcalls under
 * -ffreestanding (see research/memstd.c for the general case). */
#include "crypto.h"

/* ---- AES (FIPS-197) ------------------------------------------------------ */

static const unsigned char SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};

static const unsigned char INV_SBOX[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d};

static const unsigned char RCON[11] = {
    0x00,0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36};

/* GF(2^8) with the AES polynomial 0x11b; shift/xor only, no tables. */
static unsigned char xtime(unsigned char a)
{
    return (unsigned char)((a << 1) ^ ((a >> 7) * 0x1b));
}

static unsigned mul2(unsigned char a) { return xtime(a); }

static unsigned mul4(unsigned char a) { return xtime((unsigned char)mul2(a)); }

static unsigned mul8(unsigned char a) { return xtime((unsigned char)mul4(a)); }

static unsigned char mul9(unsigned char a)
{
    return (unsigned char)(mul8(a) ^ a);
}

static unsigned char mul11(unsigned char a)
{
    return (unsigned char)(mul8(a) ^ mul2(a) ^ a);
}

static unsigned char mul13(unsigned char a)
{
    return (unsigned char)(mul8(a) ^ mul4(a) ^ a);
}

static unsigned char mul14(unsigned char a)
{
    return (unsigned char)(mul8(a) ^ mul4(a) ^ mul2(a));
}

static unsigned sub_word(unsigned w)
{
    return ((unsigned)SBOX[(w >> 24) & 0xff] << 24) |
           ((unsigned)SBOX[(w >> 16) & 0xff] << 16) |
           ((unsigned)SBOX[(w >> 8) & 0xff] << 8) |
           (unsigned)SBOX[w & 0xff];
}

int aes_expand_key(aes_ctx *ctx, const unsigned char *key, unsigned key_bits)
{
    unsigned nk;
    if (key_bits == 128) { nk = 4; ctx->nr = 10; }
    else if (key_bits == 192) { nk = 6; ctx->nr = 12; }
    else if (key_bits == 256) { nk = 8; ctx->nr = 14; }
    else return -1;
    for (unsigned i = 0; i < nk; i++)
        ctx->rk[i] = ((unsigned)key[4 * i] << 24) | ((unsigned)key[4 * i + 1] << 16) |
                     ((unsigned)key[4 * i + 2] << 8) | (unsigned)key[4 * i + 3];
    for (unsigned i = nk; i < 4 * (ctx->nr + 1); i++) {
        unsigned t = ctx->rk[i - 1];
        if (i % nk == 0)
            t = sub_word((t << 8) | (t >> 24)) ^ ((unsigned)RCON[i / nk] << 24);
        else if (nk > 6 && i % nk == 4)
            t = sub_word(t);
        ctx->rk[i] = ctx->rk[i - nk] ^ t;
    }
    return 0;
}

/* Key schedule words map to columns: state[r + 4*c] ^ byte (3-r) of rk[c]. */
static void add_round_key(unsigned char s[AES_BLOCK], const unsigned *rk)
{
    for (unsigned c = 0; c < 4; c++) {
        unsigned w = rk[c];
        s[4 * c + 0] ^= (unsigned char)(w >> 24);
        s[4 * c + 1] ^= (unsigned char)(w >> 16);
        s[4 * c + 2] ^= (unsigned char)(w >> 8);
        s[4 * c + 3] ^= (unsigned char)w;
    }
}

static void shift_rows(unsigned char s[AES_BLOCK])
{
    unsigned char t;
    t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
    t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
    t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
}

static void inv_shift_rows(unsigned char s[AES_BLOCK])
{
    unsigned char t;
    t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
    t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
    t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
}

/* Compact MixColumns over xtime: b_i = s_i ^ t ^ 2*(s_i ^ s_(i+1)). */
static void mix_columns(unsigned char s[AES_BLOCK])
{
    for (unsigned c = 0; c < 4; c++) {
        unsigned char *p = s + 4 * c;
        unsigned char a0 = p[0], a1 = p[1], a2 = p[2], a3 = p[3];
        unsigned char t = (unsigned char)(a0 ^ a1 ^ a2 ^ a3);
        p[0] = (unsigned char)(a0 ^ t ^ mul2((unsigned char)(a0 ^ a1)));
        p[1] = (unsigned char)(a1 ^ t ^ mul2((unsigned char)(a1 ^ a2)));
        p[2] = (unsigned char)(a2 ^ t ^ mul2((unsigned char)(a2 ^ a3)));
        p[3] = (unsigned char)(a3 ^ t ^ mul2((unsigned char)(a3 ^ a0)));
    }
}

static void inv_mix_columns(unsigned char s[AES_BLOCK])
{
    for (unsigned c = 0; c < 4; c++) {
        unsigned char a0 = s[4 * c + 0], a1 = s[4 * c + 1];
        unsigned char a2 = s[4 * c + 2], a3 = s[4 * c + 3];
        s[4 * c + 0] = (unsigned char)(mul14(a0) ^ mul11(a1) ^ mul13(a2) ^ mul9(a3));
        s[4 * c + 1] = (unsigned char)(mul9(a0) ^ mul14(a1) ^ mul11(a2) ^ mul13(a3));
        s[4 * c + 2] = (unsigned char)(mul13(a0) ^ mul9(a1) ^ mul14(a2) ^ mul11(a3));
        s[4 * c + 3] = (unsigned char)(mul11(a0) ^ mul13(a1) ^ mul9(a2) ^ mul14(a3));
    }
}

void aes_encrypt_block(const aes_ctx *ctx, const unsigned char in[AES_BLOCK],
                       unsigned char out[AES_BLOCK])
{
    unsigned char s[AES_BLOCK];
    for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = in[i];
    add_round_key(s, ctx->rk);
    for (unsigned r = 1; r < ctx->nr; r++) {
        for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = SBOX[s[i]];
        shift_rows(s);
        mix_columns(s);
        add_round_key(s, ctx->rk + 4 * r);
    }
    for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = SBOX[s[i]];
    shift_rows(s);
    add_round_key(s, ctx->rk + 4 * ctx->nr);
    for (unsigned i = 0; i < AES_BLOCK; i++) out[i] = s[i];
}

/* FIPS-197 inverse cipher: AddRoundKey(nr), then InvShiftRows/InvSubBytes/
 * AddRoundKey(r)/InvMixColumns down to round 1, final round without
 * InvMixColumns. Uses the encryption schedule directly. */
void aes_decrypt_block(const aes_ctx *ctx, const unsigned char in[AES_BLOCK],
                       unsigned char out[AES_BLOCK])
{
    unsigned char s[AES_BLOCK];
    for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = in[i];
    add_round_key(s, ctx->rk + 4 * ctx->nr);
    for (unsigned r = ctx->nr - 1; r > 0; r--) {
        inv_shift_rows(s);
        for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = INV_SBOX[s[i]];
        add_round_key(s, ctx->rk + 4 * r);
        inv_mix_columns(s);
    }
    inv_shift_rows(s);
    for (unsigned i = 0; i < AES_BLOCK; i++) s[i] = INV_SBOX[s[i]];
    add_round_key(s, ctx->rk);
    for (unsigned i = 0; i < AES_BLOCK; i++) out[i] = s[i];
}

/* ---- ChaCha20 (RFC 8439) -------------------------------------------------- */

#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

#define QUARTER(a, b, c, d) ( \
    (a) += (b), (d) ^= (a), (d) = ROTL((d), 16), \
    (c) += (d), (b) ^= (c), (b) = ROTL((b), 12), \
    (a) += (b), (d) ^= (a), (d) = ROTL((d), 8), \
    (c) += (d), (b) ^= (c), (b) = ROTL((b), 7))

static unsigned load32_le(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) |
           ((unsigned)p[3] << 24);
}

static void store32_le(unsigned char *p, unsigned x)
{
    p[0] = (unsigned char)x;
    p[1] = (unsigned char)(x >> 8);
    p[2] = (unsigned char)(x >> 16);
    p[3] = (unsigned char)(x >> 24);
}

void chacha20_init(unsigned state[16], const unsigned char key[CHACHA20_KEY],
                   unsigned counter, const unsigned char nonce[CHACHA20_NONCE])
{
    state[0] = 0x61707865;         /* "expa" little-endian */
    state[1] = 0x3320646e;         /* "nd 3" */
    state[2] = 0x79622d32;         /* "2-by" */
    state[3] = 0x6b206574;         /* "te k" */
    for (unsigned i = 0; i < 8; i++)
        state[4 + i] = load32_le(key + 4 * i);
    state[12] = counter;
    state[13] = load32_le(nonce);
    state[14] = load32_le(nonce + 4);
    state[15] = load32_le(nonce + 8);
}

void chacha20_block(const unsigned state[16], unsigned char out[CHACHA20_BLOCK])
{
    unsigned x[16];
    for (unsigned i = 0; i < 16; i++) x[i] = state[i];
    for (unsigned r = 0; r < 10; r++) {
        QUARTER(x[0], x[4], x[8], x[12]);
        QUARTER(x[1], x[5], x[9], x[13]);
        QUARTER(x[2], x[6], x[10], x[14]);
        QUARTER(x[3], x[7], x[11], x[15]);
        QUARTER(x[0], x[5], x[10], x[15]);
        QUARTER(x[1], x[6], x[11], x[12]);
        QUARTER(x[2], x[7], x[8], x[13]);
        QUARTER(x[3], x[4], x[9], x[14]);
    }
    for (unsigned i = 0; i < 16; i++)
        store32_le(out + 4 * i, x[i] + state[i]);
}

void chacha20_xor(unsigned char *buf, unsigned n,
                  const unsigned char key[CHACHA20_KEY], unsigned counter,
                  const unsigned char nonce[CHACHA20_NONCE])
{
    unsigned state[16];
    chacha20_init(state, key, counter, nonce);
    while (n) {
        unsigned char ks[CHACHA20_BLOCK];
        chacha20_block(state, ks);
        unsigned take = n < CHACHA20_BLOCK ? n : CHACHA20_BLOCK;
        for (unsigned i = 0; i < take; i++)
            buf[i] ^= ks[i];
        buf += take;
        n -= take;
        if (++state[12] == 0) state[13]++; /* 32-bit counter carry */
    }
}

unsigned crypto_checksum(const unsigned char *p, unsigned n)
{
    unsigned sum = 0;
    for (unsigned i = 0; i < n; i++)
        sum += p[i];
    return sum;
}
