# Stage 1.2j-3 — JPEG decoding: progress (subagent file, jpeg_* zone)

Last updated: 2026-12-23 21:10 local. Head 718c671, no commits from me.
All long runs are logged to out/exp/j3_jpeg/*.log.

## Brief status

1. Source selection + provenance — DONE.
   - IJG libjpeg 9f (jpegsrc.v9f.tar.gz, ijg.org),
     SHA-256 04705c110cb2469caa79fb71fba3d7bf834914706e9641a4589485c1f832565b,
     IJG license (verbatim LICENSE + full IJG-README in research/vendor/jpeg/).
   - 50 files vendored UNCHANGED; byte-identity vs tarball verified;
     per-file SHA-256 in research/vendor/jpeg/README.md.
   - Comparison 6b vs 9f + why not turbo/stb — in README.md.
   - Download record: .local/vendor_survey/ijg-jpeg/SOURCES.md (+listing.html,
     both archives, extract/ dirs).
2. Guest adaptation — DONE.
   - Shims: research/jpeg_fscompat/{jconfig,stddef,stdio,string,stdlib}.h,
     research/jpeg_mempool.c (arena 256KiB + watermark, NO_GETENV via jconfig),
     research/jpeg_colorout.c (own color deconverter: RGB565/RGB888/RGBA8888/
     GRAY; replaces jdcolor at manifest level), research/jpeg_srcmem.c,
     research/jpeg_fs_stdio.c (stderr/sprintf/strncpy/jpeg_fs_exit),
     research/jpeg_decode.c (one decode sequence host+guest, strips+CRC32),
     research/jpeg_sjlj.{h,s} (setjmp/longjmp A32, jmp_buf r4-r11+sp+lr;
     longjmp bug fixed: buffer in r0, value in r1).
   - blx problem: AAPCS method-table calls -> 380 blx; isa.py (shared, not
     my zone) bans blx. Workaround IN ZONE: research/gen_jpeg_guest.py
     generates blx-free v4t (arm7tdmi codegen) .s from the UNCHANGED vendored
     .c into research/jpeg_gen/ (21 files). Clean files stay .c.
     research/jpeg_softfloat.s — 3 VFPv2 helpers for the dead JDCT_FLOAT
     branch of jddctmgr.
   - Embedded images: research/jpeg_guest_images.h (generated);
     CRC references: research/jpeg_guest_crcs.h (generated).
3. Host bench — DONE, green.
   - research/jpeg_bench.c + research/collect_jpeg.py.
   - Log: out/exp/j3_jpeg/rerun2.log; results out/exp/j3_jpeg/jpeg_bench.json
     + .csv; 76 rows, all gates pass (full==strip32 CRC, determinism,
     corruption, garbage->rc -1 msg 55).
   - Corpus: out/exp/j3_jpeg/corpus/ 19 files, total SHA-256
     d6ab76ba2b5582ced3df67f885ba3d2174eb9247f05507ddbccb3a7e1300402c.
     REPEAT RUN REPRODUCES THIS SHA (determinism verified).
4. Guest diagnostic — DONE, green.
   - diagnostics/JpegTest.c (probes __jpeg_* + diagnose, CRC gates from
     jpeg_guest_crcs.h, strip==full, scaled 1/2+1/8, error paths, watermark).
   - Dev manifest: out/exp/j3_jpeg/projects.json (full copy of
     diagnostics/projects.json + JpegTest entry, paths ../../../...).
   - Tests: native/tests_jpeg.py (JPEG_TEST_WS/JPEG_TEST_OUT overrides;
     defaults = shared tree for main agent).
   - LAST RUN: JPEG_TEST_WS=out/exp/j3_jpeg/projects.json
     JPEG_TEST_OUT=out/exp/j3_jpeg PYTHONPATH=.local/runtime
     python native/tests_jpeg.py  ->  "Ran 2 tests in 1551.601s — OK"
     (release+debug gates + counter matrix; __text release 26408, debug 34018).
5. Counters/report — IN PROGRESS.
   - out/exp/j3_jpeg/measure_budget.py running now (diagnose hooks,
     watermarks, hooks/byte). Then `--report` (jpeg_guest json/csv).
6. Final report — pending (needs measure_budget + --report numbers).

## Resume point

- If interrupted: rerun
  JPEG_TEST_WS=out/exp/j3_jpeg/projects.json JPEG_TEST_OUT=out/exp/j3_jpeg
  PYTHONPATH=.local/runtime python out/exp/j3_jpeg/measure_budget.py
  then PYTHONPATH=.local/runtime python native/tests_jpeg.py --report with
  the same env, then compose the final report (structure per brief):
  host table from out/exp/j3_jpeg/jpeg_bench.json, guest rows from
  out/research/jpeg_guest.json, __text 26408/34018, budget from the run
  above.
- Host bench regen: python research/collect_jpeg.py (logs to stdout;
  ~3-5 min; guest headers regenerate byte-identically).
- Guest asm regen: python research/gen_jpeg_guest.py (after any vendored or
  jconfig change).
