"""Crypto guest counters on ARM1176: official vectors plus metered probes
through two implementations — the portable C in research/crypto.c and the
ported OpenSSL armv4 assembly in research/vendor/openssl-arm/ (Stages
1.2i-3 and 1.2j-1). Every gate runs against both paths and pins
cross-implementation equality: the assembly must reproduce the portable C
stream byte for byte, which in turn is pinned to the host references."""
import argparse
import sys
import unittest
from pathlib import Path

from guest_metrics import Meter
from image32 import need
from legacy import Workspace

NS = (64, 256, 1024, 4096)
METRICS = ("code_hooks", "predicate_passed", "data_reads", "data_read_bytes",
           "data_writes", "data_written_bytes")
# crypto_checksum values over the shared deterministic LCG corpus (seed
# 0x53EED123, first 4096 bytes identical between the guest diagnostic and the
# host benchmark). Host references: out/research/crypto.json META guest_ref_*
# lines (research/crypto_bench.c) and the META lines printed by
# research/cryptoarm_bench.c (Stage 1.2j-1) from the implementations that
# pass the official FIPS-197, RFC 8439, RFC 6234, SP 800-38A, RFC 3686 and
# McGrew-Viega vectors in their selftests.
AES128_CT_CHECKSUM = 1813
AES256_CT_CHECKSUM = 2488
CHACHA64_CHECKSUM = 7415
SHA256_CT_CHECKSUM = 3790
SHA1_CT_CHECKSUM = 2624
POLY1305_TAG_CHECKSUM = 2027
GHASH_CT_CHECKSUM = 2544
CTR_CT_CHECKSUM = 522772
GCM_CT_CHECKSUM = 522524


class CryptoCalls:
    def __init__(self, config):
        w = Workspace(Path("diagnostics/projects_j1_crypto.json"), config,
                      out="out/exp/j1_crypto/guest/" + config)
        self.meter = Meter(w.build("CryptoTest"))
        self.cpu = self.meter.cpu
        segs = [(va, va + size, bool(prot & 2))
                for (va, size), (_, _, _, prot) in zip(self.meter.img.vm, self.meter.img.segs)
                if prot]
        self.bounds = [(lo, hi, wr) for lo, hi, wr in segs]

    def __call__(self, name, args=(), max_instructions=2_000_000):
        return self.meter.call(name, args, self.bounds,
                               max_instructions=max_instructions)

    def row(self, operation, impl, elements, result):
        return dict(operation=operation, impl=impl, elements=elements,
                    result=result, **{k: self.meter.metrics()[k] for k in METRICS})

    def rows(self):
        """Correctness gates plus one counter row per measured call, for the
        portable C and the OpenSSL armv4 assembly paths alike."""
        need(self("__crypto_prepare")[0] == 4096, "prepare")
        need(self.meter.metrics()["data_written_bytes"] >= 2 * 4096,
             "buffer and backup must both be written")
        rows = []
        need(self("__crypto_selftest")[0] == 0, "official vectors (portable C)")
        rows.append(self.row("official_vectors", "c_portable", 0, 0))
        need(self("__crypto_ossl_selftest", (), 200_000_000)[0] == 0,
             "official vectors (openssl armv4 asm, incl. 1.2j-1 families)")
        rows.append(self.row("official_vectors", "openssl_armv4_asm", 0, 0))
        need(self("__cryptoarm_sha256_selftest")[0] == 0,
             "sha256 reference vectors (RFC 6234)")
        rows.append(self.row("sha256_vectors", "c_portable", 0, 0))
        a128 = self("__crypto_aes128_roundtrip")[0]
        need(a128 == AES128_CT_CHECKSUM, f"aes128 checksum {a128}")
        rows.append(self.row("aes128_block", "c_portable", 16, a128))
        a128o = self("__crypto_ossl_aes128_roundtrip")[0]
        need(a128o == AES128_CT_CHECKSUM, f"aes128 asm checksum {a128o}")
        rows.append(self.row("aes128_block", "openssl_armv4_asm", 16, a128o))
        a256 = self("__crypto_aes256_roundtrip")[0]
        need(a256 == AES256_CT_CHECKSUM, f"aes256 checksum {a256}")
        rows.append(self.row("aes256_block", "c_portable", 16, a256))
        a256o = self("__crypto_ossl_aes256_roundtrip")[0]
        need(a256o == AES256_CT_CHECKSUM, f"aes256 asm checksum {a256o}")
        rows.append(self.row("aes256_block", "openssl_armv4_asm", 16, a256o))
        for n in NS:
            got = self("__crypto_chacha_roundtrip", (n,))[0]
            need(got != 0, f"chacha roundtrip {n} failed")
            if n == 64:
                need(got == CHACHA64_CHECKSUM, f"chacha64 checksum {got}")
            rows.append(self.row(f"chacha20_xor{n}", "c_portable", n, got))
            asmo = self("__crypto_ossl_chacha_roundtrip", (n,))[0]
            need(asmo == got, f"chacha{n} asm stream must equal the C stream")
            rows.append(self.row(f"chacha20_xor{n}", "openssl_armv4_asm", n, asmo))
        # Stage 1.2j-1 families: one C probe and one asm probe per family
        # over the same prepared buffer; equal results at each size pin the
        # byte-for-byte asm == C equality from outside, and the 4096 rows
        # pin guest == host META checksums. The cheap families sweep all
        # sizes; the C-reference GHASH is measured at 64 and 4096 only
        # (raised caps: the portable reference multiply is deliberately
        # unsophisticated).
        probes = (
            ("sha256_hash", "__cryptoarm_sha256_c_roundtrip",
             "__cryptoarm_sha256_asm_roundtrip", SHA256_CT_CHECKSUM,
             NS, 8_000_000),
            ("sha1_hash", "__cryptoarm_sha1_c_roundtrip",
             "__cryptoarm_sha1_asm_roundtrip", SHA1_CT_CHECKSUM,
             NS, 8_000_000),
            ("poly1305_mac", "__cryptoarm_poly1305_c_roundtrip",
             "__cryptoarm_poly1305_asm_roundtrip", POLY1305_TAG_CHECKSUM,
             NS, 8_000_000),
            ("ghash", "__cryptoarm_ghash_c_roundtrip",
             "__cryptoarm_ghash_asm_roundtrip", GHASH_CT_CHECKSUM,
             (64, 4096), 32_000_000),
            ("aes128_ctr", "__cryptoarm_ctr_c_roundtrip",
             "__cryptoarm_ctr_asm_roundtrip", CTR_CT_CHECKSUM,
             NS, 16_000_000),
            ("aes128_gcm", "__cryptoarm_gcm_c_roundtrip",
             "__cryptoarm_gcm_asm_roundtrip", GCM_CT_CHECKSUM,
             (64, 4096), 64_000_000),
        )
        for op, cfn, afn, pinned, sizes, cap in probes:
            for n in sizes:
                cgot = self(cfn, (n,), cap)[0]
                agot = self(afn, (n,), cap)[0]
                need(cgot != 0, f"{op} C roundtrip {n} failed")
                need(agot == cgot, f"{op} asm must equal C at {n}: {agot} != {cgot}")
                if n == 4096 and pinned is not None:
                    need(cgot == pinned, f"{op} guest must equal host: {cgot}")
                rows.append(self.row(f"{op}{n}", "c_portable", n, cgot))
                rows.append(self.row(f"{op}{n}", "openssl_armv4_asm", n, agot))
        return rows


class Crypto(unittest.TestCase):
    def test_guest_vectors_and_roundtrips(self):
        for config in ("release", "debug"):
            with self.subTest(config=config):
                calls = CryptoCalls(config)
                rows = calls.rows()
                need(len(rows) == 41, "row set")
                need(all(r[k] > 0 for r in rows for k in r if k.endswith("_code_hooks")),
                     "counters")

    def test_counter_matrix(self):
        calls = CryptoCalls("release")
        rows = calls.rows()
        need(all(r["code_hooks"] > 0 for r in rows), "counters")
        # Stream-shaped families amortize per byte: the hook rate must fall
        # as n grows — for both implementations. The cheap families sweep
        # four sizes; the C-reference GHASH families (gcm/ghash) carry two.
        for impl in ("c_portable", "openssl_armv4_asm"):
            for family, expect in (("chacha20_xor", len(NS)),
                                   ("sha256_hash", len(NS)),
                                   ("sha1_hash", len(NS)),
                                   ("poly1305_mac", len(NS)),
                                   ("aes128_ctr", len(NS)),
                                   ("aes128_gcm", 2), ("ghash", 2)):
                rates = [r["code_hooks"] / r["elements"] for r in rows
                         if r["operation"].startswith(family)
                         and r["impl"] == impl]
                need(len(rates) == expect, f"{family}/{impl} row set")
                need(rates == sorted(rates, reverse=True),
                     f"{family} hook rate must amortize ({impl})")


def report():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
    from report import write_report
    calls = CryptoCalls("release")
    rows = calls.rows()
    write_report("crypto_guest", dict(platform="unicorn_arm1176_not_iphone",
                                      profile="release_-Os",
                                      metric="guest_instruction_hooks_and_memory_hooks_not_cycles"), rows)
    print(f"crypto_guest: {len(rows)} rows written to out/research")
    print("code hooks, portable C -> openssl armv4 asm (same probes, release -Os):")
    c = {r["operation"]: r["code_hooks"] for r in rows if r["impl"] == "c_portable"}
    a = {r["operation"]: r["code_hooks"] for r in rows if r["impl"] == "openssl_armv4_asm"}
    for op in ("official_vectors", "sha256_vectors", "aes128_block", "aes256_block",
               "chacha20_xor64", "chacha20_xor4096",
               "sha256_hash4096", "sha1_hash4096", "poly1305_mac4096",
               "ghash4096", "aes128_ctr_c4096", "aes128_ctr_asm4096",
               "aes128_gcm_c4096", "aes128_gcm_asm4096"):
        print(f"  {op:18s} {c[op]:>9d} -> {a[op]:>9d}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    if not unittest.main(argv=[sys.argv[0]], exit=False).result.wasSuccessful(): raise SystemExit(1)
    if args.report: report()
