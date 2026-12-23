/* Stage 1.2j-1: host (PC) harness for the cryptoarm C references.
 * Mirrors crypto_bench.c: every official-vector selftest gates before any
 * output, then the shared LCG corpus (seed 0x53EED123, first 4096 bytes
 * identical to CryptoTest.c) produces META reference checksums so the
 * Unicorn diagnostics can pin guest == host, and BENCH rows record
 * PC-only ns/byte for the portable C paths. The assembly paths cannot
 * run here (ARM code); their guest-side equality against these values is
 * checked in native/tests_crypto.py. */
#include <stdio.h>
#include <time.h>
#include "crypto.h"
#include "sha1.h"
#include "crypto_vectors.h"
#include "cryptoarm_sha256.h"
#include "cryptoarm_poly1305.h"
#include "cryptoarm_ghash.h"
#include "cryptoarm_ctr.h"
#include "cryptoarm_gcm.h"

#define CORPUS 4096u

static unsigned char corpus[CORPUS];
static unsigned char work[CORPUS];
/* Fixture ICN for the corpus runs: SP 800-38A F.5 initial counter block. */
static const unsigned char ICN_F5[16] = {
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
    0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

static void make_corpus(void)
{
    unsigned rng = 0x53EED123u, i;
    for (i = 0; i < CORPUS; i++) {
        rng = rng * 1664525u + 1013904223u;
        corpus[i] = (unsigned char)(i & 15u ? (i & 31u) : rng >> 24);
    }
}

static double ns_per_byte(unsigned n, unsigned reps, void (*fn)(void))
{
    clock_t t0, t1;
    unsigned r;
    t0 = clock();
    for (r = 0; r < reps; r++) fn();
    t1 = clock();
    return ((double)(t1 - t0) * 1000000000.0 / CLOCKS_PER_SEC) / ((double)n * reps);
}

static unsigned sha256_sum, sha1_sum, poly_sum, ghash_sum, ctr_sum, gcm_sum;

static void bench_sha256(void)
{
    unsigned char d[32];
    sha256(corpus, CORPUS, d);
    sha256_sum = crypto_checksum(d, 32);
}

static void bench_sha1(void)
{
    unsigned char d[20];
    sha1(corpus, CORPUS, d);
    sha1_sum = crypto_checksum(d, 20);
}

static void bench_poly(void)
{
    unsigned char tag[16];
    cryptoarm_poly1305(CC_KEY_V, corpus, CORPUS, tag);
    poly_sum = crypto_checksum(tag, 16);
}

static void bench_ghash(void)
{
    unsigned char y[16];
    cryptoarm_ghash(AES_KEY256_V, 0, 0, corpus, CORPUS, y);
    ghash_sum = crypto_checksum(y, 16);
}

static void bench_ctr(void)
{
    cryptoarm_ctr_ctx ctx;
    unsigned i;
    for (i = 0; i < CORPUS; i++) work[i] = corpus[i];
    if (cryptoarm_ctr_init(&ctx, 0, AES_KEY128_V, 128,
                           ICN_F5, CTR_WIDTH_128)) return;
    cryptoarm_ctr_xor(&ctx, work, CORPUS);
    ctr_sum = crypto_checksum(work, CORPUS);
}

static void bench_gcm(void)
{
    cryptoarm_gcm_ctx ctx;
    unsigned char tag[16];
    unsigned i;
    for (i = 0; i < CORPUS; i++) work[i] = corpus[i];
    if (cryptoarm_gcm_init(&ctx, 0, AES_KEY128_V, 128)) return;
    cryptoarm_gcm_encrypt(&ctx, ICN_F5, 12, 0, 0, work, CORPUS, tag);
    gcm_sum = crypto_checksum(work, CORPUS);
    gcm_sum += crypto_checksum(tag, 16);
}

int main(void)
{
    int rc;
    make_corpus();
    printf("META corpus_bytes %u\n", CORPUS);
    rc = sha256_selftest();
    printf("META sha256_selftest %d\n", rc);
    if (rc) return 1;
    rc = sha256_selftest_big();
    printf("META sha256_selftest_big %d\n", rc);
    if (rc) return 1;
    rc = poly1305_selftest();
    printf("META poly1305_selftest %d\n", rc);
    if (rc) return 2;
    rc = ghash_selftest();
    printf("META ghash_selftest %d\n", rc);
    if (rc) return 3;
    rc = ctr_selftest_c();
    printf("META ctr_selftest_c %d\n", rc);
    if (rc) return 4;
    rc = gcm_selftest_c();
    printf("META gcm_selftest_c %d\n", rc);
    if (rc) return 5;
    rc = crypto_selftest();
    printf("META crypto_selftest %d\n", rc);
    if (rc) return 6;
    printf("sizeof cryptoarm_ctr_ctx %u\n", (unsigned)sizeof(cryptoarm_ctr_ctx));
    printf("sizeof cryptoarm_gcm_ctx %u\n", (unsigned)sizeof(cryptoarm_gcm_ctx));
    printf("sizeof crypto_ossl_poly1305_ctx %u\n",
           (unsigned)sizeof(crypto_ossl_poly1305_ctx));
    /* Host reference checksums over the shared corpus. */
    bench_sha256();
    bench_sha1();
    bench_poly();
    bench_ghash();
    bench_ctr();
    bench_gcm();
    printf("META sha256_ct_checksum %u\n", sha256_sum);
    printf("META sha1_ct_checksum %u\n", sha1_sum);
    printf("META poly1305_tag_checksum %u\n", poly_sum);
    printf("META ghash_ct_checksum %u\n", ghash_sum);
    printf("META ctr_ct_checksum %u\n", ctr_sum);
    printf("META gcm_ct_checksum %u\n", gcm_sum);
    /* PC-only timings of the portable C paths (category: PC). */
    printf("BENCH,sha256,portable_c,32,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 200, bench_sha256));
    printf("BENCH,sha1,portable_c,20,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 200, bench_sha1));
    printf("BENCH,poly1305,portable_c,16,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 200, bench_poly));
    printf("BENCH,ghash,portable_c,16,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 100, bench_ghash));
    printf("BENCH,ctr128,portable_c,0,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 100, bench_ctr));
    printf("BENCH,gcm,portable_c,16,%d,%.2f\n", 1,
           ns_per_byte(CORPUS, 50, bench_gcm));
    return 0;
}
