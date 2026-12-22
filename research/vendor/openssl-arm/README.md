# OpenSSL armv4 assembly — vendored for Stage 1.2i-3

Port of the OpenSSL ARMv4 AES and ChaCha20 cores to the project Mach-O
pipeline (iPhone1,2 / ARM1176JZF-S / iOS 4.2.1, A32, no Thumb-2, no NEON,
LLVM 15 IAS, MRC / freestanding). License: **Apache-2.0** (OpenSSL 3.x
relicense era; the text is vendored verbatim in `LICENSE`).

## Upstream sources

| File here | Origin | Commit / branch | SHA-256 |
|---|---|---|---|
| `ossl_aes_armv4.S` | generated from `netbsd-pregen/aes-armv4.S` (NetBSD trunk `crypto/external/bsd/openssl/lib/libcrypto/arch/arm/`, itself generated from OpenSSL 3.x `crypto/aes/asm/aes-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `4b2ee6cf32eac3c1e7645787c514484cba6c1b31e9df3290a45f207715658032` |
| `ossl_chacha_armv4.S` | generated from `netbsd-pregen/chacha-armv4.S` (same dir; OpenSSL 3.x `crypto/chacha/asm/chacha-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `c81c3f85f2919e52f70803fecaca8d600cfc081c9a2c719fe5616cdd65e471c1` |
| `arm_asm.h` | NetBSD trunk, same dir (verbatim copy) | `5be724c38d` 2023-05-09 | `3e6a0e97989565076453fc250124f0e6c358fbfe3f59b190f540a6c893c52986` |
| `arm_arch.h` | openssl-3.5 branch `crypto/arm_arch.h`, fetched 2026-12-23 (verbatim copy; branch head `8ff3187becb3df0f853d6362457e828bcc17dd2c`) | file last commit `95ba0c6a2e` 2026-12-01 | `6a484089b0569c5f91408bed0a9a88ba2262b3c1ba291c082cd4d66de99d7032` |
| `LICENSE` | openssl-3.5 branch `LICENSE.txt` (Apache-2.0 text, verbatim) | `8ff3187becb3df0f853d6362457e828bcc17dd2c` | `7d5450cb2d142651b8afa315b5f238efc805dad827d91ba367d8516bc9d49e7a` |

Pre-generated upstream copies were taken from the NetBSD mirror because the
OpenSSL repository ships only the perl generators; running perl is not
allowed on this machine. The local mirror with the hashes above lives in
`.local/vendor_survey/netbsd-pregen/` (see its `SOURCES.md`); the survey
context is `research/vendor_survey/codec_catalog.md`, section
"OpenSSL armv4-asm".

## Adaptations (LLVM 15 IAS / Mach-O A32)

Regenerated wholesale by `convert_from_netbsd_pregen.py`
(`python research/vendor/openssl-arm/convert_from_netbsd_pregen.py` from
the repository root; do not edit the `.S` files by hand). Everything not
listed below is byte-verbatim upstream:

1. ELF-only directives dropped: `.type X,%function`/`%object` and
   `.size X,.-X` are "unknown directive" under the Mach-O object writer.
2. The upstream `.globl` on `AES_encrypt`, `AES_decrypt`,
   `AES_set_encrypt_key`, `AES_set_decrypt_key`, `AES_set_enc2dec_key`
   and `ChaCha20_ctr32` removed — these labels stay file-local, because
   the C ABI adds a leading underscore on Mach-O and an undecorated
   global would never be reachable from C anyway. Thin branch stubs
   (`b label`, argument registers and `lr` untouched) export the project
   entry points; internal labels are NOT renamed:
   - `_crypto_ossl_aes_encrypt_asm` -> `AES_encrypt`
   - `_crypto_ossl_aes_decrypt_asm` -> `AES_decrypt`
   - `_crypto_ossl_aes_set_encrypt_key_asm` -> `AES_set_encrypt_key`
   - `_crypto_ossl_aes_set_enc2dec_key_asm` -> `AES_set_enc2dec_key`
   - `_crypto_ossl_chacha20_ctr32_asm` -> `ChaCha20_ctr32`
3. Every constant pool that lives inside `__text` (the `AES_Te`/`AES_Td`
   tables, the ChaCha20 `.Lsigma`/`.Lone` words and the armcap word, and
   the trailing CRYPTOGAMS signature string) is wrapped in
   `.data_region jt32` / `.end_data_region` so the object carries
   LC_DATA_IN_CODE entries; `native/isa.py` decodes every non-excluded
   word of `__text` and the table words (condition field `0xF` and
   similar) are not decodable A32. The pool regions never cross label
   (atom) boundaries — ld64 asserts on regions that span atoms — hence
   the three separate ChaCha20 pool regions.
4. The signature string is realigned (`.align 2` inserted; upstream has
   none) and zero-padded from 49 to 52 bytes so the region satisfies the
   audit's 4-byte containment contract (the C string ends at the first
   NUL either way).
5. Kept as-is, by upstream design: GNU `@` comments (the pinned IAS
   accepts them for ARM), log2 `.align` semantics (as in
   `research/dsp_a32.s`), the `__APPLE__` `adr`-based table addressing
   (selected by the apple-ios target), the `__ARM_ARCH__<7` byte
   load/store paths (ARMv6 selects them; `rev` exists only in the
   ARMv7+ branches and never enters the binary), the `__clang__`
   `ldrhsb -> ldrbhs` mapping in the ChaCha20 file, and the
   `.word 0xE12FFF1E`-era ARMv4 interworking returns under
   `__ARM_ARCH__>=5` guards (pop `{...,pc}`, ARM1176-safe).
6. The NEON code (`ChaCha20_neon`, `sha*_neon` analogues) is compiled
   out, not deleted: the vendored `arm_arch.h` defaults
   `__ARM_MAX_ARCH__` to `__ARM_ARCH__` = 6, so `#if __ARM_MAX_ARCH__>=7`
   sections and the `.comm OPENSSL_armcap_P` never assemble. No `.arch
   armv7-a`/`.fpu neon` survives; the ISA audit verifies this.

## Entry points and C API

`research/cryptoasm.h` / `research/cryptoasm.c` wrap the stubs above:

- `crypto_ossl_aes_expand_key(ctx, key, key_bits)` — builds both
  schedules (`AES_set_encrypt_key` + `AES_set_enc2dec_key`);
- `crypto_ossl_aes_encrypt_block` / `crypto_ossl_aes_decrypt_block`;
- `crypto_ossl_chacha20_xor(buf, n, key, counter, nonce)` — RFC 8439
  shape; word assembly is done in C, the core runs in assembly; a
  partial final block is handled on a bounded 64-byte static scratch;
- `crypto_ossl_selftest()` — the same FIPS-197 C.1/C.2/C.3 and
  RFC 8439 2.3.2/2.4.2 vectors as `crypto_selftest()`, driven through
  the assembly.

The `crypto_ossl_aes_ctx` layout (enc schedule at 0, round count at 240,
dec schedule at 244, second round count at 484) is checked by
`crypto_ossl_selftest` (code 90) because the assembly reads "rounds" at
the fixed OpenSSL `AES_KEY` offset `[key+240]`.

## Verification status (this tree)

- Official vectors: `crypto_ossl_selftest` returns 0 in Unicorn
  ARM1176, release -Os and debug -O0; `diagnose()` returns 0 in both
  profiles (native/tests_crypto.py, native/tests_platform.py budgets).
- Cross-implementation equality: the assembly reproduces the portable C
  ciphertext/keystream checksums on the shared LCG corpus byte for byte
  (AES-128 1813, AES-256 2488, ChaCha20 7415 @64 bytes pinned to the
  host references from research/crypto_bench.c).
- Unicorn code-hook counters (not cycles, not device time), release -Os:
  AES-128 full roundtrip probe 14167 -> 2876 hooks, AES-256
  19222 -> 3896, ChaCha20 xor(4096) probe 292061 -> 204287
  (out/research/crypto_guest.json).

## Constant-time status (honest notes)

- **AES (T-tables) is NOT constant-time.** `AES_Te`/`AES_Td` are indexed
  by secret-dependent bytes (`ldr [r10,r7,lsl#2]`): classic
  cache-timing side channel, inherited from OpenSSL unchanged. This is
  the documented OpenSSL armv4 behaviour (see codec_catalog.md "CT
  notes"); for a constant-time ARMv6 AES the C alternative would be
  BearSSL `aes_ct` (bitsliced), deliberately much slower. The threat
  model here is a single-user device without untrusted local code
  sharing the L1/L2 — the trade-off is accepted and marked for the
  application scenario, not hidden.
- **ChaCha20 (scalar ARX) is constant-time** in the secret: only adds,
  xors, rotates and public constants; no data-dependent branches,
  indices or memory addressing (the byte `len` tail loop depends only on
  the public length).

## Not vendored here (next candidates)

`sha1-armv4-large.S`, `sha256-armv4.S`, `poly1305-armv4.S`,
`armv4-mont.S` — same recipe applies (catalog section "OpenSSL
armv4-asm", plan item 3 of codec_catalog.md).
