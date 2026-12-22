# Codec / Kernel vendor survey — ARMv6/ARM11 open-source implementations

Дата: 2026-12-22. Метод: desk research (сеть: raw.githubusercontent.com, api.github.com, gitlab.freedesktop.org (read-only 404-фиксы), cgit, bearssl.org git), скачивание исходников в `.local/vendor_survey/<project>/` (каждый проект — свой каталог с `SOURCES.md` + SHA-256). Perl НЕ запускался; скачанное НЕ исполнялось. Платформа записей: `desk_research_no_measurements` — никакого Apple-кода, никаких измерений; цифры из чужих открытых коммит-сообщений процитированы как процитированные, не как наши измерения.

Целевой профиль: iPhone1,2 = ARM1176JZF-S (ARMv6, VFPv2, 412 МГц), iOS 4.2.1, Apple ARMv6 ABI (r9 изменяем; callee-saved r4–r8, r10–r11), A32 без Thumb-2/NEON/ARMv7. Сверка с базой проекта: research/dsp.c + dsp_a32.s (SAD8/usad8, dot16/smlad, swap_rb, RGB565→RGBA, sat8/uqadd8, blend), research/crypto.c + sha1.c (AES-128/192/256, ChaCha20, SHA-1/HMAC; счётчики Unicorn — КОДОВЫЕ ХУКИ, не такты: AES-128 ≈14 167 хуков/блок, AES-256 ≈19 222, ChaCha20 ≈71–77 хуков/байт), LZ4 1.10.0 вендорен в research/vendor/lz4.

---

## 0. Сводная таблица кандидатов

| # | Домен | Проект/файл | Лицензия | ARMv6-совместимость | Вердикт для вендоринга |
|---|-------|-------------|----------|---------------------|------------------------|
| C1 | Крипто | OpenSSL 3.x `crypto/aes/asm/aes-armv4.pl` | Apache-2.0 | да (ARMv4-ядро, `#if __ARM_ARCH__<7` байтовые загрузки) | ВЕНДОРИНГ-OK (генерация .S в раунде 2) |
| C2 | Крипто | OpenSSL 3.x `chacha-armv4.pl` / `sha1-armv4-large.pl` / `poly1305-armv4.pl` | Apache-2.0 | да (скалярная часть; NEON-секция выпиливается) | ВЕНДОРИНГ-OK |
| C3 | Крипто | CRYPTOGAMS (dot-asm) `arm/{chacha,poly1305,sha1}-armv4*.pl` | CRYPTOGAMS = BSD-2-style | да | ВЕНДОРИНГ-OK (альтернативный источник тех же ядер) |
| C4 | Крипто | NetBSD src `.../libcrypto/arch/arm/*.S` | Apache-2.0 (файлы) | да | Готовые СГЕНЕРИРОВАННЫЕ .S — сверка/подсказка для нашего perl-прогона |
| C5 | Крипто | mbedTLS 3.6.4 aes.c/chacha20.c/bn_mul.h | Apache-2.0 OR GPL-2.0+ (берём Apache) | да (C; bn_mul UMAAL-путь под флагом) | ВЕНДОРИНГ-OK (C-фолбэк) |
| C6 | Крипто | BearSSL aes_ct/ct64, chacha20_ct, sha1 | MIT | да (чистый C, constant-time) | ВЕНДОРИНГ-OK (CT-справочник; медленнее T-таблиц) |
| C7 | Крипто | tiny-AES-c | Public domain | да (C) | ВЕНДОРИНГ-OK (минимальный справочник) |
| C8 | Крипто | LibTomCrypt | LibTom = public domain | да (C, без ARM asm) | ВЕНДОРИНГ-OK (справочник) |
| C9 | Крипто | OpenSSL 3.x `crypto/bn/asm/armv4-mont.pl` | Apache-2.0 | да (ARMv4 Montgomery; NEON-часть отбросить) | ВЕНДОРИНГ-OK (если понадобится RSA/BN) |
| D1 | DSP | **pixman `pixman-arm-simd-asm.S` (+ .h-макросы, + scaled)** | MIT (RPi Foundation/RISC OS Open; Mozilla/Nokia для хедера) | ДА — `.arch armv6`, `.object_arch armv4` | **ГЛАВНАЯ НАХОДКА DSP-РАУНДА. ВЕНДОРИНГ-OK** |
| D2 | DSP | FFmpeg `idctdsp_armv6.S`, `pixblockdsp_armv6.S`, `hpeldsp_armv6.S`, `ac3dsp_armv6.S`, `vp8dsp_armv6.S`(+vp8_armv6), `jrevdct_arm.S`, `simple_idct_arm.S` | LGPL-2.1+ | да (именно armv6-файлы) | ТОЛЬКО СПРАВОЧНИК (GPL-семейство LGPL запрещает вендоринг по правилам проекта) |
| D3 | DSP | Skia 2012 `src/opts/SkBlitRow_opts_arm.cpp` (r5364-эпоха) | BSD-style | да (есть явные `#if SK_ARM_ARCH == 6` ветки + EDSP smulbb) | Справочник (BSD, вендорить можно, но pixman покрывает то же) |
| D4 | DSP | x264 `common/arm/pixel-a.S` `pixel_sad_*_armv6` | GPL-2.0+ | да (usad8/usada8) | ТОЛЬКО СПРАВОЧНИК (GPL) |
| S1 | Сжатие | zlib-ng `arch/arm/slide_hash_armv6.c` | zlib | да (`__uqsub16` = UQSUB16, ARMv6+) | ВЕНДОРИНГ-OK (при порт-обвязке под наш код) |
| S2 | Сжатие | LZ4 | — asm не существует (подтверждено поиском 2026-12-22) | — | наш vendored LZ4 1.10.0 остаётся базой |
| S3 | Сжатие | Linux `lib/crc32.c` v4.19 (slicing-by-8) | GPL-2.0 | да (C generic) | СПРАВОЧНИК (GPL); практический план — свой C slicing-by-4/таблица |
| S4 | Сжатие | miniz | MIT | да (C) | справочник deflate C (при необходимости) |
| V1 | VFP-math | ARM-software/optimized-routines (scalar sinf/cosf/expf/logf/exp2f/powf) | MIT OR Apache-2.0 WITH LLVM-exception | да (скалярный C компилируется под ARMv6+VFPv2; AArch32 asm в репо НЕТ) | ВЕНДОРИНГ-OK (топ-кандидат VFP-раунда) |
| V2 | VFP-math | Berkeley SoftFloat-3e | Berkeley permissive (BSD-вариант) | да (C) | фикс-справочник; нужда маловероятна (VFPv2 имеет VDIV/VSQRT) |

«Отсутствуют/не найдены» (зафиксировано с датой): LZ4 asm (нет ни одного ARM asm-проекта; только x86 LZ4_8088); CRC32 asm для ARMv6 (нет; crc-инструкции — ARMv8.1); libjpeg-turbo ARMv6 путь (SIMD = только NEON, `simd/CMakeLists.txt:352-356`); libyuv ARMv6 путь (row_common.cc: 0 media-инструкций, 27 NEON); full ARM OpenMAX DL sample (на GitHub только chromium-подмножество FFT с armv7/arm64; полный ARMv5TE-набор исторически раздавался ARM, официальной живой копии не найдено 2026-12-22; KhronosGroup/OpenMAX-DL-Registry = только спецификации).

---

## 1. КРИПТОГРАФИЯ

### 1.1 OpenSSL asm-ядра (главный кандидат)

**Файлы скачаны в двух редакциях:**
- `openssl/` = tag `OpenSSL_1_1_1w` (двойная лицензия OpenSSL+SSLeay — для вендоринга «осторожно»: рекламная оговорка OpenSSL License).
- `openssl3/` = branch `openssl-3.5` — **вся цепочка Apache-2.0**: заголовок каждого .pl = «Licensed under the Apache License 2.0»; LICENSE.txt = Apache-2.0. Это снимает вопрос лицензии на T-таблицы AES и т.д.

Ключевые коммиты `crypto/aes/asm/aes-armv4.pl` (api.github.com, 2026-12-22): `e074eab` 2026-09-09 (copyright year update), `4124d15` 2026-05-10 («Move *_arch.h to include/arch» — arm_arch.h в мастере переезжает в include/arch/), `e663324` 2025-09-02, `4943ac7` 2025-03-16 (чистка мёртвых ссылок, appro→dot-asm/cryptogams), `33388b4` 2020-04-23, `a21314d` 2020-02-17 (эпоха relicense). Логика оптимизаций исторически: 2007-01 создание (~42 cyc/byte на XScale PXA250, ARMv4-only ядро), 2007-07 +key schedule, 2010-07 ре-планировка под dual-issue Cortex-A8 (~25 cyc/byte), 2011-02 (−16%, ~21.5 cyc/byte на A8). Для ARM1176 ожидание — по классу ARM9/XScale: заметно лучше 42 cyc/byte gcc-3.4 baseline; честную цифру даёт только наш прогон.

**ISA-факты (текстовый подсчёт по .pl, см. _analysis/all_hashes.txt и scan):**
- `aes-armv4.pl`: чистое ARMv4-ядро: 0 media-инструкций, 0 movw/movt, 0 r9; r12/ip как scratch (volatilен в Apple ARMv6 ABI — совместимо). `rev` (24 вхождения) встречается ТОЛЬКО внутри `#else` ветки `#if __ARM_ARCH__<7` (ARMv7+ путь) — для ARMv6 собирается байтовый путь `ldrb/orr/lsl` (endian-neutral). В файле ЕСТЬ готовая Mach-O ветка: `#if defined(__thumb2__) || defined(__APPLE__) adr $tbl,AES_Te` — iOS/Apple учтён автором.
- `chacha-armv4.pl`: скаляр ARX-ядро (ldm/stm/add/eor/sub/ldrhs); `rev` только под `#if __ARM_ARCH__>=6 && defined(__ARMEB__)` (big-endian, на iPhone НЕ активируется); NEON-секция `ChaCha20_neon` (`.arch armv7-a`+`.fpu neon`) — выпиливается или не генерируется; диспетчер `bne .LChaCha20_neon` убирается. 0 movw/movt; r12 scratch (12 вхождений), r9 нет.
- `sha1-armv4-large.pl`: ARMv4-ядро (ror-хирирургия + teq); `rev` 1 вхождение — снова только в `>=7` ветке; r12 scratch (5), r9 нет. NEON-секция `sha1_block_data_order_neon` — выпилить.
- `poly1305-armv4.pl`: скаляр = 26-битные limb-ы на mul/umlal/adc; r9 ИСПОЛЬЗУЕТСЯ как указатель/scratch (6 вхождений — допустимо: в Apple ARMv6 ABI r9 изменяем, в AAPCS Linux r9 = platform-specific; для Mach-O ок); NEON-секция poly1305_*_neon — выпилить. Constant-time: да (нет ветвлений/индексаций по секрету, только арифметика).
- `crypto/mem_clr.c` (обе версии): `OPENSSL_cleanse` = volatile-указатель на memset (анти-оптимизация). C-only, asm-вариант cleanse для armv4 в дереве отсутствует.
- `crypto/bn/asm/armv4-mont.pl` (openssl3): Montgomery ARMv4, «+65–35% на ARM920T, +115–80% на IXP425 против компилятора с inlined umull/umlal»; NEON-путь (2013-11) отбросить. <1/2KB кода. Пригоден, если позже понадобится RSA/EVP-PK.

**Готовые сгенерированные .S из известного дерева:** `netbsd-pregen/` = NetBSD trunk `crypto/external/bsd/openssl/lib/libcrypto/arch/arm/`: `aes-armv4.S, chacha-armv4.S, sha1-armv4-large.S, sha256-armv4.S, sha512-armv4.S, poly1305-armv4.S, armv4-mont.S, ghash-armv4.S, keccak1600-armv4.S, armv4cpuid.S` + `arm_asm.h, aes.inc, sha.inc, bn.inc`. Заголовки = Apache-2.0 (NetBSD на OpenSSL 3.x). Это эталон, с которым можно диффить наш будущий вывод perl (NetBSD мог слегка патчить — сверять дословно). В самом openssl/Cryptogams репо готовых .S нет; AOSP/CM зеркала openssl с готовыми .S не откликаются (404 2026-12-22).

**Синтаксис/переносимость на clang IAS → Mach-O (по NetBSD .S):**
- GNU as-синтаксис: комментарии `@` (42 в aes-armv4.S), `.type X,%function`/`%object`, `.size`, `.align 5` (log2-семантика GNU — как в нашем dsp_a32.s), C-препроцессорные `#if __ARM_ARCH__<7` сохранены (clang IAS препроцессит .S; `__ARM_ARCH__` clang определяет =6 при -march=armv6).
- Нужные правки для Mach-O: убрать/за-guard'ить `.type/.size/.hidden` (`#ifdef __ELF__` — есть паттерн у pixman, можно скопировать), `# define __ARM_ARCH__ __LINUX_ARM_ARCH__` fallback в arm_asm.h заменить/задать -D, литерал-пулы `.ltorg` на месте, PC-арифметика `sub r3,pc,#8` работает только в ELF-семантике? — НЕТ: она синтаксически корректна и в Mach-O (обычная инструкция), но там где ELF-вариант делал `sub $tbl,r3,#AES_encrypt-AES_Te` (разность символов), Mach-O её НЕ позволяет — потому и существует `__APPLE__`-ветка `adr $tbl,AES_Te`. Требование: таблицы и код в одной секции, `adr`-дистанция <4КиБ (у AES_Te ~1КиБ таблица — ок; проверить для sha1/poly1305 большие таблицы/константы — там `.Lconst`-пулы рядом с кодом).
- Символы: подчёркивания НЕ добавлять вручную — наш apple ld64+clang IAS pipeline обрабатывает это как в dsp_a32.s (у нас уже есть Mach-O asm-файлы в проекте — механика отработана).
- Про NEON-секции: их инструкции (`vld1`, `vadd.i32`...) не должны попасть в сборку для ARMv6 — выпиливать по границе `.arch armv7-a`/`ChaCha20_neon`/`sha1_block_data_order_neon`/`poly1305_init_neon` меток при подготовке .S.

**Constant-time анализ:**
- aes-armv4: T-таблицы (AES_Te/AES_Td, 4x256 u32 + rot) — индексация по секрету = cache-timing side-channel (классика OpenSSL). НЕ CT. На iPhone3G профиль угрозы свой; если нужен CT-AES — BearSSL aes_ct (C, bitsliced) как осознанно медленная альтернатива.
- chacha-armv4 скаляр: CT (ARX, данные только через eor/add от plaintext).
- sha1-armv4-large: CT для секрета (константы расписания — public; вращения по константам).
- poly1305-armv4 скаляр: CT (mul/umlal/adc, маскирование по константе).
- Ветвления по длине данных в chacha (`ldrhs`) — по публичным данным (len), стандартно допустимо.

### 1.2 CRYPTOGAMS (dot-asm) — лицензионно-чистое зеркало ядер Polyakov

`cryptogams/`: `arm/chacha-armv4.pl, arm/poly1305-armv4.pl, arm/sha1-armv4-large.pl, arm/keccak1600-armv4.pl, arm/ctmult-armv4.pl, arm/arm_arch.h, arm/arm-xlate.pl, LICENSE, README.md`. LICENSE = «Copyright (c) 2006, CRYPTOGAMS by <appro@openssl.org>. All rights reserved.» + 2-clause redistribution = BSD-2-style. ВЕНДОРИНГ-OK. Отличие от OpenSSL-версий: aes-armv4.pl и bn-mont отсутствуют; chacha/poly1305/sha1 по сути те же (небольшие отличия в шапках). Директивы: `.syntax unified` присутствует в сгенерированном виде — clang IAS принимает unified в ARM-режиме.

### 1.3 mbedTLS 3.6.4

`mbedtls/`: `library/aes.c` (2294 строки), `library/chacha20.c` (497), `library/bn_mul.h` (1094), `library/aesni.h`, `LICENSE` («dual Apache-2.0 OR GPL-2.0-or-later» — берём Apache-2.0). 
- aes.c/chacha20.c — чистый C (AES — T-таблицы C, поэтому CT-свойства те же, что у asm-T-таблиц: НЕ CT; chacha20 C — CT).
- `bn_mul.h`: MULADDC-макросы: (a) generic ARM32 inline asm на 4 `mul` (без umull) — ARMv4-совместим; (b) путь `(__ARM_ARCH >= 6) && defined(__ARM_FEATURE_DSP)` с **UMAAL** (ARMv6+ инструкция). clang при -march=armv6 `__ARM_FEATURE_DSP` НЕ определяет → путь молчит; включить вручную можно, НО сначала проверить, что ARM1176JZF-S исполняет UMAAL (по ARMv6 ARM UMAAL есть в ARMv6; в т.ч. ARM1176 — подтвердить на Unicorn/устройстве в раунде 2). Thumb-1 путь — gcc-only, нам не нужен.

### 1.4 BearSSL (CT-справочник)

`bearssl/` (клон с `https://www.bearssl.org/git/BearSSL`, depth 1; GitHub-зеркала нет/неофициальные): `aes_ct.c/.h` (328), `aes_ct64.c/.h` (398), `chacha20_ct.c` (106), `sha1.c` (191), `sha2small.c`, `LICENSE.txt` (MIT, «Copyright (c) 2016 Thomas Pornin»). Роль: эталон constant-time стиля — bitsliced AES без ветвлений/индексаций по секрету. Скорость на ARMv6 будет существенно хуже T-таблиц — использовать как осознанный trade-off, не как дефолт.

### 1.5 tiny-AES-c и LibTomCrypt

- `tiny-aes/`: `aes.c` (572 строки), `aes.h`, README: «All material in this repository is in the public domain.» (LICENSE-файла в дереве нет — фиксирую 404 2026-12-22). Минимальный справочник ECB/CBC/CTR 128/192/256.
- `libtomcrypt/`: LICENSE = «The LibTom license — free and unencumbered software released into the public domain» (unlicense-стиль). ARM asm отсутствует (проверено: src/ciphers/aes/aes.c — C, armv8-crypto-ext пути вне скоупа).

---

## 2. DSP / ИЗОБРАЖЕНИЯ

### 2.1 pixman ARM SIMD — ГЛАВНАЯ НАХОДКА (открытый аналог системного профиля WebCore)

Файлы: `pixman/` (зеркало aseprite/pixman = полный git-история upstream gitlab.freedesktop.org/pixman/pixman):
- `pixman-arm-simd-asm.S` (1179 строк) — 18 ARMv6-композитных функций:
  - src-класс: `src_8888_8888`, `src_0565_0565`, `src_8_8`, `src_n_8888`, `src_n_0565`, `src_n_8`, `src_x888_8888` (xRGB→RGBA), `src_0565_8888` (RGB565→RGBA — наш dsp_rgb565 аналог!), `src_x888_0565` (RGBA→RGB565 — наш swap/convert профиль);
  - blend-класс: `add_8_8`, `over_8888_8888`, `over_8888_n_8888`, `over_n_8_8888`, `over_reverse_n_8888`, `over_white_8888_8888_ca`, `over_n_8888_8888_ca_helper`, `in_reverse_8888_8888`, `over_n_8888`;
- `pixman-arm-simd-asm-scaled.S` (156) — scaled-варианты (nearest);
- `pixman-arm-simd-asm.h` (966) — макрос `generate_composite_function` (весь скелет: leading/middle/trailing PLD-префетч по строкам, wide/medium/narrow пути, pixld/pixst 1–16 байт, WK-регистры, FLAG_DST_READWRITE и т.д.);
- `pixman-arm-asm.h` (37) — `pixman_asm_function` c `#ifdef __ELF__` guard'ами (.hidden/.type) — прямо пригодно для Mach-O;
- `pixman-arm-simd.c` (291) — таблица fast-path'ей (какие форматы на какие функции мапятся);
- `pixman-arm.c` (256) — runtime-detect + приоритет реализаций;
- `COPYING` (MIT, полный текст), `configure.ac` — детект ARMv6: `.arch armv6` + проба `uqadd8 r0, r0, r0` (строки ~592–619: USE_ARM_SIMD).

История/структура: файл исторически назывался `pixman-armv6.S` (создан Siarhei Siamashka ~2010), затем переработан Ben Avison (RISC OS Open / Raspberry Pi Foundation, 2012–2015) в серию коммитов с бенчмарками НА Raspberry Pi 1 = **ARM1176JZF-S — тот же класс ядра, что у нас** (числа — из открытых коммит-сообщений upstream, не наши измерения):
- `91f32ce` 2014-05-01 «ARMv6: Add fast path for src_x888_0565»: L1 25.9→115.6 Mpix/s (+347%), L2 14.4→52.7, M 14.1→79.8 (+466%); Xorg-профиль показывает hot: `pixman_composite_over_n_8_8888_asm_armv6` 14–22%, `src_8888_8888_armv6` 12.75%, `add_8_8_armv6` 6.8%;
- `4ad769c` «over_n_8888_8888_ca»: L1 2.7→16.1 (+501%);
- `4ee85b0` «over_reverse_n_8888»: L1 15.1→274.5 (+1719%);
- `ab587b4` «in_reverse_8888_8888»: +53% L1;
- `9eb6889` 2015-09-07 «Add over_n_8888 fast path (disabled→enabled)» — бинарно-стабильный метод бенчмарков (layout-preserving).
Важно: upstream gitlab master 404 на pixman-armv6.S (переименование; проверено 2026-12-22), актуальный файл = pixman-arm-simd-asm.S. Историческая версия pixman-0.40.0 из aseprite-зеркала недоступна (нет тегов, 404).

ISA-инвентарь `pixman-arm-simd-asm.S` (текстовый подсчёт): uqadd8 x11, sel x13, uxtab x18, uxtb x21, pkhbt x10, pkhtb x2, smlabb x6, mla x12, mul x5, pld (макросы), ldm/stm, ldrd, 0 NEON, 0 movw/movt. Директивы: `.arch armv6`, `.object_arch armv4`, `.altmacro`, `.p2align 2`, `.ltorg`. Регистры: WK0..WK7 из r4–r11 + **WK1 = r9** (законно: в Apple ARMv6 ABI r9 изменяем), ip/r12 scratch. Синтаксис: директивы GNU, `#include` двух .h (требуется препроцессинг перед IAS — clang -E или prebuilt union file), `.altmacro` поддержан clang IAS; ELF-guard'ы уже есть.

Релевантность: это фактически открытая реализация того же класса задач, что наш WebCore-профиль (перепись 6310 media-функций WebCore: usada8/smlad/pkhbt/uxtab/usat/sel/uqadd16). Прямые замены/дополнения к нашим dsp.c ядрам: `src_0565_8888` (RGB565→RGBA8888), `src_x888_0565` (RGBA→RGB565), `over_8888_8888`/`over_n_8888` (blend, наш dsp_blend_rgba), `add_8_8` (sat8-подобный). Плюс готовый каркас префетча — наш главный недостающий элемент (в dsp_a32.s нет PLD-логики).

Лицензии: .S/.h — «Copyright © 2012 Raspberry Pi Foundation / © 2012 RISC OS Open Ltd» MIT-style; pixman-arm-asm.h — © Mozilla/Nokia MIT-style; pixman COPYING — MIT. ВЕНДОРИНГ-OK.

### 2.2 Skia исторический (BSD-справочник)

`skia/SkBlitRow_opts_arm_2012.cpp` = `src/opts/SkBlitRow_opts_arm.cpp` на 4f55d39a (эпоха r5364, 2012, AOSP): 
- `S32A_D565_Opaque` — blend PMColor→RGB565 с явными `#if SK_ARM_ARCH == 6` ветками (lsl/lsr вместо ubfx, т.к. ubfx = ARMv6T2+) и `#ifdef SK_ARM_HAS_EDSP` → smulbb (ARMv6 EDSP!) против plain mul; uxtb с ROR; pld;
- `S32A_Opaque_BlitRow32_arm` — ldm-двойной цикл, 0xff00ff маски;
- `S32A_Opaque_BlitRow32_arm_src_alpha` (naked) — 4-way dispatch по классам альфы (все 255 / все 0 / смешанные) — приём skip-opaque, полезный и нам.
История: r5364 добавил, b78765e 2012-09-04 откатил (регрессии); a111e49 2013-08-09 «Cleanup the ARM blitrow optimizations»; 6a2c42f 2018-11-09 «clean up SkBlitRow_opts» (SSE2/NEON как baseline, ARMv6-ветки мертвы). Файл 2016 (`SkBlitRow_opts_arm_2016.cpp`, 35 строк) — ARM-скаляра уже нет. License: BSD-style (AOSP). Вердикт: справочник приёмов (alpha-class dispatch, RGB565-константы 0x07E0F81F), основной источник идей всё равно pixman.

### 2.3 FFmpeg (LGPL — только справочник)

Скачаны с master (файлы живы и в 2026): 
- `idctdsp_armv6.S`: `ff_add_pixels_clamped_armv6` — pkhbt/pkhtb/uxtab16/usat16/pld/ldrd, 8-пиксельный цикл; 
- `pixblockdsp_armv6.S`: `ff_get_pixels_armv6`/`ff_diff_pixels_armv6` — pkhbt/pkhtb/uxtb/pld/ldrd/stm; 
- `hpeldsp_armv6.S`: put/avg pixels8/16 (+x2/y2 no_rnd) — pld/ldrd/strd, avg через eor/and (HORRIBLEWORD) без uqadd8; 
- `ac3dsp_armv6.S`: `ff_ac3_bit_alloc_calc_bap_armv6` — аудио на ARMv6; 
- `vp8dsp_armv6.S` (1635 строк!) + `vp8_armv6.S`: uxtab16-билинейка, VP8 на ARMv6; 
- ARMv4/5: `jrevdct_arm.S` (ff_j_rev_dct_arm, 383 строки, mla/mul-цепочки), `simple_idct_arm.S` (480), `simple_idct_armv5te.S`, `videodsp_armv5te.S`, `flacdsp_arm.S`; `libavutil/arm/asm.S` (макросы func/endfunc/export).
Факты: `simple_idct_armv6.S` НЕ существует — ARMv6-вариант именно `idctdsp_armv6.S` (только clamp-пути; сам IDCT — arm/armv5te). `pix_norm/sad` ARMv6 в ffmpeg НЕ имеет usad8-варианта (см. x264). License: LGPL-2.1+ (`COPYING.LGPLv2.1`, LICENSE.md) — по правилам проекта ТОЛЬКО справочник, не вендорить.

### 2.4 x264 (GPL — только справочник)

`x264/common/arm/`: asm.S ставит `.arch armv7-a`+`.fpu neon` и макросы movw/movt — общая обвязка armv7; НО скалярные функции `pixel_sad_4x4/4x8/8x4/8x8_armv6` (pixel-a.S:49–64) используют usad8/usada8 в 4-way развёртке — это GPL-эталон для ускорения нашего dsp_sad8 (у нас SAD8 на usad8 уже есть; взять идею 4-развёртки/порядка загрузок). Всё остальное x264 arm = NEON. License: GPL-2.0+ — справочник.

### 2.5 Отрицательные результаты (проверено)

- libjpeg-turbo: `simd/CMakeLists.txt:352-356` — SIMD_SOURCES = arm/j*-neon.c (+ aarch64 subdir), флаги -mfpu=neon; ARMv6-путей нет; без NEON — чистый C.
- libyuv: `source/row_common.cc` — 0 вхождений uqadd8/armv6, 27 NEON. ARMv6 нет.
- stb_image v2.34: public domain, чистый C — пригоден как C-база JPEG/PNG на ARMv6 (SIMD только x86 SSE).

---

## 3. СЖАТИЕ / ПОТОКИ

- **LZ4**: asm-реализаций НЕТ вообще (поиск 2026-12-22: официальный repo C-only; LZ4_8088 — x86 ретро; GoZ4X — Go-asm; NativeCompressions — обвязка). Подтверждено ожидание: наш vendored LZ4 1.10.0 (research/vendor/lz4) остаётся базой; узкое место — сброс 16.4-КиБ состояния на блок (известная наша проблема) — asm это не чинит, чинят только streaming-обвязка/конфигурация.
- **zlib-ng** (`develop`): `arch/arm/slide_hash_armv6.c` — **`__uqsub16` (UQSUB16) для slide_hash deflate hash-цепочек** — реальный ARMv6 media-путь в современном zlib-мире (функции slide_hash_armv6/slide_hash_head_armv6; обвязка arm_features.c). Лицензия zlib — вендоринг-OK. Для нас: приём полезен как готовый паттерн «slide/adjust полусло́в через UQSUB16» (и подтверждение, что UQSUB16 используется продакшн-кодом на ARMv6+); напрямую deflate мы не вендорим.
- zlib-ng остальные arm-пути = NEON + `crc32_armv8.c` (ARMv8 CRC ext) — вне профиля (подтверждено).
- **CRC32 ARMv6**: asm не найден (поиск 2026-12-22); ARMv6 не имеет crc-инструкций (ARMv8.1). Linux `lib/crc32.c` v4.19 = slicing-by-4/8 generic C, **GPL-2.0 — только справочник** (мастер уже без lib/crc32.c — мигрировано; 404 зафиксирован). Практика: собственный slicing-by-4 C/asm с таблицей 8×256×4, либо 256×4 таблица + ldr-развёртка.
- **miniz**: LICENSE = MIT (RAD Game Tools/Valve/Geldreich). C-only — запасной deflate-справочник.
- **Исторические gzip/deflate ARM9/ARM11, ucl/lzss asm**: отдельных подтверждённых ARMv6-специфичных оптимизаций не найдено (поиск; zlib-ng slide_hash — единственный свежий ARMv6-специфичный артефакт в этом домене).

---

## 4. VFP-МАТЕМАТИКА

- **ARM-software/optimized-routines**: LICENSE = «MIT OR Apache-2.0 WITH LLVM-exception» (обе ветки вендоринг-OK; выбрать MIT для простоты). Структура master (2026-12-22): `math/{aarch64, scalar, include, ...}` — **AArch32 asm в репо НЕТ** (asm только AArch64 AdvSIMD/SVE), поэтому для ARMv6+VFPv2 берём скалярные C-функции; во «свежем» master скалярные float-функции разъехались в LLVM libc, но в теге **v25.01** они на месте: `math/sinf.c, cosf.c, expf.c, logf.c, exp2f.c, powf.c` (+math_config.h, sincosf.h-данные в scalar/). Алгоритмы = полиномиальные (dot-product-friendly), без больших ветвлений; sinf/cosf — reduce+poly. Для нашего профиля (float-пути Accelerate-стиля на VFP) это топ-кандидат: компилируется clang ARMv6, FP-складывающиеся полиномы дадут основную скорость; sqrtf — аппаратный VSQRT.F32 (VFPv2), fmaf — compiler/имплементация.
- VFPv2 факты для плана: VDIV.F32 и VSQRT.F32 присутствуют (медленные, но аппаратные: VSQRT ≈ 14 циклов, VDIV ≈ 21 — уточнить счётчиками в раунде 2; сейчас не измеряем).
- **Berkeley SoftFloat-3e** (`softfloat/COPYING.txt`): Berkeley permissive (модифицированный BSD). Фикс как справочник; прямая нужда маловероятна.
- mbedTLS bn_mul.h UMAAL-путь — см. 1.3 (более про целочисленный BN, но стоит в списке проверок ARMv6-возможностей: UMAAL/UQSUB16/USADA8/SMLAD — «parallel add» семейство ARMv6 у ARM1176 присутствует).

---

## 5. RANKED SHORTLIST (топ-кандидаты на порт, раунд 2)

### Крипто
1. **openssl3 aes-armv4.pl → aes-armv4.S (Apache-2.0)** — замена байтового AES из crypto.c. Ожидание против наших счётчиков: у нас AES-128 ≈14 167 хуков/блок (≈885 хуков/байт) — asm-ядро на T-таблицах с одновременным unrolling/key-schedule-in-registers даёт (по историческим цифрам Polyakov для класса single-issue ARM9/XScale) порядка 30–42 «тактовых эквивалентов» на байт; против хуков это может быть ~2–4× на счётчик хуков (проверит раунд 2: same-codepath hook-count comparison).
2. **openssl3 chacha-armv4.pl → .S (Apache-2.0)** — замена C-версии ChaCha20 (сейчас ≈71–77 хуков/байт). Ядро 4-блочного ldm/stm разворота; ожидание ~1.5–2× по хукам/байт.
3. **openssl3 sha1-armv4-large.pl → .S (Apache-2.0)** — SHA-1 (наш dmg-путь ~12 с/300 МиБ на ПК-счётчиках хуков) + **poly1305-armv4.pl** резервом (если появится AEAD-нужда) и **armv4-mont.pl** резервом для RSA/BN.

### DSP
1. **pixman pixman-arm-simd-asm.S + .h (MIT)** — прямые замены/дополнения: src_0565_8888 (наш rgb565), src_x888_0565, over_8888_8888/over_n_8888 (наш blend), add_8_8 (sat8-профиль), плюс скелет PLD-префетча (leading/middle/trailing) — перенос идеи в наши dsp_a32.s ядра. Ожидание: у upstream-коммитов на том же классе ядра (ARM1176/RPi1) x1.5–x12 на разных операциях (см. цитаты); для наших хук-счётчиков выигрыш будет заметен за счёт 16-байт разворота и PLD.
2. **FFmpeg idctdsp_armv6.S + pixblockdsp_armv6.S приёмы (LGPL — переписываем вдохновляясь)** — pkhbt/pkhtb+uxtab16+usat16 паттерны для pack/unpack и clamp; добавить к нашим ядрам `usat16`-clamp (у нас sat8/uqadd8) и RGB565-упаковку через pkhtb.
3. **x264 pixel_sad_*_armv6 (GPL — справочник)** — сверить нашу SAD8-развёртку с 4-way usad8/usada8; вычислительно мы уже на usad8 — ожидание скромное (порядок загрузок/loop-schedule).

### Сжатие
1. **(низкий приоритет)** zlib-ng slide_hash_armv6 __uqsub16-паттерн (zlib license) — если будем делать свой hash-chain-слайд где-либо.
2. LZ4: asm отсутствует — работа только над streaming-обвязкой (наша известная проблема сброса состояния), не asm.
3. CRC32: свой slicing-by-4 (C/asm) — справочник kernel v4.19 (GPL, только читать).

### VFP-math
1. **optimized-routines v25.01 scalar sinf/cosf/expf/logf/exp2f/powf (MIT)** — база float-путей; ожидание: против наивных libm-C — полиномиальные формы дают меньше FP-операций; против Apple libm-подписей — сопоставимо по алгоритмам (Apple использует родственные).
2. VDIV.F32/VSQRT.F32 напрямую через intrinsic/asm где hot (VFPv2 умеет) — вместо softfloat-путей.
3. SoftFloat-3e — только как фикc-справочник.

---

## 6. ПЛАН ПОРТА (раунд 2)

1. Генерация .S: запустить perl (`perl openssl-3.5/crypto/aes/asm/aes-armv4.pl macos32`-стиль flavor или linux32 с последующей ручной правкой; ЗАДАЧА: у perlasm flavor macos32/ios существуют — проверить arm-xlate.pl из cryptogams: он поддерживает ios/macho flavors) — НЕ забыть: NEON-секции выпилить (границы: `.arch armv7-a`, `ChaCha20_neon`, `sha1_block_data_order_neon`, `poly1305_init_neon`), ELF-директивы (.type/.size/.hidden) за `#ifdef __ELF__`, литерал-пулы/`.ltorg` не трогать, `.align` оставить log2-семантику.
2. Сверка с NetBSD-pregen .S (по-файлово diff) — они уже прошли GNU-as; отличия фиксировать.
3. Сборка нашим clang ARMv6 → apple ld64; проверка Mach-O (native/suite.py) по BUILD.md.
4. Прогон бенчей в Unicorn: хук-счётчики old vs new (crypto_bench, dsp-suite), всё фиксировать как хуки (не такты).
5. pixman-порт: сначала «выдрать» 4 функции (src_0565_8888, src_x888_0565, over_8888_8888, add_8_8) в наш dsp-бенч с согласованными сигнатурами (dw, sh, sw, sm, dh, dm — как в generate_composite_function), затем сравнение против dsp_blend_rgba_a32 и т.п.
6. VFP: вендорить optimized-routines scalar (MIT) sinf/cosf/expf/logf/exp2f/powf + хост-тест точности (tests_research.py), затем Unicorn-счётчики.
7. UMAAL-проверка на ARM1176 (mbedTLS bn_mul путь) — micro-asm тест в Unicorn (кодовые хуки, не такты).

## 7. Недоступное/не найденное (фиксирую с датой 2026-12-22)

- Полный ARM OpenMAX DL sample implementation (ARMv5TE-ядра): на GitHub только chromium-подмножество (FFT, armv7/arm64: CyanogenMod/android_external_chromium_org_third_party_openmax_dl и производные); KhronosGroup/OpenMAX-DL-Registry — только спецификации; исторические прессы (design-reuse/webwire 2005) без живых ссылок на исходники ARM.
- pixman-armv6.S старый (tag pixman-0.40.0): aseprite-зеркало без тегов (404), gitlab master — файл переименован (404). Имеем актуальный преемник.
- boringssl gen/ (pregenerated ios-arm) — не проверено (низкая ценность при Apache-2.0 OpenSSL 3.x + NetBSD .S).
- AOSP/CM pregenerated openssl .S зеркала — 404 (2026-12-22).
- LZ4 ARM asm, CRC32 ARMv6 asm, libjpeg-turbo ARMv6 SIMD, libyuv ARMv6 — НЕ СУЩЕСТВУЮТ (подтверждено).
- tiny-AES LICENSE-файл в дереве отсутствует (public domain по README).

## 8. Ссылки (основные URL)

- OpenSSL: https://github.com/openssl/openssl (OpenSSL_1_1_1w, openssl-3.5); raw: crypto/{aes,chacha,sha,poly1305}/asm/*.pl, crypto/mem_clr.c, crypto/bn/asm/armv4-mont.pl
- CRYPTOGAMS: https://github.com/dot-asm/cryptogams (arm/)
- NetBSD pregen: https://raw.githubusercontent.com/NetBSD/src/trunk/crypto/external/bsd/openssl/lib/libcrypto/arch/arm/
- mbedTLS: https://github.com/Mbed-TLS/mbedtls (mbedtls-3.6.4)
- BearSSL: https://www.bearssl.org/git/BearSSL
- tiny-AES: https://github.com/kokke/tiny-AES-c; LibTomCrypt: https://github.com/libtom/libtomcrypt
- pixman: https://github.com/aseprite/pixman (зеркало gitlab.freedesktop.org/pixman/pixman); upstream: https://www.pixman.org
- Skia: https://github.com/google/skia (blob-ы 4f55d39a, c55f699e, история src/opts/SkBlitRow_opts_arm.cpp)
- FFmpeg: https://github.com/FFmpeg/FFmpeg (libavcodec/arm/*); x264: https://github.com/mirror/x264 (common/arm/*)
- zlib-ng: https://github.com/zlib-ng/zlib-ng (arch/arm/slide_hash_armv6.c); miniz: https://github.com/richgel999/miniz; LZ4: https://github.com/lz4/lz4 (нет asm)
- Linux crc32: https://raw.githubusercontent.com/torvalds/linux/v4.19/lib/crc32.c (GPL-2.0, справочник)
- optimized-routines: https://github.com/ARM-software/optimized-routines (v25.01 math/*.c)
- SoftFloat: https://github.com/ucb-bar/berkeley-softfloat-3
- libjpeg-turbo: https://github.com/libjpeg-turbo/libjpeg-turbo (simd/CMakeLists.txt); libyuv: https://github.com/lemenkov/libyuv (source/row_common.cc); stb: https://github.com/nothings/stb
- OpenMAX DL: https://www.khronos.org/openmaxdl + https://registry.khronos.org/OpenMAX-DL/specs/omx_dl_v1_0_2.pdf (спецификация); chromium-подмножество: https://github.com/CyanogenMod/android_external_chromium_org_third_party_openmax_dl

Все скачанные файлы: `.local/vendor_survey/<project>/` (+ `SOURCES.md` и SHA-256 в каждом; общий список хэшей `_analysis/all_hashes.txt`). Машиночитаемая версия: `out/research/vendor_survey/codec_catalog.json`.
