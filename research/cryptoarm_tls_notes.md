# ARMv6 crypto inventory vs modern TLS (1.2/1.3) — Stage 1.2j-1 notes

State after 1.2j-1: which primitives of TLS 1.2 / TLS 1.3 cipher suites
are covered on the iPhone1,2 (ARM1176JZF-S, ARMv6, no NEON, iOS 4.2.1)
by project code, which are missing, and what the honest constant-time
position is. All measurements elsewhere; this file is scope/coverage
only.

## Covered (assembly or C, vector-gated)

| Primitive | Implementation | TLS role | Vectors |
|---|---|---|---|
| AES-128/192/256 block | OpenSSL armv4 asm + portable C (1.2i-3) | record cipher core | FIPS-197 C.1-C.3 |
| AES-CTR | `cryptoarm_ctr.c` over both AES paths | record data plane of all AES-GCM suites; also the SP 800-38A general mode | SP 800-38A F.5, RFC 3686 §6 |
| GHASH | OpenSSL armv4 asm + C reference (`cryptoarm_ghash.c`) | GCM authentication | McGrew-Viega Appendix B |
| AES-128/256-GCM | `cryptoarm_gcm.c` (CTR + GHASH + tag, constant-time tag compare) | TLS 1.2 `TLS_ECDHE_*_AES_128/256_GCM_*`, TLS 1.3 `TLS_AES_128/256_GCM_*` | McGrew-Viega cases 1-5, 13-16 |
| ChaCha20 | OpenSSL armv4 asm + portable C (1.2i-3) | record cipher of the ChaCha suite | RFC 8439 2.3.2/2.4.2 |
| Poly1305 | OpenSSL armv4 asm + C reference (`cryptoarm_poly1305.c`) | authenticator of the ChaCha suite | RFC 8439 2.5.2 + A.3 |
| SHA-1 | OpenSSL armv4 asm + portable C (1.2h-1) | TLS ≤1.1 PRF/finished, certificate chain digests, RSA signature verify input | RFC 6234 8.5 |
| SHA-256 | OpenSSL armv4 asm + C reference (`cryptoarm_sha256.c`) | TLS 1.2 PRF (P_SHA256), all modern Finished/CCS handshake hashing, TLS 1.3 transcript hash (first half of HKDF) | RFC 6234 8.5 (incl. 1M-'a', host-only) |

## Missing for a full TLS stack (no consumer implemented in 1.2j-1)

1. **HMAC-SHA-256** — needed by TLS 1.2 PRF (`P_SHA256`), the record MAC
   for CBC suites, and the HKDF extract/expand building blocks of TLS
   1.3 (`HKDF-Extract` = HMAC-SHA-256, `HKDF-Expand` = HMAC iterated).
   The project has HMAC-SHA-1 (`hmac_sha1`, 1.2h-1) but NOT HMAC-SHA-256;
   `cryptoarm_sha256.c` deliberately provides the plain hash only.
   Implementing `hmac_sha256` on top of the existing sha256 is a small,
   self-contained follow-up (RFC 2104 structure + RFC 4231 vectors).
2. **HKDF** (RFC 5869) — TLS 1.3 key schedule; trivial layering over
   HMAC-SHA-256 once that exists (RFC 5869 Appendix A test vectors).
3. **Key exchange**: X25519, ECDHE (P-256/x25519), DHE, RSA-kex — none
   present. ARMv6 options: a portable x25519 (curve25519-donna-class,
   32-bit limbs) is plausible; P-256 would need a portable modular
   arithmetic layer. Nothing vector-gated exists yet.
4. **Authentication**: RSA (PKCS#1 v1.5 verify for certificate chains —
   would need a BN layer + SHA-1/SHA-256 verification
   composites), ECDSA P-256 (RFC 6979-class deterministic ECDSA still
   needs the curve layer), Ed25519. The isolated Montgomery multiplication probe
   has no key parser, exponentiation or certificate verification layer.
5. **Certificates/parsing**: X.509 parsing, chain validation, trust
   store — separate project entirely.
6. **CBC suites + padding/CCM**: TLS 1.2 CBC needs HMAC-SHA-256 + secure
   padding verify (constant-time); AES-CCM would be another composition
   over the existing primitives (SP 800-38C).

## Limits

These are diagnostic primitives with public test keys. Table-based AES
and GHASH use data-dependent addresses. The tag comparison accumulates
differences across the full tag. No timing or side-channel guarantee has
been established for the resulting binary. SHA-1 is for legacy test
compatibility only. Keep TLS certificate and hostname verification enabled
and use a maintained library for real traffic.
