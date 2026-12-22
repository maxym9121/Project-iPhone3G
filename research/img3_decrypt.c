/* Stage 1.2h-1: minimal read-only IMG3 container parser + AES-CBC
 * payload decryptor for the 8C148 ramdisk images, built on the
 * project's validated AES (research/crypto.c, FIPS-197 vectors).
 *
 * IMG3 on-disk layout (empirically confirmed on this IPSW, tags are
 * stored byte-reversed as little-endian words, sizes big-endian):
 *   0x00 "Img3" magic (byte-reversed), fullSize u32be, dataSize u32be,
 *   shshOffset u32be; then sections of {tag u32le, fullSize u32be,
 *   dataSize u32be, data[dataSize], padding to fullSize}. The ramdisk
 *   payload is the DATA section, AES-128-CBC encrypted with the
 *   per-image IV/key; plaintext is a UDIF disk image ("koly" trailer).
 *
 * Usage: img3_decrypt <in> <out> <iv-hex-32> <key-hex-32>
 * Host-only PC tool; key material stays in .local, never in git. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crypto.h"

#ifdef _WIN32
#define FSEEK64 _fseeki64
#define FTELL64 _ftelli64
#else
#define FSEEK64 fseeko
#define FTELL64 ftello
#endif

static unsigned le32(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex16(const char *hex, unsigned char out[16])
{
    if (strlen(hex) != 32)
        return -1;
    for (int i = 0; i < 16; i++) {
        int hi = hexval((unsigned char)hex[2 * i]);
        int lo = hexval((unsigned char)hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: %s <in.img3> <out> <iv-hex32> <key-hex32>\n",
                argv[0]);
        return 2;
    }
    unsigned char iv[16], key[16];
    if (parse_hex16(argv[3], iv) != 0 || parse_hex16(argv[4], key) != 0) {
        fprintf(stderr, "iv/key must be 32 hex chars each\n");
        return 2;
    }
    FILE *in = fopen(argv[1], "rb");
    if (!in) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    if (FSEEK64(in, 0, SEEK_END) != 0)
        return 1;
    long long fsize = FTELL64(in);
    FSEEK64(in, 0, SEEK_SET);
    unsigned char hdr[16];
    if (fread(hdr, 1, 16, in) != 16) {
        fprintf(stderr, "short header\n");
        return 1;
    }
    if (memcmp(hdr, "\x33\x67\x6d\x49", 4) != 0 &&
        memcmp(hdr, "Img3", 4) != 0) {
        fprintf(stderr, "not an IMG3 container\n");
        return 1;
    }
    unsigned long long full = le32(hdr + 4), dsize = le32(hdr + 8);
    fprintf(stderr, "META img3_full %llu\n", full);
    fprintf(stderr, "META img3_data %llu\n", dsize);
    if (full < dsize || full > (unsigned long long)fsize) {
        fprintf(stderr, "implausible sizes\n");
        return 1;
    }
    /* Walk sections; keep the DATA payload and the TYPE value. The
     * 8C148 ramdisks carry a 4-byte field (content == the image type,
     * byte-reversed) right after the 16-byte header, so the first
     * section starts at 20. */
    unsigned char *payload = NULL;
    unsigned long long payload_len = 0;
    char type_value[8] = {0};
    long long p = 20;
    while (p + 12 <= fsize) {
        unsigned char sh[12];
        if (FSEEK64(in, p, SEEK_SET) != 0 ||
            fread(sh, 1, 12, in) != 12)
            break;
        char tag[5];
        for (int i = 0; i < 4; i++)
            tag[3 - i] = (char)sh[i]; /* tags are byte-reversed on disk */
        tag[4] = 0;
        unsigned long long sfull = le32(sh + 4), sdata = le32(sh + 8);
        if (sfull < 12 || sdata > sfull - 12 || p + (long long)sfull > fsize) {
            fprintf(stderr, "META section_stop %s at %lld\n", tag, p);
            break;
        }
        if (strcmp(tag, "DATA") == 0) {
            free(payload);
            payload = malloc(sdata);
            if (!payload)
                return 1;
            if (FSEEK64(in, p + 12, SEEK_SET) != 0 ||
                fread(payload, 1, sdata, in) != sdata) {
                fprintf(stderr, "short DATA read\n");
                return 1;
            }
            payload_len = sdata;
        } else if (strcmp(tag, "TYPE") == 0 && sdata >= 4 && sdata < 8) {
            unsigned char t[8];
            if (FSEEK64(in, p + 12, SEEK_SET) != 0 ||
                fread(t, 1, sdata, in) != sdata)
                break;
            for (int i = 0; i < (int)sdata; i++)
                type_value[i] = (char)t[sdata - 1 - i];
        }
        p += (long long)sfull;
    }
    fclose(in);
    if (!payload) {
        fprintf(stderr, "no DATA section\n");
        return 1;
    }
    fprintf(stderr, "META type %s\n", type_value);
    fprintf(stderr, "META payload_len %llu\n", payload_len);

    /* AES-128-CBC decrypt the whole payload in place. */
    aes_ctx ctx;
    if (aes_expand_key(&ctx, key, 128) != 0)
        return 1;
    unsigned char prev[16], blk[16];
    memcpy(prev, iv, 16);
    for (unsigned long long off = 0; off + 16 <= payload_len; off += 16) {
        memcpy(blk, payload + off, 16);
        unsigned char dec[16];
        aes_decrypt_block(&ctx, blk, dec);
        for (int i = 0; i < 16; i++)
            payload[off + i] = (unsigned char)(dec[i] ^ prev[i]);
        memcpy(prev, blk, 16);
    }
    FILE *out = fopen(argv[2], "wb");
    if (!out) {
        fprintf(stderr, "cannot create %s\n", argv[2]);
        return 1;
    }
    fwrite(payload, 1, payload_len, out);
    fclose(out);
    {
        char head[5] = {0};
        for (int i = 0; i < 4; i++)
            head[i] = (payload[1024 + i] >= 32 && payload[1024 + i] < 127)
                          ? (char)payload[1024 + i] : '?';
        fprintf(stderr, "META vh_sig_at_1024 %s\n", head);
    }
    free(payload);
    return 0;
}
