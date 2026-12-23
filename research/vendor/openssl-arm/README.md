# OpenSSL armv4 assembly — vendored for Stages 1.2i-3 and 1.2j-1

Port of the OpenSSL ARMv4 AES, ChaCha20, SHA-1, SHA-256, Poly1305 and
GHASH cores to the project Mach-O pipeline (iPhone1,2 / ARM1176JZF-S /
iOS 4.2.1, A32, no Thumb-2, no NEON, LLVM 15 IAS, MRC / freestanding).
License: **Apache-2.0** (OpenSSL 3.x relicense era; the text is vendored
verbatim in `LICENSE`).

## Upstream sources

| File here | Origin | Commit / branch | SHA-256 |
|---|---|---|---|
| `ossl_aes_armv4.S` | generated from `netbsd-pregen/aes-armv4.S` (NetBSD trunk `crypto/external/bsd/openssl/lib/libcrypto/arch/arm/`, itself generated from OpenSSL 3.x `crypto/aes/asm/aes-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `4b2ee6cf32eac3c1e7645787c514484cba6c1b31e9df3290a45f207715658032` |
| `ossl_chacha_armv4.S` | generated from `netbsd-pregen/chacha-armv4.S` (same dir; OpenSSL 3.x `crypto/chacha/asm/chacha-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `c81c3f85f2919e52f70803fecaca8d600cfc081c9a2c719fe5616cdd65e471c1` |
| `ossl_sha1_armv4.S` | generated from `netbsd-pregen/sha1-armv4-large.S` (same dir; OpenSSL 3.x `crypto/sha/asm/sha1-armv4-large.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `2498a27447b55278025d8997641de512634241bcb65c32969e1bb8cd1ee251b1` |
| `ossl_sha256_armv4.S` | generated from `netbsd-pregen/sha256-armv4.S` (same dir; OpenSSL 3.x `crypto/sha/asm/sha256-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `3330239c8617cef0bd7a98b2b77706b7c34757b759b54fe6463fac464fb41fc8` |
| `ossl_poly1305_armv4.S` | generated from `netbsd-pregen/poly1305-armv4.S` (same dir; OpenSSL 3.x `crypto/poly1305/asm/poly1305-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `cd4071fcfbb3afa91ab858e89b0849233a760961ab75d19a7016bf5895bfe234` |
| `ossl_ghash_armv4.S` | generated from `netbsd-pregen/ghash-armv4.S` (same dir; OpenSSL 3.x `crypto/modes/asm/ghash-armv4.pl`) | NetBSD `5be724c38d` 2023-05-09 | source `c00aab25059aa9e785fddbc4d7ceef715149225c708b950874336838c3d6f169` |
| `arm_asm.h` | NetBSD trunk, same dir (verbatim copy) | `5be724c38d` 2023-05-09 | `3e6a0e97989565076453fc250124f0e6c358fbfe3f59b190f540a6c893c52986` |
| `arm_arch.h` | openssl-3.5 branch `crypto/arm_arch.h`, fetched 2026-12-23 (verbatim copy; branch head `8ff3187becb3df0f853d6362457e828bcc17dd2c`) | file last commit `95ba0c6a2e` 2026-12-01 | `6a484089b0569c5f91408bed0a9a88ba2262b3c1ba291c082cd4d66de99d7032` |
| `LICENSE` | openssl-3.5 branch `LICENSE.txt` (Apache-2.0 text, verbatim) | `8ff3187becb3df0f853d6362457e828bcc17dd2c` | `7d5450cb2d142651b8afa315b5f238efc805dad827d91ba367d8516bc9d49e7a` |

Stage 1.2j-1 also ports one C function from OpenSSL 3.x: the GHASH
key-table builder in `research/cryptoarm_ghash.c`
(`cryptoarm_ghash_build_htable`) is adapted from
`crypto/modes/gcm128.c` `gcm_init_4bit` (branch `openssl-3.5`, file
https://github.com/openssl/openssl/blob/openssl-3.5/crypto/modes/gcm128.c,
fetched 2026-12-23, Apache-2.0): the upstream REDUCE1BIT macro
(32-bit branch) and the Htable xor-combination shape are kept; the
little-endian dword swap the upstream applies for the ARM assembly under
`defined(__arm__)` is folded into the port, because this build always
targets the armv4 GHASH assembly. The rest of `gcm128.c` is NOT used —
the portable GHASH reference in the same project file follows SP
800-38D/the McGrew-Viega spec directly, and CTR/GCM composition
(`cryptoarm_ctr.c`, `cryptoarm_gcm.c`) is project-written.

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
   `AES_set_encrypt_key`, `AES_set_decrypt_key`, `AES_set_enc2dec_key`,
   `ChaCha20_ctr32`, `sha1_block_data_order`,
   `sha256_block_data_order`, `poly1305_init`, `poly1305_blocks`,
   `poly1305_emit`, `gcm_gmult_4bit` and `gcm_ghash_4bit` removed —
   these labels stay file-local, because the C ABI adds a leading
   underscore on Mach-O and an undecorated global would never be
   reachable from C anyway. Thin branch stubs (`b label`, argument
   registers and `lr` untouched) export the project entry points;
   internal labels are NOT renamed:
   - `_crypto_ossl_aes_encrypt_asm` -> `AES_encrypt`
   - `_crypto_ossl_aes_decrypt_asm` -> `AES_decrypt`
   - `_crypto_ossl_aes_set_encrypt_key_asm` -> `AES_set_encrypt_key`
   - `_crypto_ossl_aes_set_enc2dec_key_asm` -> `AES_set_enc2dec_key`
   - `_crypto_ossl_chacha20_ctr32_asm` -> `ChaCha20_ctr32`
   - `_crypto_ossl_sha1_block_asm` -> `sha1_block_data_order`
   - `_crypto_ossl_sha256_block_asm` -> `sha256_block_data_order`
   - `_crypto_ossl_poly1305_{init,blocks,emit}_asm` ->
     `poly1305_{init,blocks,emit}`
   - `_crypto_ossl_gmult_asm` -> `gcm_gmult_4bit`
   - `_crypto_ossl_ghash_asm` -> `gcm_ghash_4bit`
3. Every constant pool that lives inside `__text` (the `AES_Te`/`AES_Td`
   tables, the ChaCha20 `.Lsigma`/`.Lone` words and the armcap word, the
   SHA-1 `.LK_00_19`..`.LK_60_79` round-constant words (each label owns
   one word, so each gets its own region), the SHA-256 `K256` table plus
   its unlabeled terminator word, the GHASH `rem_4bit` halfword table,
   and the trailing CRYPTOGAMS signature strings) is wrapped in
   `.data_region jt32` / `.end_data_region` so the object carries
   LC_DATA_IN_CODE entries; `native/isa.py` decodes every non-excluded
   word of `__text` and the table words (condition field `0xF` and
   similar) are not decodable A32. The pool regions never cross label
   (atom) boundaries — ld64 asserts on regions that span atoms — hence
   the three separate ChaCha20 pool regions and the four separate SHA-1
   pool regions. Two upstream lines are split (no byte change):
   `sha1-armv4-large.S` combines label and word on one line
   (`.LK_00_19:.word 0x5a827999`) — split so the region wraps the word;
   the GHASH `rem_4bit_get`/`gcm_ghash_4bit` PC-relative
   `sub rX,pc,#<const>` addressing is untouched and layout-exact.
4. The signature string is realigned (`.align 2` inserted where
   upstream lacks it) and zero-padded to a 4-byte multiple so the region
   satisfies the audit's 4-byte containment contract (the C string ends
   at the first NUL either way): AES 50->52, ChaCha20 49->52, SHA-1
   76->76, SHA-256 81->84, Poly1305 59->60, GHASH 53->56.
5. Kept as-is, by upstream design: GNU `@` comments (the pinned IAS
   accepts them for ARM), log2 `.align` semantics (as in
   `research/dsp_a32.s`), the `__APPLE__` `adr`-based table addressing
   (selected by the apple-ios target), the `__ARM_ARCH__<7` byte
   load/store paths (ARMv6 selects them; `rev` exists only in the
   ARMv7+ branches and never enters the binary; `ldrd`/`strd` do not
   appear in the armv6-selected paths of these files — the ISA audit
   verifies every executed instruction), the `__clang__`
   `ldrhsb -> ldrbhs` mapping in the ChaCha20 file and the
   `ldrplb -> ldrbpl` mapping in the GHASH file, and the
   `.word 0xE12FFF1E`-era ARMv4 interworking returns under
   `__ARM_ARCH__>=5` guards (pop `{...,pc}`, ARM1176-safe).
6. The NEON code (`ChaCha20_neon`, `sha1/sha256_block_data_order_neon`,
   `sha1/sha256_block_data_order_armv8`, `gcm_{init,gmult,ghash}_neon`,
   `poly1305_{init,blocks,emit}_neon`, the `.Lzeros` pool of the
   Poly1305 file) is compiled out, not deleted: the vendored
   `arm_arch.h` defaults `__ARM_MAX_ARCH__` to `__ARM_ARCH__` = 6, so
   `#if __ARM_MAX_ARCH__>=7` sections and the `.comm OPENSSL_armcap_P`
   never assemble. No `.arch armv7-a`/`.fpu neon` survives; the ISA
   audit verifies this.
7. Poly1305 uses r9 (variable under the Apple ARMv6 ABI, callee-owned
   — legal; the Meter ABI check covers r4-r8/r10-r11 only). The Poly1305
   `poly1305_init` third argument (`funcs`) is unused on the armv6
   target; the project wrapper passes 0. `poly1305_emit` reads the
   16-byte `nonce`/`s` argument unconditionally — callers must pass a
   valid pointer (the wrapper API documents this).

## Entry points and C API

`research/cryptoasm.h` / `research/cryptoasm.c` wrap the stubs above:

- `crypto_ossl_aes_expand_key(ctx, key, key_bits)` — builds both
  schedules (`AES_set_encrypt_key` + `AES_set_enc2dec_key`);
- `crypto_ossl_aes_encrypt_block` / `crypto_ossl_aes_decrypt_block`;
- `crypto_ossl_chacha20_xor(buf, n, key, counter, nonce)` — RFC 8439
  shape; word assembly is done in C, the core runs in assembly; a
  partial final block is handled on a bounded 64-byte static scratch;
- `crypto_ossl_sha1_hash(data, len, out)` / `crypto_ossl_sha256_hash`
  — one-shot SHA over the assembly block functions; padding happens in
  the C wrapper (at most two padded blocks on a bounded 128-byte stack
  scratch), the message blocks run in assembly;
- `crypto_ossl_poly1305_{init,update,final}` — streaming MAC over the
  integer assembly; the wrapper owns the 16-byte partial-block buffer
  (60 bytes including buffer), feeds whole blocks with the implicit
  2^128 hibit (pad = 1) and the zero-padded tail with the appended 0x01
  and no hibit (pad = 0), per RFC 8439 2.5; `final(ctx, s, mac)` —
  `s` is read unconditionally (16 bytes);
- `crypto_ossl_gmult_asm(xi, htable)` / `crypto_ossl_ghash_asm(xi,
  htable, inp, len)` — raw assembly views; `crypto_ossl_ghash_over`
  runs the full GHASH(H, A, C) including the length block;
  `htable` comes from `cryptoarm_ghash_build_htable` (256 bytes,
  key-dependent but key-only);
- `crypto_ossl_selftest()` — the FIPS-197 C.1/C.2/C.3 and RFC 8439
  2.3.2/2.4.2 vectors as `crypto_selftest()`, driven through the
  assembly, plus since 1.2j-1: RFC 6234 SHA-1/SHA-256 digests,
  RFC 8439 2.5.2/A.3 Poly1305, McGrew-Viega Appendix B GHASH and GCM
  cases, SP 800-38A F.5 + RFC 3686 section 6 CTR vectors, each with
  the asm==C equality pinned (error codes 30..38 in
  `crypto_ossl_selftest_1_2j`).

The `crypto_ossl_aes_ctx` layout (enc schedule at 0, round count at 240,
dec schedule at 244, second round count at 484) is checked by
`crypto_ossl_selftest` (code 90) because the assembly reads "rounds" at
the fixed OpenSSL `AES_KEY` offset `[key+240]`.

Memory growth over the 1.2i-3 state (244 B portable AES ctx / 488 B
OpenSSL AES ctx / 64 B ChaCha20 block), all documented in the project
STATUS entry: Poly1305 wrapper context 60 B including 16 B buffer; SHA
wrappers 128 B stack padding scratch each; `cryptoarm_ctr_ctx` 792 B
(both AES schedules + counter state); `cryptoarm_gcm_ctx` 1008 B (both
AES schedules + 256 B Htable) — the GCM context intentionally keeps
both schedules so the official vectors run through the C and the
assembly AES in one diagnostic.

## Verification status (this tree)

- Official vectors: `crypto_ossl_selftest` returns 0 in Unicorn
  ARM1176, release -Os and debug -O0; it gates FIPS-197 C.1/C.2/C.3,
  RFC 8439 2.3.2/2.4.2/2.5.2/A.3, RFC 6234 SHA-1/SHA-256 digests,
  McGrew-Viega Appendix B GHASH cases 2/3/4/14 and GCM cases 1-5/13-16,
  SP 800-38A F.5 + RFC 3686 section 6 CTR — through the assembly paths
  where one exists, always with the portable C running beside it
  (error codes 30-38 of `crypto_ossl_selftest_1_2j`). The million-byte
  RFC 6234 SHA test stays host-only (`sha256_selftest_big`,
  `sha1_selftest`) so the guest diagnostic fits its budget.
- `native/tests_crypto.py`: 55 correctness/counter rows per profile
  (release and debug), asm row == C row pinned at every probe size,
  guest == host META checksums pinned at 4096 bytes (sha256 3790,
  sha1 2624, poly1305 2027, ghash 2544, ctr 522772, gcm 522524 from
  research/cryptoarm_bench.c). ISA audit clean (every executed
  instruction A32 ARMv6), ABI r4-r8/r10-r11 preserved (Meter), no
  Thumb-2/NEON survives.
- Unicorn code-hook counters (not cycles, not device time), release
  -Os: full 1.2j-1 vector set through `crypto_ossl_selftest`
  6 477 209 hooks. A whole-block GHASH call processes each complete
  prefix. The final partial blocks are padded separately for AAD and ciphertext.
- Cross-implementation equality: the assembly reproduces the portable C
  checksums on the shared LCG corpus byte for byte (AES-128 1813,
  AES-256 2488, ChaCha20 7415 @64 bytes from 1.2i-3, plus the 1.2j-1
  sha256/sha1/poly1305/ghash/ctr/gcm corpus checksums above).
- Static `__text` sizes of the ported assembly objects (release
  objects): sha1 1508 B, sha256 4244 B, poly1305 912 B, ghash 848 B
  (aes 5372 B, chacha 2056 B for comparison).

## Constant-time status (honest notes)

- **AES (T-tables) is NOT constant-time.** `AES_Te`/`AES_Td` are indexed
  by secret-dependent bytes (`ldr [r10,r7,lsl#2]`): classic
  cache-timing side channel, inherited from OpenSSL unchanged. This is
  the documented OpenSSL armv4 behaviour (see codec_catalog.md "CT
  notes"); for a constant-time ARMv6 AES the C alternative would be
  BearSSL `aes_ct` (bitsliced), deliberately much slower. The threat
  model here is a single-user device without untrusted local code
  sharing the L1/L2 — the trade-off is accepted and marked for the
  application scenario, not hidden. The GCM composition inherits this
  through its AES-CTR data plane.
- **ChaCha20 (scalar ARX) is constant-time** in the secret: only adds,
  xors, rotates and public constants; no data-dependent branches,
  indices or memory addressing (the byte `len` tail loop depends only on
  the public length).
- **SHA-1 / SHA-256 (armv4 cores) are constant-time in the secret** by
  construction of the algorithm: fixed rotation/add/xor schedule over
  the message, no data-dependent branches or table indexing. The only
  data-dependent control is the public message length (block count).
  Caveat: the 4-bit-table GHASH and T-table AES around them in a TLS
  stack remain the weak links, so "SHA is CT" does not make a TLS
  record layer CT.
- Poly1305 uses integer arithmetic on this target. Timing of multiplication,
  cache behaviour and the complete generated machine code have not been
  certified constant-time. Unicorn cannot establish this property.
- **GHASH (armv4, Shoup 4-bit table) is NOT constant-time**: the
  `Htbl[nlo]`/`Htbl[nhi]` loads are indexed by secret-dependent
  message-derived nibbles (Xi is ciphertext-derived, so the timing
  leaks a function of ciphertext AND H — the classic GCM weakness the
  upstream comments also describe). The `rem_4bit` table itself is
  public constant data. The Htable built by
  `cryptoarm_ghash_build_htable` is key-dependent but built once from
  key material only, before any message byte exists (no data
  dependency).

## Montgomery multiplication

The integer body of NetBSD armv4-mont.S (OpenSSL crypto/bn/asm/armv4-mont.pl,
Apache-2.0, SHA-256 b53e7e9a5fd861a18674834d6d07dfccf50952bae8fd721c3195a9d78bb1e322)
is exported as crypto_ossl_mont_asm. The converter discards the separate
SIMD body. The caller supplies word-aligned, little-endian arrays of n
32-bit words, reduced operands, odd modulus and negative inverse modulo
2^32. The internal routine needs 4n+4 temporary bytes beyond saved registers.
Use only bounded diagnostic inputs. No public BN layer, RSA implementation
or timing guarantee is implied. The device fixture checks (N−1)² for
N=2^64−1. Python checks the full output against x·y·R⁻¹ mod N at 2, 3,
8, 16, 32, 64 and 96 words and rejection at one word.

## Other upstream routines

- `keccak1600-armv4.S`, `armv4cpuid.S`: not in scope for 1.2j-1
  (SHA-3/Keccak has no consumer; the cpuid helper is useless without
  `__ARM_MAX_ARCH__>=7`).
