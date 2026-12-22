#include "legacy.h"
#include "../research/crypto.h"
#include "../research/cryptoasm.h"
#include "../research/crypto_vectors.h"

/* Stage 1.2g-9 / 1.2i-3: on-device crypto checks plus probe entry points
 * for the Unicorn meter (native/tests_crypto.py). Official FIPS-197 and
 * RFC 8439 vectors run inside crypto_selftest() (portable C) and
 * crypto_ossl_selftest() (OpenSSL armv4 assembly paths); the probes
 * additionally round-trip the algorithms over the static buffer and
 * return the shared crypto_checksum so the tests can pin guest == host
 * == the other implementation. Static memory only: the portable key
 * schedule is 244 bytes, the OpenSSL-shaped context 488 and ChaCha20
 * keeps one 64-byte keystream block, so the cipher state is bounded
 * regardless of the input size. */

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

/* ---- PASS/FAIL gate ------------------------------------------------------ */

int diagnose(void)
{
    unsigned st = _crypto_selftest();
    if (st) return (int)st;
    st = _crypto_ossl_selftest();
    if (st) return (int)(20 + st); /* 21..29/110: vector codes via the asm paths */
    if (_crypto_prepare() != BUF_BYTES) return 10;
    if (!_crypto_aes128_roundtrip()) return 11;
    if (!_crypto_aes256_roundtrip()) return 12;
    if (!_crypto_chacha_roundtrip(64)) return 13;
    if (!_crypto_chacha_roundtrip(BUF_BYTES)) return 14;
    if (!_crypto_ossl_aes128_roundtrip()) return 15;
    if (!_crypto_ossl_aes256_roundtrip()) return 16;
    if (!_crypto_ossl_chacha_roundtrip(64)) return 17;
    if (!_crypto_ossl_chacha_roundtrip(BUF_BYTES)) return 18;
    return 0;
}
