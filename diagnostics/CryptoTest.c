#include "legacy.h"
#include "../research/crypto.h"
#include "../research/cryptoasm.h"
#include "../research/crypto_vectors.h"
#include "../research/cryptoarm_sha256.h"
#include "../research/cryptoarm_poly1305.h"
#include "../research/cryptoarm_ctr.h"
#include "../research/cryptoarm_gcm.h"

/* Stage 1.2g-9 / 1.2i-3 / 1.2j-1: on-device crypto checks plus probe
 * entry points for the Unicorn meter (native/tests_crypto.py). Official
 * FIPS-197 and RFC 8439 vectors run inside crypto_selftest() (portable
 * C) and crypto_ossl_selftest() (OpenSSL armv4 assembly paths; since
 * 1.2j-1 it also gates the RFC 6234 SHA-256, RFC 8439 Poly1305,
 * McGrew-Viega GHASH/GCM and SP 800-38A/RFC 3686 CTR vectors plus the
 * asm==C equality of every new primitive); the probes additionally
 * round-trip the algorithms over the static buffer and return the shared
 * crypto_checksum so the tests can pin guest == host == the other
 * implementation. Static memory only: the portable key schedule is 244
 * bytes, the OpenSSL-shaped context 488, the CTR context 792 and the
 * GCM context 1008 (both AES schedules plus the 256-byte Htable), so
 * the cipher state is bounded regardless of the input size. */

#define BUF_BYTES 4096U

static unsigned char in_buf[BUF_BYTES];
static unsigned char backup[BUF_BYTES];
static unsigned char ct_block[16];
static unsigned char tmp_block[16];
static aes_ctx ctx;
static crypto_ossl_aes_ctx octx;

static unsigned rng_state;

static void make_buffer(void)
{
    /* Same seed and LCG as the host benchmark corpus: the first 4096 bytes
     * are byte-identical to research/crypto_bench.c input, so checksums in
     * its META lines are the expected guest results. */
    rng_state = 0x53EED123U;
    for (unsigned i = 0; i < BUF_BYTES; i++) {
        rng_state = rng_state * 1664525U + 1013904223U;
        in_buf[i] = (unsigned char)(i & 15U ? (i & 31U) : rng_state >> 24);
    }
}

static const unsigned char *KEY128 = AES_KEY128_V;   /* FIPS-197 C.1 key */
static const unsigned char *KEY256 = AES_KEY256_V;   /* FIPS-197 C.3 key */
static const unsigned char *CHACHA_KEY = CC_KEY_V;   /* RFC 8439 key */
static const unsigned char *CHACHA_NONCE = CC_NONCE_TEXT_V;

/* ---- meter probes: one call each, result in r0 --------------------------- */

unsigned _crypto_selftest(void)
{
    return (unsigned)crypto_selftest();
}

unsigned _crypto_prepare(void)
{
    make_buffer();
    for (unsigned i = 0; i < BUF_BYTES; i++) backup[i] = in_buf[i];
    return BUF_BYTES;
}

static unsigned aes_roundtrip(unsigned bits, const unsigned char *key)
{
    if (aes_expand_key(&ctx, key, bits)) return 0;
    aes_encrypt_block(&ctx, in_buf, ct_block);
    aes_decrypt_block(&ctx, ct_block, tmp_block);
    for (unsigned i = 0; i < 16; i++)
        if (tmp_block[i] != in_buf[i]) return 0;
    return crypto_checksum(ct_block, 16);
}

unsigned _crypto_aes128_roundtrip(void)
{
    return aes_roundtrip(128, KEY128);
}

unsigned _crypto_aes256_roundtrip(void)
{
    return aes_roundtrip(256, KEY256);
}

unsigned _crypto_chacha_roundtrip(unsigned n)
{
    if (!n || n > BUF_BYTES) return 0;
    chacha20_xor(in_buf, n, CHACHA_KEY, 0, CHACHA_NONCE);
    unsigned sum = crypto_checksum(in_buf, n);
    chacha20_xor(in_buf, n, CHACHA_KEY, 0, CHACHA_NONCE);
    for (unsigned i = 0; i < n; i++)
        if (in_buf[i] != backup[i]) return 0;
    return sum;
}

/* ---- same shapes over the OpenSSL armv4 assembly (1.2i-3) ---------------- */

unsigned _crypto_ossl_selftest(void)
{
    return (unsigned)crypto_ossl_selftest();
}

static unsigned ossl_aes_roundtrip(unsigned bits, const unsigned char *key)
{
    if (crypto_ossl_aes_expand_key(&octx, key, bits)) return 0;
    crypto_ossl_aes_encrypt_block(&octx, in_buf, ct_block);
    crypto_ossl_aes_decrypt_block(&octx, ct_block, tmp_block);
    for (unsigned i = 0; i < 16; i++)
        if (tmp_block[i] != in_buf[i]) return 0;
    return crypto_checksum(ct_block, 16);
}

unsigned _crypto_ossl_aes128_roundtrip(void)
{
    return ossl_aes_roundtrip(128, KEY128);
}

unsigned _crypto_ossl_aes256_roundtrip(void)
{
    return ossl_aes_roundtrip(256, KEY256);
}

unsigned _crypto_ossl_chacha_roundtrip(unsigned n)
{
    if (!n || n > BUF_BYTES) return 0;
    crypto_ossl_chacha20_xor(in_buf, n, CHACHA_KEY, 0, CHACHA_NONCE);
    unsigned sum = crypto_checksum(in_buf, n);
    crypto_ossl_chacha20_xor(in_buf, n, CHACHA_KEY, 0, CHACHA_NONCE);
    for (unsigned i = 0; i < n; i++)
        if (in_buf[i] != backup[i]) return 0;
    return sum;
}

/* ---- Stage 1.2j-1 probes: SHA-1/SHA-256/Poly1305/GHASH/CTR/GCM ---------- */

/* SP 800-38A F.5 initial counter block, the same fixture the host
 * reference (research/cryptoarm_bench.c) uses for the corpus checksums. */
static const unsigned char ICN_F5[16] = {
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
    0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

unsigned _cryptoarm_sha256_selftest(void)
{
    return (unsigned)sha256_selftest();
}

/* Hash/MAC probes: one C probe and one asm probe per family over the same
 * buffer; the asm probe result must equal the C probe result (the tests
 * pin the two rows together), and each pins to the host META checksums at
 * 4096 bytes. */

unsigned _cryptoarm_sha1_c_roundtrip(unsigned n)
{
    unsigned char d1[SHA1_DIGEST];
    if (!n || n > BUF_BYTES) return 0;
    sha1(in_buf, n, d1);
    return crypto_checksum(d1, SHA1_DIGEST);
}

unsigned _cryptoarm_sha1_asm_roundtrip(unsigned n)
{
    unsigned char d2[SHA1_DIGEST];
    if (!n || n > BUF_BYTES) return 0;
    crypto_ossl_sha1_hash(in_buf, n, d2);
    return crypto_checksum(d2, SHA1_DIGEST);
}

unsigned _cryptoarm_sha256_c_roundtrip(unsigned n)
{
    unsigned char d1[SHA256_DIGEST];
    if (!n || n > BUF_BYTES) return 0;
    sha256(in_buf, n, d1);
    return crypto_checksum(d1, SHA256_DIGEST);
}

unsigned _cryptoarm_sha256_asm_roundtrip(unsigned n)
{
    unsigned char d2[SHA256_DIGEST];
    if (!n || n > BUF_BYTES) return 0;
    crypto_ossl_sha256_hash(in_buf, n, d2);
    return crypto_checksum(d2, SHA256_DIGEST);
}

unsigned _cryptoarm_poly1305_c_roundtrip(unsigned n)
{
    unsigned char t1[POLY1305_TAG];
    if (!n || n > BUF_BYTES) return 0;
    cryptoarm_poly1305(CC_KEY_V, in_buf, n, t1);
    return crypto_checksum(t1, POLY1305_TAG);
}

unsigned _cryptoarm_poly1305_asm_roundtrip(unsigned n)
{
    unsigned char t2[POLY1305_TAG];
    crypto_ossl_poly1305_ctx pc;
    if (!n || n > BUF_BYTES) return 0;
    if (crypto_ossl_poly1305_init(&pc, CC_KEY_V)) return 0;
    crypto_ossl_poly1305_update(&pc, in_buf, n);
    crypto_ossl_poly1305_final(&pc, CC_KEY_V + 16, t2);
    return crypto_checksum(t2, POLY1305_TAG);
}

unsigned _cryptoarm_ghash_c_roundtrip(unsigned n)
{
    unsigned char y1[GHASH_BLOCK];
    if (!n || n > BUF_BYTES) return 0;
    cryptoarm_ghash(KEY256, 0, 0, in_buf, n, y1);
    return crypto_checksum(y1, GHASH_BLOCK);
}

unsigned _cryptoarm_ghash_asm_roundtrip(unsigned n)
{
    static unsigned htable[GHASH_HTABLE_WORDS]; /* 256 bytes, fixture key */
    unsigned char y2[GHASH_BLOCK];
    if (!n || n > BUF_BYTES) return 0;
    cryptoarm_ghash_build_htable(KEY256, htable);
    crypto_ossl_ghash_over(htable, 0, 0, in_buf, n, y2);
    return crypto_checksum(y2, GHASH_BLOCK);
}

static unsigned ctr_roundtrip(int use_asm, unsigned n)
{
    cryptoarm_ctr_ctx cctx;
    if (!n || n > BUF_BYTES) return 0;
    if (cryptoarm_ctr_init(&cctx, use_asm, KEY128, 128, ICN_F5,
                           CTR_WIDTH_128)) return 0;
    cryptoarm_ctr_xor(&cctx, in_buf, n);
    unsigned sum = crypto_checksum(in_buf, n);
    if (cryptoarm_ctr_init(&cctx, use_asm, KEY128, 128, ICN_F5,
                           CTR_WIDTH_128)) return 0;
    cryptoarm_ctr_xor(&cctx, in_buf, n);
    for (unsigned i = 0; i < n; i++)
        if (in_buf[i] != backup[i]) return 0;
    return sum;
}

unsigned _cryptoarm_ctr_c_roundtrip(unsigned n)
{
    return ctr_roundtrip(0, n);
}

unsigned _cryptoarm_ctr_asm_roundtrip(unsigned n)
{
    return ctr_roundtrip(1, n);
}

static cryptoarm_gcm_ctx gctx; /* 1008 bytes: both schedules + Htable */

static unsigned gcm_roundtrip(int use_asm, unsigned n)
{
    unsigned char tag[GCM_TAG];
    if (!n || n > BUF_BYTES) return 0;
    if (cryptoarm_gcm_init(&gctx, use_asm, KEY128, 128)) return 0;
    cryptoarm_gcm_encrypt(&gctx, ICN_F5, 12, 0, 0, in_buf, n, tag);
    unsigned sum = crypto_checksum(in_buf, n) + crypto_checksum(tag, GCM_TAG);
    if (cryptoarm_gcm_init(&gctx, use_asm, KEY128, 128)) return 0;
    if (cryptoarm_gcm_decrypt(&gctx, ICN_F5, 12, 0, 0, in_buf, n, tag)) return 0;
    for (unsigned i = 0; i < n; i++)
        if (in_buf[i] != backup[i]) return 0;
    return sum;
}

unsigned _cryptoarm_gcm_c_roundtrip(unsigned n)
{
    return gcm_roundtrip(0, n);
}

unsigned _cryptoarm_gcm_asm_roundtrip(unsigned n)
{
    return gcm_roundtrip(1, n);
}

/* ---- PASS/FAIL gate ------------------------------------------------------ */

extern int crypto_ossl_mont_asm(unsigned *, const unsigned *, const unsigned *,
                                 const unsigned *, const unsigned *, int);

static int mont_check(void)
{
    /* N = 2^64 - 1, hence R = 1 mod N, n0 = 1. (N-1)^2 = 1 mod N. */
    unsigned mod[2] = {~0u, ~0u}, x[2] = {~1u, ~0u}, out[2], n0 = 1;
    return crypto_ossl_mont_asm(out, x, x, mod, &n0, 2) == 1 &&
           out[0] == 1 && out[1] == 0;
}

int diagnose(void)
{
    if (!mont_check()) return 37;
    unsigned st = _crypto_selftest();
    if (st) return (int)st;
    st = _crypto_ossl_selftest();
    if (st) return (int)(20 + st); /* 21..29/110 + 1.2j-1 codes 30..38/130+ */
    if (_crypto_prepare() != BUF_BYTES) return 10;
    if (!_crypto_aes128_roundtrip()) return 11;
    if (!_crypto_aes256_roundtrip()) return 12;
    if (!_crypto_chacha_roundtrip(64)) return 13;
    if (!_crypto_chacha_roundtrip(BUF_BYTES)) return 14;
    if (!_crypto_ossl_aes128_roundtrip()) return 15;
    if (!_crypto_ossl_aes256_roundtrip()) return 16;
    if (!_crypto_ossl_chacha_roundtrip(64)) return 17;
    if (!_crypto_ossl_chacha_roundtrip(BUF_BYTES)) return 18;
    /* 1.2j-1: one small roundtrip per family per implementation; the
     * vector gates already ran inside the selftests. */
    if (_cryptoarm_sha256_selftest()) return 30;
    if (!_cryptoarm_sha1_c_roundtrip(64)) return 31;
    if (!_cryptoarm_sha1_asm_roundtrip(64)) return 31;
    if (!_cryptoarm_sha256_c_roundtrip(64)) return 32;
    if (!_cryptoarm_sha256_asm_roundtrip(64)) return 32;
    if (!_cryptoarm_poly1305_c_roundtrip(64)) return 33;
    if (!_cryptoarm_poly1305_asm_roundtrip(64)) return 33;
    if (_cryptoarm_ghash_c_roundtrip(64) !=
        _cryptoarm_ghash_asm_roundtrip(64)) return 34;
    if (!_cryptoarm_ctr_c_roundtrip(64)) return 35;
    if (!_cryptoarm_ctr_asm_roundtrip(64)) return 35;
    if (_cryptoarm_gcm_c_roundtrip(64) != _cryptoarm_gcm_asm_roundtrip(64))
        return 36;
    return 0;
}
