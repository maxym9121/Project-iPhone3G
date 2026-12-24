"""Stage 1.2g allocator correctness gate: run from the repository root.

    python research/tests_research.py

Builds and runs the allocator benchmark and asserts every reported
implementation passed its canary-overlap correctness check, and that the
JSON/CSV collector produced matching, well-formed output. This is a
correctness test, not a performance assertion: it deliberately does not
compare ns_per_op between allocators, because PC timing says nothing about
the physical device.
"""
import json
import sys
import unittest
from pathlib import Path

import collect  # same directory, run with repo root as cwd
import collect_frag
import collect_lz4
import collect_stream
import collect_crypto

ROOT = Path(__file__).resolve().parent.parent
EXPECTED_ALLOCATORS = {"malloc", "arena", "pool", "tlsf"}
EXPECTED_SIZES = {16, 64, 256, 1024, 4096}


class AllocBenchCorrectness(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.payload = collect.main()

    def test_all_rows_correct(self):
        rows = self.payload["results"]
        self.assertTrue(rows, "no rows produced")
        for row in rows:
            self.assertTrue(row["correct"], f"canary mismatch: {row}")

    def test_covers_expected_matrix(self):
        rows = self.payload["results"]
        seen = {(r["allocator"], r["block_size"]) for r in rows}
        expected = {(a, s) for a in EXPECTED_ALLOCATORS for s in EXPECTED_SIZES}
        self.assertEqual(seen, expected)
        self.assertEqual(len(rows), len(expected))

    def test_tlsf_uses_same_operation_count(self):
        self.assertEqual({r["operations"] for r in self.payload["results"]}, {80000})

    def test_json_csv_outputs_match_row_count(self):
        out_dir = ROOT / "out" / "research"
        data = json.loads((out_dir / "alloc_bench.json").read_text())
        csv_lines = (out_dir / "alloc_bench.csv").read_text().strip().splitlines()
        self.assertEqual(len(data["results"]), len(csv_lines) - 1)  # minus header


class FragBenchCorrectness(unittest.TestCase):
    """Deterministic fragmentation study: identical streams, pinned numbers.

    The values below are pure algorithm outcomes (fixed LCG seeds, vendored
    TLSF, no timing), so they are stable across machines and act as a
    regression fixture. Host PC results only -- never device measurements.
    """

    @classmethod
    def setUpClass(cls):
        cls.first = collect_frag.main()
        cls.second = collect_frag.main()

    def test_deterministic_reruns_match(self):
        self.assertEqual(self.first["results"], self.second["results"])
        self.assertEqual(self.first["meta"], self.second["meta"])

    def test_covers_full_matrix_and_correctness(self):
        rows = self.first["results"]
        seen = {(r["allocator"], r["pattern"]) for r in rows}
        self.assertEqual(seen, {(a, p) for a in ("tlsf", "arena", "pool")
                                for p in ("mixed_random", "alternate_holes", "scatter")})
        for row in rows:
            self.assertTrue(row["correct"], f"canary mismatch: {row}")
            if row["allocator"] == "tlsf":
                self.assertTrue(row["tlsf_ok"], row)

    def test_pinned_tlsf_numbers(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        m = rows[("tlsf", "mixed_random")]
        self.assertEqual((m["live_blocks"], m["requested"], m["free_blocks"], m["internal_overhead"]),
                         (184, 46368, 23, 432))
        h = rows[("tlsf", "alternate_holes")]
        self.assertEqual((h["free_blocks"], h["largest_free"], h["refused"]), (64, 256, 0))
        s = rows[("tlsf", "scatter")]
        self.assertEqual((s["free_blocks"], s["largest_free"], s["free_bytes"]), (51, 712, 13416))

    def test_pinned_arena_pool_numbers(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        m = rows[("arena", "mixed_random")]
        self.assertEqual((m["refused"], m["internal_overhead"], m["free_bytes"]), (137, 52936, 0))
        h = rows[("arena", "alternate_holes")]
        self.assertEqual((h["live_blocks"], h["internal_overhead"]), (64, 16384))
        pm = rows[("pool", "mixed_random")]
        self.assertEqual((pm["refused"], pm["internal_overhead"]), (153, 55088))
        ph = rows[("pool", "alternate_holes")]
        self.assertEqual((ph["free_blocks"], ph["largest_free"]), (192, 256))
        ps = rows[("pool", "scatter")]
        self.assertEqual((ps["free_blocks"], ps["largest_free"]), (960, 64))

    def test_tlsf_holes_do_not_merge_and_scatter_coalesces(self):
        rows = {(r["allocator"], r["pattern"]): r for r in self.first["results"]}
        holes = rows[("tlsf", "alternate_holes")]
        self.assertLess(holes["largest_free"], 512)  # isolated by live neighbours
        scatter = rows[("tlsf", "scatter")]
        self.assertLess(scatter["free_blocks"], 192)  # adjacent holes coalesced


class LZ4Correctness(unittest.TestCase):
    """Round-trip gate plus pinned ratios for the deterministic corpus.

    Ratios (permille of the input size) depend only on the vendored LZ4
    algorithm and the fixed LCG corpus, so they are stable regression
    fixtures. ns/byte columns are PC timing and are never asserted.
    """

    @classmethod
    def setUpClass(cls):
        cls.payload = collect_lz4.main()

    def test_all_round_trips_correct(self):
        rows = self.payload["results"]
        self.assertTrue(rows)
        for row in rows:
            self.assertTrue(row["correct"], row)
            self.assertGreater(row["compressed_size"], 0)

    def test_pinned_ratios(self):
        rows = {(r["corpus"], r["size"], r["level"]): r for r in self.payload["results"]}
        pins = {
            ("text", 65536, 0): 335,
            ("random", 65536, 0): 1003,
            ("zeros", 65536, 0): 4,
            ("mixed", 65536, 0): 787,
            ("text", 4096, 0): 363,
            ("text", 65536, 1): 250,
            ("text", 65536, 4): 174,
            ("text", 65536, 8): 134,
        }
        for key, expected in pins.items():
            self.assertEqual(rows[key]["ratio_permille"], expected, key)

    def test_covers_matrix(self):
        rows = self.payload["results"]
        seen = {(r["corpus"], r["size"]) for r in rows if r["level"] == 0}
        self.assertEqual(seen, {(c, s) for c in ("text", "random", "zeros", "mixed")
                                for s in (16, 64, 256, 1024, 4096, 16384, 65536)})
        hc = [r for r in rows if r["level"]]
        self.assertEqual({r["level"] for r in hc}, {1, 4, 8})

    def test_state_sizes_reported(self):
        self.assertEqual(self.payload["meta"]["state_bytes"], "LZ4_stream_t=16416_LZ4_streamHC_t=262200")


class StreamCorrectness(unittest.TestCase):
    """Streaming-vs-wholeBuffer study: pinned peaks and ratio degradation.

    Peaks are sums of fixed buffer sizes, ratios depend on the deterministic
    corpus and the vendored LZ4, so both are stable fixtures. ns/byte is PC
    timing and never asserted.
    """

    @classmethod
    def setUpClass(cls):
        cls.payload = collect_stream.main()

    def test_all_gates_ok(self):
        self.assertEqual({r["ok"] for r in self.payload["results"]}, {True})

    def test_pinned_peaks_and_ratios(self):
        rows = {(r["workload"], r["mode"]): r for r in self.payload["results"]}
        self.assertEqual(rows[("crc32", "whole")]["peak_bytes"], 2097152)
        self.assertEqual(rows[("lz4", "whole")]["peak_bytes"], 3149856)
        self.assertEqual(rows[("lz4", "whole")]["ratio_permille"], 191)
        chunk_peaks = {r["mode"]: r["peak_bytes"] for r in self.payload["results"]
                       if r["workload"] == "lz4" and r["mode"] != "whole"}
        self.assertEqual(chunk_peaks, {"chunk64": 65744, "chunk256": 17169,
                                       "chunk4096": 13344, "chunk65536": 196945})

    def test_chunked_lz4_ratio_degrades_and_peaks_shrink(self):
        rows = {(r["workload"], r["mode"]): r for r in self.payload["results"]}
        ratios = [rows[("lz4", f"chunk{c}")]["ratio_permille"] for c in (64, 256, 4096, 65536)]
        self.assertEqual(ratios, sorted(ratios, reverse=True), "ratio must improve with chunk size")
        self.assertGreater(ratios[0], 3 * rows[("lz4", "whole")]["ratio_permille"])
        self.assertGreater(rows[("lz4", "whole")]["peak_bytes"],
                           100 * rows[("lz4", "chunk4096")]["peak_bytes"])
        crc_peaks = {r["mode"]: r["peak_bytes"] for r in self.payload["results"]
                     if r["workload"] == "crc32"}
        self.assertEqual(crc_peaks, {"whole": 2097152, "chunk64": 64, "chunk256": 256,
                                     "chunk4096": 4096, "chunk65536": 65536})

    def test_crc_rows_have_no_compression_fields(self):
        for r in self.payload["results"]:
            if r["workload"] == "crc32":
                self.assertEqual((r["compressed_total"], r["ratio_permille"]), (0, 0))


class CryptoCorrectness(unittest.TestCase):
    """Host crypto benchmark: official vectors and pinned guest references.

    Vectors are transcribed in research/crypto_vectors.h from FIPS-197
    appendix C and RFC 8439; the binary gates them via crypto_selftest()
    before any timing, and the META hex lines pin the transcription here.
    ns/byte is PC timing and never asserted. The guest_ref_* checksums pin
    the shared corpus bytes the guest CryptoTest must reproduce.
    """

    @classmethod
    def setUpClass(cls):
        cls.payload = collect_crypto.main()

    def test_all_gates_ok(self):
        self.assertEqual({r["ok"] for r in self.payload["results"]}, {True})

    def test_official_vectors_in_meta(self):
        meta = self.payload["meta"]
        self.assertEqual(meta["fips197_c128"], "69c4e0d86a7b0430d8cdb78070b4c55a")
        self.assertEqual(meta["fips197_c192"], "dda97ca4864cdfe06eaf70a0ec0d7191")
        self.assertEqual(meta["fips197_c256"], "8ea2b7ca516745bfeafc49904b496089")
        self.assertEqual(meta["rfc8439_cipher"],
                         "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0b"
                         "f91b65c5524733ab8f593dabcd62b3571639d624e65152ab8f530c359f0861d8"
                         "07ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab7793736"
                         "5af90bbf74a35be6b40b8eedf2785e42874d")

    def test_workload_matrix_and_peaks(self):
        rows = {(r["workload"], r["mode"]): r for r in self.payload["results"]}
        self.assertEqual(set(rows), {("aes128ecb", "encrypt"), ("aes128ecb", "decrypt"),
                                     ("aes192ecb", "encrypt"), ("aes192ecb", "decrypt"),
                                     ("aes256ecb", "encrypt"), ("aes256ecb", "decrypt"),
                                     ("chacha20", "xor")})
        aes_peak = 3 * 65536 + 244  # corpus + output + reference ciphertext + schedule
        for key in (("aes128ecb", "encrypt"), ("aes128ecb", "decrypt"),
                    ("aes192ecb", "encrypt"), ("aes192ecb", "decrypt"),
                    ("aes256ecb", "encrypt"), ("aes256ecb", "decrypt")):
            self.assertEqual(rows[key]["peak_bytes"], aes_peak)
        self.assertEqual(rows[("chacha20", "xor")]["peak_bytes"], 2 * 65536 + 64)

    def test_guest_reference_checksums(self):
        meta = self.payload["meta"]
        self.assertEqual(int(meta["guest_ref_aes128_checksum"]), 1813)
        self.assertEqual(int(meta["guest_ref_aes256_checksum"]), 2488)
        self.assertEqual(int(meta["guest_ref_chacha64_checksum"]), 7415)
        self.assertEqual(int(meta["guest_ref_plain_checksum"]), 94003)


class DmgPipelineCorrectness(unittest.TestCase):
    """Stage 1.2h-1: SHA-1/HMAC vectors, encrcdsa round-trip, UDIF/HFSX
    verification on a synthetic fixture. The real 8C148 image is only
    asserted when the local IPSW extract and key exist; CI machines
    without them still run every other gate."""

    @classmethod
    def setUpClass(cls):
        import collect_dmg
        cls.payload = collect_dmg.main()
        cls.real = cls.payload.get("decrypt")

    def test_selftest_meta_present(self):
        self.assertIn("selftest", self.payload["selftest"])

    def test_fixture_volume_sha1_verified(self):
        fx = self.payload["fixture"]
        self.assertEqual(fx["inspect"]["volume_sha1"], fx["fixture"]["volume_sha1"])
        self.assertTrue(fx["inspect"]["alternate_vh_fields_match"])

    def test_fixture_deterministic(self):
        import dmg_fixture
        fx = self.payload["fixture"]
        facts = dmg_fixture.build_udif_fixture(Path(fx["fixture"]["file"]))
        self.assertEqual(facts["volume_sha1"], fx["fixture"]["volume_sha1"])

    def test_fixture_chunk_coverage(self):
        fx = self.payload["fixture"]
        self.assertEqual(fx["inspect"]["hfsx_partition"]["chunk_types"]
                         ["0x80000005"], 2)

    def test_real_image_when_available(self):
        if self.real is None:
            self.skipTest("local IPSW extract or key not present")
        self.assertEqual(int(self.real["out_bytes"]), 301627252)
        self.assertEqual(int(self.real["datasize"]), 301627252)
        self.assertEqual(int(self.real["dataoffset"]), 122880)
        self.assertEqual(int(self.real["blocksize"]), 4096)
        self.assertEqual(int(self.real["keybits"]), 128)


class AppleBaselineCorrectness(unittest.TestCase):
    """Stage 1.2h-2: static census of Apple's own libc subset in dyld
    and the ARMv6 media/VFP census over the original binaries. Runs the
    full scan only when the extracted 8C148 tree is present locally;
    the pinned numbers are deterministic capstone outcomes."""

    @classmethod
    def setUpClass(cls):
        cls.dyld = Path(".local/root/usr/lib/dyld")
        cls.audit = Path("out/research/dsp_audit.json")
        if not cls.dyld.is_file():
            raise unittest.SkipTest("extracted 8C148 tree not present")
        import apple_baseline
        cls.impl = apple_baseline.analyze_dyld(cls.dyld,
                                               Path("out/research"))[1]
        if not cls.audit.is_file():
            import dsp_audit
            dsp_audit.main()
        cls.dsp = json.loads(cls.audit.read_text())

    def test_dyld_functions_pinned(self):
        impl = self.impl
        self.assertEqual(impl["_memcpy"]["bytes"], 812)
        self.assertEqual(impl["_memmove"]["bytes"], 812)
        self.assertEqual(impl["_memcpy"]["address"], impl["_memmove"]["address"])
        self.assertEqual(impl["_memset"]["instructions"], 6)
        self.assertEqual(impl["_strlen"]["instructions"], 26)
        self.assertEqual(impl["_strcmp"]["instructions"], 7)
        self.assertEqual(impl["_memmove"]["armv6_media"], {"pld": 4})
        self.assertEqual(impl["_malloc"]["bytes"], 164)
        self.assertEqual(impl["_free"]["bytes"], 88)

    def test_dsp_audit_pinned(self):
        dsp = self.dsp
        self.assertGreaterEqual(dsp["images"], 340)
        by_img = {r["image"]: r for r in dsp["results"]}
        webcore = next(r for n, r in by_img.items() if n.endswith("WebCore"))
        self.assertEqual(webcore["media_total"], 6310)
        for media in ("usada8", "smlad", "pkhbt", "ssat", "sel", "rev16"):
            self.assertIn(media, webcore["media"])
        textin = next(r for n, r in by_img.items() if n.endswith("TextInput"))
        self.assertEqual(textin["media_total"], 13929)
        accel = next(r for n, r in by_img.items()
                     if n.endswith("Accelerate.framework/Accelerate"))
        self.assertEqual(accel["text_words"], 0)  # umbrella stub
        vdsp = next(r for n, r in by_img.items() if n.endswith("libvDSP.dylib"))
        self.assertEqual(vdsp["media_total"], 358)
        self.assertFalse(any("ImageIO.framework/ImageIO" in n
                             for n in by_img))
        self.assertFalse(any("QuartzCore.framework/QuartzCore" in n
                             for n in by_img))


class AppleUnicornComparison(unittest.TestCase):
    """Stage 1.2h-3: Apple's dyld memcpy/memset/strlen/strcmp against the
    project's implementations on identical inputs, same Unicorn ARM1176
    hook counting for both sides. Requires the extracted tree and the
    suite artifacts; skips otherwise."""

    @classmethod
    def setUpClass(cls):
        cls.dyld = Path(".local/root/usr/lib/dyld")
        cls.ours = Path("out/platform/release/diagnostics/"
                        "MemoryStringTest/MemoryStringTest")
        if not cls.dyld.is_file() or not cls.ours.is_file():
            raise unittest.SkipTest("extracted tree or suite artifacts missing")
        import collect_apple_unicorn as c
        apple = c.AppleSide(cls.dyld)
        ours = c.OurSide(cls.ours)
        cls.rows = []
        for size in (64, 256, 1024):
            cls.rows.extend(c.measure(apple, ours, size))

    def test_copy_hooks_pinned(self):
        by = {(r["operation"], r["size"], r["implementation"]): r["code_hooks"]
              for r in self.rows}
        self.assertEqual(by[("copy", 64, "apple")], 32)
        self.assertEqual(by[("copy", 256, "apple")], 56)
        self.assertEqual(by[("copy", 1024, "apple")], 152)
        # cross-check with the pinned 1.2g-5 counters (same methodology)
        self.assertEqual(by[("copy", 256, "ours_c")], 1028)
        self.assertEqual(by[("copy", 256, "ours_a32")], 102)

    def test_apple_faster_than_ours_everywhere(self):
        by = {(r["operation"], r["size"], r["implementation"]): r["code_hooks"]
              for r in self.rows}
        for size in (64, 256, 1024):
            apple = by[("copy", size, "apple")]
            self.assertLess(apple, by[("copy", size, "ours_c")])
            self.assertLess(apple, by[("copy", size, "ours_a32")])


class AppleCacheCompleteness(unittest.TestCase):
    """Stage 1.2h verification: full inventory of every entry of the
    truncated dyld_v1 cache plus the exhaustive Mach-O sweep of the
    extracted tree (rootfs and, when present in .local/work, the
    decrypted ramdisk volumes). Pinned numbers are deterministic
    header outcomes; skips without the extracted .local tree."""

    @classmethod
    def setUpClass(cls):
        cls.cache_json = Path("out/research/verify/cache_full_audit.json")
        cls.macho_json = Path("out/research/verify/macho_inventory.json")
        if not Path(".local/dyld_shared_cache_armv6").is_file() \
                or not Path(".local/root").is_dir():
            raise unittest.SkipTest("extracted 8C148 tree not present")
        if not cls.cache_json.is_file() or not cls.macho_json.is_file():
            import apple_cache_audit
            assert apple_cache_audit.main() == 0
        cls.cache = json.loads(cls.cache_json.read_text())
        cls.tree = json.loads(cls.macho_json.read_text())

    def test_cache_table_360_entries_124_valid_all_truncated(self):
        s = self.cache["summary"]
        self.assertEqual(s["entries_total"], 360)
        self.assertEqual(s["valid_images"], 124)
        self.assertEqual(s["valid_truncated"], 124)
        self.assertEqual(s["valid_complete"], 0)
        self.assertEqual(s["valid_with_parse_error"], 0)
        self.assertEqual(s["cputypes"], [12])
        self.assertEqual(s["filetypes"], [6])

    def test_stale_entries_decompose_exactly(self):
        s = self.cache["summary"]
        # 360 = 124 valid + 199 entries whose pathFileOffset does not
        # resolve to a '/'-path + 37 pathful entries without a Mach-O
        # header at their mapped offset (the dsp_audit parse errors).
        self.assertEqual(s["stale_no_path"], 199)
        self.assertEqual(s["stale_bad_magic"], 37)
        self.assertEqual(s["stale_unmapped"], 0)
        self.assertEqual(s["valid_images"] + s["stale_no_path"]
                         + s["stale_bad_magic"], 360)

    def test_framework_binaries_absent_from_tree(self):
        t = self.tree
        self.assertEqual(set(t["frameworks_absent_from_tree"]),
                         {"CoreFoundation", "Foundation", "UIKit",
                          "CoreGraphics", "libSystem.B"})
        self.assertTrue(all(t["frameworks_absent_from_tree"].values()))
        self.assertEqual(
            t["framework_probes"]["CoreFoundation"]["any_path_matches"], [])
        # the only path containing "UIKit" is a support daemon, not the
        # framework binary
        for path in t["framework_probes"]["UIKit"]["any_path_matches"]:
            self.assertIn("/Support/", path)

    def test_ramdisks_contain_no_framework_binaries(self):
        t = self.tree
        rd = [r for r in t["results"] if r["source"] != "rootfs_tree"]
        self.assertEqual(len(rd), 4)
        for r in rd:
            self.assertTrue(r["path"].startswith(
                "/System/Library/Extensions/"), r["path"])
            self.assertEqual(r["cputype_name"], "arm")

    def test_rootfs_tree_macho_census(self):
        t = self.tree
        self.assertEqual(t["rootfs_macho_files"], 227)
        self.assertEqual(t["macho_files"], 231)
        self.assertEqual(t["kind_counts"]["fat"], 0)
        self.assertEqual(t["filetypes"], [1, 2, 6, 7, 8])


class AppleLibcSymbolBasis(unittest.TestCase):
    """Stage 1.2h verification: complete LC_SYMTAB basis of the dyld
    static libc subset. Deterministic capstone outcomes recomputed from
    the dyld image on every run (twice, as a determinism gate); skips
    without the extracted tree."""

    @classmethod
    def setUpClass(cls):
        cls.dyld = Path(".local/root/usr/lib/dyld")
        if not cls.dyld.is_file():
            raise unittest.SkipTest("extracted 8C148 tree not present")
        import apple_libc_symbols
        cls.first = apple_libc_symbols.build(cls.dyld)
        cls.second = apple_libc_symbols.build(cls.dyld)
        cls.by_name = {}
        for rec in cls.first["symbols"]:
            for name in rec["names"]:
                cls.by_name[name] = rec

    def test_deterministic_rebuild(self):
        a, b = self.first, self.second
        a.pop("generated_at"), b.pop("generated_at")
        self.assertEqual(a, b)

    def test_basis_totals_pinned(self):
        s = self.first["summary"]
        self.assertEqual(s["symtab_symbols"], 1107)
        self.assertEqual(s["code_symbol_values"], 842)
        self.assertEqual(s["code_symbol_names"], 861)
        self.assertEqual(s["alias_names"], 19)
        self.assertEqual(s["text_bytes"], 147160)
        self.assertEqual(s["instructions"], 32219)
        self.assertEqual(s["undecoded_words"], 4652)
        self.assertEqual(s["pld_total"], 4)
        self.assertEqual(s["ldm_total"], 1763)
        self.assertEqual(s["stm_total"], 2613)
        self.assertEqual(s["media_total"], 67)
        self.assertEqual(s["vfp_total"], 91)
        self.assertEqual(s["measured_in_1_2h"], 9)
        self.assertEqual(s["candidates"], 833)

    def test_measured_functions_match_1_2h(self):
        by = self.by_name
        self.assertEqual((by["_memcpy"]["bytes"], by["_memcpy"]["pld"],
                          by["_memcpy"]["ldm_total"], by["_memcpy"]["stm_total"]),
                         (812, 4, 10, 10))
        self.assertEqual(by["_memcpy"]["names"], ["_memcpy", "_memmove"])
        self.assertEqual((by["_memset"]["bytes"], by["_memset"]["instructions"]),
                         (24, 6))
        self.assertEqual((by["_strlen"]["bytes"], by["_strlen"]["instructions"]),
                         (104, 26))
        self.assertEqual((by["_strcmp"]["bytes"], by["_strcmp"]["instructions"]),
                         (28, 7))
        self.assertEqual((by["_malloc"]["bytes"], by["_free"]["bytes"]),
                         (164, 88))

    def test_division_helpers_present_and_pinned(self):
        by = self.by_name
        self.assertEqual(by["___udivsi3"]["names"],
                         ["___aeabi_uidiv", "___udivsi3"])
        self.assertEqual((by["___udivsi3"]["bytes"],
                          by["___udivsi3"]["instructions"]), (496, 124))
        self.assertEqual(by["___divsi3"]["names"],
                         ["___aeabi_idiv", "___divsi3"])
        self.assertEqual((by["___divsi3"]["bytes"],
                          by["___divsi3"]["instructions"]), (544, 136))
        self.assertEqual((by["___umodsi3"]["bytes"],
                          by["___umodsi3"]["instructions"]), (328, 82))
        self.assertEqual((by["___modsi3"]["bytes"],
                          by["___modsi3"]["instructions"]), (352, 88))
        self.assertEqual((by["___divdi3"]["bytes"],
                          by["___divdi3"]["instructions"],
                          by["___divdi3"]["media_total"]), (1504, 376, 8))

    def test_string_candidates_pinned(self):
        by = self.by_name
        self.assertEqual((by["_strncpy"]["bytes"],
                          by["_strncpy"]["instructions"]), (46, 10))
        self.assertEqual((by["_strcpy"]["bytes"],
                          by["_strcpy"]["instructions"]), (20, 5))
        self.assertEqual(by["___bzero"]["names"], ["___bzero", "_bzero"])
        self.assertEqual((by["___bzero"]["bytes"],
                          by["___bzero"]["instructions"],
                          by["___bzero"]["stm_total"]), (248, 62, 7))
        # dyld's libc subset has no memcmp/memchr (nothing imports them)
        self.assertNotIn("_memcmp", by)
        self.assertNotIn("_memchr", by)

    def test_pld_only_in_memcpy(self):
        users = [rec["primary"] for rec in self.first["symbols"]
                 if rec["pld"]]
        self.assertEqual(users, ["_memcpy"])


class CryptoOsslAsmGuestNumbers(unittest.TestCase):
    """Stage 1.2i-3: the OpenSSL armv4 assembly paths metered on ARM1176
    (Unicorn code hooks, release -Os; not iPhone time). Pins the first
    measured numbers of the new paths so any later toolchain, wrapper or
    vendored-file change that shifts the instruction count shows up as a
    test failure, and asserts the expected direction against the portable
    C probes measured by native/tests_crypto.py in the same binary."""

    @classmethod
    def setUpClass(cls):
        sys_path = str(ROOT / "native")
        if sys_path not in sys.path:
            sys.path.insert(0, sys_path)
        from guest_metrics import Meter
        from legacy import Workspace
        from pathlib import Path as P
        w = Workspace(P("diagnostics/projects.json"), "release",
                      out="out/exp/j1_crypto/pins")
        cls.meter = Meter(w.build("CryptoTest"))
        cls.bounds = [(va, va + size, bool(prot & 2))
                      for (va, size), (_, _, _, prot) in zip(cls.meter.img.vm, cls.meter.img.segs)
                      if prot]
        # the roundtrip probes checksum the shared LCG corpus: fill it once
        cls.meter.call("__crypto_prepare", (), cls.bounds)

    def probe_hooks(self, name, args=()):
        self.meter.call(name, args, self.bounds)
        return self.meter.metrics()["code_hooks"]

    def test_official_vectors_pass_and_pinned(self):
        # 21,587 covered AES and ChaCha alone. The 1.2j selftest also runs
        # SHA, Poly1305, GHASH, CTR and GCM (including portable references).
        result, _ = self.meter.call("__crypto_ossl_selftest", (), self.bounds,
                                    max_instructions=8_000_000)
        self.assertEqual(result, 0)
        self.assertEqual(self.meter.metrics()["code_hooks"], 6_477_209)

    def test_aes_block_numbers_pinned_and_faster_than_c(self):
        self.assertEqual(self.meter.call("__crypto_ossl_aes128_roundtrip", (), self.bounds)[0], 1813)
        self.assertEqual(self.probe_hooks("__crypto_ossl_aes128_roundtrip"), 2876)
        self.assertEqual(self.meter.call("__crypto_ossl_aes256_roundtrip", (), self.bounds)[0], 2488)
        self.assertEqual(self.probe_hooks("__crypto_ossl_aes256_roundtrip"), 3896)
        c128 = self.probe_hooks("__crypto_aes128_roundtrip")
        c256 = self.probe_hooks("__crypto_aes256_roundtrip")
        self.assertEqual((c128, c256), (14167, 19222))
        self.assertLess(2876, c128 // 2, "asm AES-128 must stay well under half the C hooks")
        self.assertLess(3896, c256 // 2, "asm AES-256 must stay well under half the C hooks")

    def test_chacha_numbers_pinned(self):
        for n, hooks_asm in ((64, 3569), (256, 13127), (1024, 51359), (4096, 204287)):
            got = self.meter.call("__crypto_ossl_chacha_roundtrip", (n,), self.bounds)[0]
            self.assertTrue(got, f"ossl chacha roundtrip {n} failed")
            self.assertEqual(self.probe_hooks("__crypto_ossl_chacha_roundtrip", (n,)), hooks_asm)
        # same keystream as the portable C path, byte for byte
        for n in (64, 4096):
            c = self.meter.call("__crypto_chacha_roundtrip", (n,), self.bounds)[0]
            a = self.meter.call("__crypto_ossl_chacha_roundtrip", (n,), self.bounds)[0]
            self.assertEqual(c, a, f"chacha{n}: asm stream must equal the C stream")


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    unittest.main()
