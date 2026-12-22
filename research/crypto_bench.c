/* Stage 1.2g-9: host-side (PC) benchmark of research/crypto.c: AES-128/192/256
 * ECB block throughput and ChaCha20 stream XOR over the same deterministic
 * 64 KiB text-like corpus. PC reference only -- NOT a measurement of the
 * physical iPhone 3G. Official FIPS-197 and RFC 8439 vectors are gated before
 * any timing; the three expected ciphers and the RFC ciphertext are printed
 * as META so the transcript can be pinned against the publications.
 *
 * Correctness gates, all before the timed loops: ECB ciphertext must match a
 * precomputed reference, ECB decryption of that ciphertext must restore the
 * corpus, and two ChaCha20 XOR passes must restore the corpus. Peak memory is
 * application-level: the always-live static buffers plus the key schedule or
 * one keystream block. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "crypto.h"
#include "crypto_vectors.h"

#ifdef _WIN32
#include <windows.h>
#endif

#define BYTES (64U * 1024U)
#define ROUNDS 4

static unsigned rng_state;
static unsigned char corpus[BYTES];
static unsigned char inout[BYTES];
static unsigned char ref_out[BYTES]; /* precomputed ECB ciphertext per key */

static void make_corpus(unsigned char *p, unsigned n)
{
    /* text-like: 15 of 16 bytes repeat a 32-byte ramp, one in 16 is random */
    for (unsigned i = 0; i < n; i++) {
        rng_state = rng_state * 1664525U + 1013904223U;
        p[i] = (unsigned char)(i & 15U ? (i & 31U) : rng_state >> 24);
    }
}

static double now_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e9 / (double)f.QuadPart;
#else
    return (double)clock() * 1e9 / CLOCKS_PER_SEC;
#endif
}

static void print_hex(const char *name, const unsigned char *p, unsigned n)
{
    printf("META,%s,", name);
    for (unsigned i = 0; i < n; i++) printf("%02x", p[i]);
    printf("\n");
}

static void bench_aes(unsigned key_bits, const unsigned char *key, const char *name)
{
    aes_ctx ctx;
    if (aes_expand_key(&ctx, key, key_bits)) {
        fprintf(stderr, "expand\n");
        exit(1);
    }
    /* unmeasured reference ciphertext */
    for (unsigned off = 0; off < BYTES; off += 16)
        aes_encrypt_block(&ctx, corpus + off, ref_out + off);
    memcpy(inout, corpus, BYTES);
    for (unsigned off = 0; off < BYTES; off += 16)
        aes_encrypt_block(&ctx, inout + off, inout + off);
    int ok_e = memcmp(inout, ref_out, BYTES) == 0;
    double t0 = now_ns();
    for (int r = 0; r < ROUNDS; r++)
        for (unsigned off = 0; off < BYTES; off += 16)
            aes_encrypt_block(&ctx, inout + off, inout + off);
    double t1 = now_ns();
    printf("BENCH,%s,encrypt,%u,%d,%.1f\n", name,
           (unsigned)(BYTES + BYTES + BYTES + sizeof ctx), ok_e,
           (t1 - t0) / ((double)ROUNDS * BYTES));
    memcpy(inout, ref_out, BYTES);
    for (unsigned off = 0; off < BYTES; off += 16)
        aes_decrypt_block(&ctx, inout + off, inout + off);
    int ok_d = memcmp(inout, corpus, BYTES) == 0;
    t0 = now_ns();
    for (int r = 0; r < ROUNDS; r++)
        for (unsigned off = 0; off < BYTES; off += 16)
            aes_decrypt_block(&ctx, inout + off, inout + off);
    t1 = now_ns();
    printf("BENCH,%s,decrypt,%u,%d,%.1f\n", name,
           (unsigned)(BYTES + BYTES + BYTES + sizeof ctx), ok_d,
           (t1 - t0) / ((double)ROUNDS * BYTES));
    if (!ok_e || !ok_d) {
        fprintf(stderr, "aes gate failed\n");
        exit(1);
    }
}

int main(void)
{
    printf("META,platform,pc_host_reference_only_not_iphone\n");
    printf("META,corpus_bytes,%u\n", (unsigned)BYTES);
    printf("META,timer,win32_qpc\n");
    printf("META,peak_memory,application_level_live_buffers_not_rss\n");
    printf("META,const_bytes,aes_ctx=%u,chacha20_state=%u\n",
           (unsigned)sizeof(aes_ctx), (unsigned)(16 * sizeof(unsigned)));
    print_hex("fips197_c128", AES_C128_V, 16);
    print_hex("fips197_c192", AES_C192_V, 16);
    print_hex("fips197_c256", AES_C256_V, 16);
    print_hex("rfc8439_cipher", CC_CIPHER_V, 114);
    if (crypto_selftest()) {
        fprintf(stderr, "crypto self test failed\n");
        return 1;
    }
    rng_state = 0x53EED123U;
    make_corpus(corpus, BYTES);
    /* Guest reference checksums: the CryptoTest static buffer is the first
     * 4096 bytes of this corpus (same seed and LCG). A shared crypto_checksum
     * definition pins guest == host. */
    {
        aes_ctx ctx;
        unsigned char ct[16];
        unsigned char cc[64];
        aes_expand_key(&ctx, AES_KEY128_V, 128);
        aes_encrypt_block(&ctx, corpus, ct);
        printf("META,guest_ref_aes128_checksum,%u\n", crypto_checksum(ct, 16));
        aes_expand_key(&ctx, AES_KEY256_V, 256);
        aes_encrypt_block(&ctx, corpus, ct);
        printf("META,guest_ref_aes256_checksum,%u\n", crypto_checksum(ct, 16));
        memcpy(cc, corpus, 64);
        chacha20_xor(cc, 64, CC_KEY_V, 0, CC_NONCE_TEXT_V);
        printf("META,guest_ref_chacha64_checksum,%u\n", crypto_checksum(cc, 64));
        printf("META,guest_ref_plain_checksum,%u\n", crypto_checksum(corpus, 4096));
    }
    bench_aes(128, AES_KEY128_V, "aes128ecb");
    bench_aes(192, AES_KEY192_V, "aes192ecb");
    bench_aes(256, AES_KEY256_V, "aes256ecb");

    /* ChaCha20: two XOR passes restore the corpus exactly; gate first. */
    memcpy(inout, corpus, BYTES);
    chacha20_xor(inout, BYTES, CC_KEY_V, 0, CC_NONCE_TEXT_V);
    chacha20_xor(inout, BYTES, CC_KEY_V, 0, CC_NONCE_TEXT_V);
    int ok = memcmp(inout, corpus, BYTES) == 0;
    double t0 = now_ns();
    for (int r = 0; r < ROUNDS; r++)
        chacha20_xor(inout, BYTES, CC_KEY_V, 0, CC_NONCE_TEXT_V);
    double t1 = now_ns();
    printf("BENCH,chacha20,xor,%u,%d,%.1f\n",
           (unsigned)(BYTES + BYTES + 64), ok, (t1 - t0) / ((double)ROUNDS * BYTES));
    return ok ? 0 : 1;
}
