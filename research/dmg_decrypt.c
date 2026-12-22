/* Stage 1.2h-1: decryptor for Apple "encrcdsa" v2 disk images (iPhoneOS
 * root filesystem DMGs), built on the project's validated AES-128
 * (research/crypto.c, FIPS-197 vectors) and portable SHA-1/HMAC-SHA-1
 * (research/sha1.c, RFC 6234 / RFC 2202 vectors).
 *
 * Header layout (all fields big-endian), cross-checked against the
 * actual 8C148 image and the reference vfdecrypt.c (dmg2img project,
 * Weinmann/Appelbaum/Fromme, MIT license):
 *   0x00  sig[8]           "encrcdsa"
 *   0x08  version  u32     2
 *   0x0C  enc_iv_size u32  16
 *   0x10  unk1 u32         5
 *   0x14  unk2 u32         0x80000001
 *   0x18  unk3 u32         128 = cipher key size in bits (AES-128)
 *   0x1C  unk4 u32         91
 *   0x20  unk5 u32         160 (HMAC-SHA-1 digest bits)
 *   0x24  uuid[16]
 *   0x34  blocksize u32    4096
 *   0x38  datasize u64     plaintext length starting at dataoffset
 *   0x40  dataoffset u64   ciphertext start inside the encrypted file
 *   0x4C  keyblob_count u32, then count * (offset u64, length u64, type u32)
 *
 * Key material: the iPhoneOS rootfs DMG is not password-protected; the
 * hex key handed to -k is 72 characters = 16-byte AES-128 content key
 * followed by a 20-byte HMAC-SHA-1 key. The per-chunk IV is the first
 * 16 bytes of HMAC-SHA-1(hmac_key || BE32(chunk_no)), matching
 * vfdecrypt's compute_iv(); the decrypted stream starts at dataoffset
 * and is exactly datasize bytes (the inner UDIF image).
 *
 * Usage:
 *   dmg_decrypt --selftest
 *   dmg_decrypt <in.dmg> <out.dmg> <keyhex72>
 *
 * Host-only tool; it must never be built for the guest because the
 * project has no license to ship decryption code tied to Apple images. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "crypto.h"
#include "sha1.h"

#define HDR_SIZE 512
#define OFF_VERSION 0x08
#define OFF_IVSIZE 0x0C
#define OFF_KEYBITS 0x18
#define OFF_BLOCKSIZE 0x34
#define OFF_DATASIZE 0x38
#define OFF_DATAOFFSET 0x40

#ifdef _WIN32
#define FSEEK64 _fseeki64
#define FTELL64 _ftelli64
#else
#define FSEEK64 fseeko
#define FTELL64 ftello
#endif

static unsigned be32(const unsigned char *p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

static unsigned long long be64(const unsigned char *p)
{
    return ((unsigned long long)be32(p) << 32) | be32(p + 4);
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_key(const char *hex, unsigned char aes_key[16],
                     unsigned char hmac_key[20])
{
    size_t n = strlen(hex), i;
    if (n != 72)
        return -1;
    for (i = 0; i < 36; i++) {
        int hi = hexval((unsigned char)hex[2 * i]);
        int lo = hexval((unsigned char)hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        if (i < 16)
            aes_key[i] = (unsigned char)((hi << 4) | lo);
        else
            hmac_key[i - 16] = (unsigned char)((hi << 4) | lo);
    }
    return 0;
}

/* CBC-decrypt n bytes (multiple of 16) in place with the given IV. */
static void cbc_decrypt(const aes_ctx *ctx, unsigned char *buf, unsigned n,
                        const unsigned char iv[16])
{
    unsigned char prev[16], cur[16], blk[16];
    unsigned off, i;

    memcpy(prev, iv, 16);
    for (off = 0; off + 16 <= n; off += 16) {
        memcpy(cur, buf + off, 16);
        aes_decrypt_block(ctx, cur, blk);
        for (i = 0; i < 16; i++)
            buf[off + i] = (unsigned char)(blk[i] ^ prev[i]);
        memcpy(prev, cur, 16);
    }
}

static void chunk_iv(const unsigned char hmac_key[20], unsigned chunk_no,
                     unsigned char iv[16])
{
    unsigned char mac[SHA1_DIGEST], in[4];

    in[0] = (unsigned char)(chunk_no >> 24);
    in[1] = (unsigned char)(chunk_no >> 16);
    in[2] = (unsigned char)(chunk_no >> 8);
    in[3] = (unsigned char)chunk_no;
    hmac_sha1(hmac_key, 20, in, 4, mac);
    memcpy(iv, mac, 16);
}

/* Decrypt the data region of an opened "encrcdsa" file into out.
 * Returns 0 on success; *out_len receives the plaintext byte count. */
static int decrypt_stream(FILE *in, FILE *out, const unsigned char aes_key[16],
                          const unsigned char hmac_key[20],
                          unsigned long long dataoffset,
                          unsigned long long datasize, unsigned blocksize,
                          unsigned long long *out_len)
{
    aes_ctx ctx;
    unsigned char *buf;
    unsigned long long left = datasize, pos = dataoffset;
    unsigned chunk_no = 0;
    sha1_ctx sha;

    if (blocksize % 16 != 0 || blocksize == 0 || blocksize > 1u << 20)
        return -1;
    if (aes_expand_key(&ctx, aes_key, 128) != 0)
        return -1;
    buf = malloc(blocksize);
    if (!buf)
        return -1;
    sha1_init(&sha);
    while (left) {
        unsigned char iv[16];
        unsigned take;

        if (FSEEK64(in, (long long)pos, SEEK_SET) != 0) {
            free(buf);
            return -2;
        }
        if (fread(buf, 1, blocksize, in) != blocksize) {
            free(buf);
            return -3; /* ciphertext region must be block-padded */
        }
        chunk_iv(hmac_key, chunk_no, iv);
        cbc_decrypt(&ctx, buf, blocksize, iv);
        take = (left < blocksize) ? (unsigned)left : blocksize;
        if (fwrite(buf, 1, take, out) != take) {
            free(buf);
            return -4;
        }
        sha1_update(&sha, buf, take);
        left -= take;
        pos += blocksize;
        chunk_no++;
        if (chunk_no == 0) { /* u32 chunk counter would wrap */
            free(buf);
            return -5;
        }
    }
    free(buf);
    *out_len = datasize;
    {
        unsigned char md[SHA1_DIGEST], i;
        sha1_final(&sha, md);
        fprintf(stderr, "META out_sha1 ");
        for (i = 0; i < SHA1_DIGEST; i++)
            fprintf(stderr, "%02x", md[i]);
        fprintf(stderr, "\n");
    }
    return 0;
}

/* ---- synthetic round-trip (no Apple data involved) ---- */

static unsigned lcg_state = 0x12345678u;

static unsigned char lcg_byte(void)
{
    lcg_state = lcg_state * 1103515245u + 12345u;
    return (unsigned char)(lcg_state >> 16);
}

static int selftest(void)
{
    /* Deterministic synthetic image: 32 blocks of pseudo-random
     * plaintext, the standard header shape, fixed non-secret keys. */
    unsigned char aes_key[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                                 13, 14, 15, 16};
    unsigned char hmac_key[20];
    unsigned char *plain, *cipher, iv[16];
    unsigned char hdr[HDR_SIZE];
    aes_ctx enc;
    unsigned blk, off, i, nblocks = 32;
    const unsigned bs = 4096;
    FILE *src, *dst;
    unsigned long long got = 0;
    int rc;

    if (sha1_selftest() != 0) {
        fprintf(stderr, "SELFTEST sha1 vectors FAILED\n");
        return 1;
    }
    if (crypto_selftest() != 0) {
        fprintf(stderr, "SELFTEST crypto vectors FAILED\n");
        return 1;
    }
    for (i = 0; i < 20; i++)
        hmac_key[i] = (unsigned char)(0x41 + i);
    plain = malloc((size_t)nblocks * bs);
    cipher = malloc((size_t)nblocks * bs);
    if (!plain || !cipher || aes_expand_key(&enc, aes_key, 128) != 0) {
        fprintf(stderr, "SELFTEST alloc FAILED\n");
        return 1;
    }
    for (i = 0; i < (size_t)nblocks * bs; i++)
        plain[i] = lcg_byte();
    memcpy(cipher, plain, (size_t)nblocks * bs);
    /* encrypt with the same scheme (CBC + per-block HMAC IV) */
    for (blk = 0; blk < nblocks; blk++) {
        unsigned char prev[16];
        chunk_iv(hmac_key, blk, iv);
        memcpy(prev, iv, 16);
        for (off = 0; off < bs; off += 16) {
            unsigned char *p = cipher + (size_t)blk * bs + off;
            unsigned char e[16];
            for (i = 0; i < 16; i++)
                p[i] = (unsigned char)(p[i] ^ prev[i]);
            aes_encrypt_block(&enc, p, e);
            memcpy(p, e, 16);
            memcpy(prev, p, 16);
        }
    }
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr, "encrcdsa", 8);
    hdr[OFF_VERSION + 3] = 2;
    hdr[OFF_IVSIZE + 3] = 16;
    hdr[OFF_KEYBITS + 3] = 128;
    hdr[OFF_BLOCKSIZE] = (unsigned char)(bs >> 24);
    hdr[OFF_BLOCKSIZE + 1] = (unsigned char)(bs >> 16);
    hdr[OFF_BLOCKSIZE + 2] = (unsigned char)(bs >> 8);
    hdr[OFF_BLOCKSIZE + 3] = (unsigned char)bs;
    {
        unsigned long long ds = (unsigned long long)nblocks * bs;
        for (i = 0; i < 8; i++) {
            hdr[OFF_DATASIZE + 7 - i] = (unsigned char)(ds >> (8 * i));
            hdr[OFF_DATAOFFSET + 7 - i] = (unsigned char)(HDR_SIZE >> (8 * i));
        }
    }
    /* Write header + ciphertext + two trailing junk bytes, decrypt, and
     * require exact equality with the original plaintext. */
    src = tmpfile();
    dst = tmpfile();
    if (!src || !dst) {
        fprintf(stderr, "SELFTEST tmpfile FAILED\n");
        return 1;
    }
    fwrite(hdr, 1, sizeof(hdr), src);
    fwrite(cipher, 1, (size_t)nblocks * bs, src);
    fputc(0xAA, src);
    fputc(0xBB, src);
    fflush(src);
    FSEEK64(src, 0, SEEK_SET);
    rc = decrypt_stream(src, dst, aes_key, hmac_key, HDR_SIZE,
                        (unsigned long long)nblocks * bs, bs, &got);
    if (rc != 0) {
        fprintf(stderr, "SELFTEST decrypt rc=%d FAILED\n", rc);
        return 1;
    }
    if (got != (unsigned long long)nblocks * bs) {
        fprintf(stderr, "SELFTEST length FAILED\n");
        return 1;
    }
    FSEEK64(dst, 0, SEEK_SET);
    for (i = 0; i < (size_t)nblocks * bs; i++) {
        int c = fgetc(dst);
        if (c != plain[i]) {
            fprintf(stderr, "SELFTEST byte %u mismatch\n", i);
            return 1;
        }
    }
    fclose(src);
    fclose(dst);
    free(plain);
    free(cipher);
    fprintf(stderr, "META selftest ok blocks=%u blocksize=%u\n", nblocks, bs);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--selftest") == 0)
        return selftest();
    if (argc != 4) {
        fprintf(stderr, "usage: %s --selftest | <in.dmg> <out.dmg> <keyhex72>\n",
                argv[0]);
        return 2;
    }
    {
        FILE *in, *out;
        unsigned char hdr[HDR_SIZE], aes_key[16], hmac_key[20];
        unsigned long long datasize, dataoffset, len = 0;
        unsigned blocksize;
        clock_t t0;
        int rc;

        if (sha1_selftest() != 0) {
            fprintf(stderr, "sha1 selftest FAILED\n");
            return 1;
        }
        if (parse_key(argv[3], aes_key, hmac_key) != 0) {
            fprintf(stderr, "key must be exactly 72 hex chars\n");
            return 2;
        }
        in = fopen(argv[1], "rb");
        if (!in) {
            fprintf(stderr, "cannot open %s\n", argv[1]);
            return 1;
        }
        if (fread(hdr, 1, HDR_SIZE, in) != HDR_SIZE) {
            fprintf(stderr, "short header\n");
            return 1;
        }
        if (memcmp(hdr, "encrcdsa", 8) != 0) {
            fprintf(stderr, "not an encrcdsa image\n");
            return 1;
        }
        if (be32(hdr + OFF_VERSION) != 2 || be32(hdr + OFF_KEYBITS) != 128 ||
            be32(hdr + OFF_BLOCKSIZE) == 0) {
            fprintf(stderr, "unsupported header version/keysize\n");
            return 1;
        }
        blocksize = be32(hdr + OFF_BLOCKSIZE);
        datasize = be64(hdr + OFF_DATASIZE);
        dataoffset = be64(hdr + OFF_DATAOFFSET);
        if (FSEEK64(in, 0, SEEK_END) != 0)
            return 1;
        if (dataoffset + datasize > (unsigned long long)FTELL64(in)) {
            fprintf(stderr, "data region exceeds file\n");
            return 1;
        }
        out = fopen(argv[2], "wb");
        if (!out) {
            fprintf(stderr, "cannot create %s\n", argv[2]);
            return 1;
        }
        fprintf(stderr, "META version %u\n", be32(hdr + OFF_VERSION));
        fprintf(stderr, "META blocksize %u\n", blocksize);
        fprintf(stderr, "META dataoffset %llu\n", dataoffset);
        fprintf(stderr, "META datasize %llu\n", datasize);
        fprintf(stderr, "META keybits %u\n", be32(hdr + OFF_KEYBITS));
        t0 = clock();
        rc = decrypt_stream(in, out, aes_key, hmac_key, dataoffset, datasize,
                            blocksize, &len);
        fprintf(stderr, "META host_clock %ld\n", (long)(clock() - t0));
        fclose(in);
        fclose(out);
        if (rc != 0) {
            fprintf(stderr, "decrypt failed rc=%d\n", rc);
            return 1;
        }
        fprintf(stderr, "META out_bytes %llu\n", len);
        return 0;
    }
}
