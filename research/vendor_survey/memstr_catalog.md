# Mem/Str vendor survey — каталог open-source реализаций для ARMv6/ARM11

Дата: 2026-12-22. Раунд: desk research (агент open-source-survey). Платформа отчёта: **desk_research_no_measurements** — здесь нет никаких измерений; счётчики Unicorn наших/Apple-эталонов упомянуты только как уже известные факты проекта, чужие MB/s — это авторские заявления на другом железе (Pi @700 МГц и т.п.), цитируются как заявления, не как наши данные.

Цель: найти и каталогизировать высокооптимизированные open-source реализации mem/str-семейства (memcpy, memmove, memset/bzero, memchr, memcmp, strlen, strcmp, strncmp, strcpy, strncpy) с оценкой пригодности к порту в наш тулчейн (clang ARMv6 → apple ld64 → ldid, A32, Mach-O, Apple ARMv6 ABI: r9 изменяем, callee-saved r4-r8, r10-r11) и последующего измерения в Unicorn против наших `research/memstr_a32.s` и Apple-эталона dyld-179.7 (203 инструкции memcpy, 4× pld, широкие ldm/stm).

Каждый скачанный файл — в своём каталоге `.local/vendor_survey/<project>/` с локальным `SOURCES.md` (URL, коммит/тег, лицензия). Ничего не исполнялось; лицензии проверены по шапкам файлов/файлам LICENSE, а не по памяти.

## 1. Сводная таблица

| # | Проект / файл | Лицензия | Функции | ISA-факты | pld | ldm/stm ширина | Синтаксис → адаптация | ARM1176-релевантность | Вердикт |
|---|---|---|---|---|---|---|---|---|---|
| 1 | **arm-mem** (bavison) memcpymove-v6l.S, memset-v6l.S, memcmp-v6l.S | **BSD-2** (RPi Foundation + ROOL) | memcpy/mempcpy/memmove, memset, memcmp | A32, ARMv6 (rev); нет v4-only, нет v7-only | 6 в memcpymove, 2 в memcmp (макрос prefetch_distance); в memset 0 (запись) | 8-word ldm + 2×4-word stm (memcpy), 4-word stm (memset), 8-word rev-обработка (memcmp) | GNU, `.arch armv6`/`.object_arch armv4`, `.altmacro`, push/pop, постфикс-условия (ldmcsia), `@`-комменты, `.req` APCS-имён (a1/v1/sl) | **Максимальная**: написан для ARM1176 (Pi 1), aware про write-block/L2-slow-PLD | **ПОРТ №1** |
| 2 | **fastarm** (hglm) new_arm.S (конфиг RPI), arm_asm.S (memcpy_armv5te) | **MIT** (Siamashka 2006-2008 + Hanemaaijer 2013); memcpy-hybrid.S = Linaro BSD-3 | memcpy, memset (+ benchmark-only варианты) | A32; v5TE-совместимо; NEON-варианты — вырезать | 48+33 сайтов (макро), pld-стратегия line_size/prefetch_distance параметризована | 4-word ldm/stm (new_arm.S), 8-word ldm/stm (arm_asm.S memcpy_armv5te/UNALIGNED_MEMCPY) | `.syntax unified`, `.arch armv7a`, `.fpu neon`, `.object_arch armv4`, `.p2align`, `.func/.type`, `asl`-алиас, `[r0 :32]`-hint | Высокая: RPi-конфиг = line 32, prefetch 96, write_align 8; автор мерил именно на Pi | **ПОРТ №2** (memcpy), memset №2 |
| 3 | **Linux** arch/arm/lib copy_template.S + memcpy.S/memmove.S/memset.S | **GPL-2.0-only** | memcpy, memmove, memset (+csumpartialcopy) | A32, UAL c 2019; sbcsne/rsb/add pc,pc,ip; pld-макрос `__LINUX_ARM_ARCH__>=5` | 4×pld в цикле-прологе (28/60/92/124) | 8-word ldm/stm (memcpy), 8-word ldmdb/stmdb (memmove назад), memset: 4×4-word stm (без CALGN) | `.macro/.rept`, kernel-макросы ENTRY/UNWIND/PLD/CALGN — извлекать руками | Высокая как эталон дизайна; CALGN off для нас; кодовая модель ближе всего к Apple-эталону | **СПРАВОЧНИК** (GPL — вендорить нельзя) |
| 4 | **glibc** sysdeps/arm: memcpy.S, memset.S, armv6/strlen.S, armv6t2/memchr.S | **LGPL-2.1+** | memcpy, memmove, memset, strlen(uqsub8), strcpy(uqsub8), memchr (T32-only!), strchr, rawmemchr, strrchr | A32 (memcpy/memset/strlen); armv6t2/memchr — **cbz = только Thumb-2** | memcpy: 4×pld как в Linux; strlen: pld [r0,#64]/[#128] | 8-word ldm/stm; strlen: ldrd 8B/итер | unified, cfi-макросы, `$`-immediate в memset.S, DO_RET | Высокая: memcpy = клон Linux-шаблона; **armv6/strlen.S — единственный зрелый open-source uqsub8-strlen** | СПРАВОЧНИК (LGPL); armv6/strlen.S — кандидат на реставрацию своими словами или отдельное решение владельца |
| 5 | **Bionic donut–GB** libc/arch-arm/bionic: memcpy.S, memset.S, strlen.c, memcmp.S | **Apache-2.0** | memcpy, memset+bzero, strlen, memcmp(ARM9) | A32, divided-синтаксис (ldrcsb, stmmiia), EHABI .fnstart/.pad; pld-макрос PLD(reg,#dist) | memcpy: PLD(r0,0)+PLD(r1,0)+PLD(r1,32) заранее + PLD(r12,#64) в цикле + «cheap ARM9 preload» ldr; memset/strlen: 1-2 pld | 8-word ldm/stm (r4-r11); memset 8-word stm 32B/итер; strlen.c — 8×анролл word-loop | divided+`//`-комменты; `.align` (2^n); макросы из machine/cpu-features.h — заменить на `pld` | Высокая: это то, что реально работало на ARM11-телефонах (HTC Dream/msm7201); pld-дистанции под 64B-линию — перепроверить для 32B | **ПОРТ-кандидат №3** (memcpy/memset); Apache-2.0 — permissive, но нужен атрибут-файл |
| 6 | **NetBSD** 2012-13 (Matt Thomas): strlen_arm.S, strcpy_arm.S, memset_arm.S; 1997: memcpy_arm.S; memcmp.S (Wasabi+ARM) | BSD-2 (NF), BSD-3 (ARM Ltd), **BSD-4** (Wasabi memcmp) | strlen/strnlen, strcpy/strlcpy/strncpy/strcat, memset, memcpy, memmove, memcmp, strcmp, strncmp, strchr, strrchr | A32; v6-пути: uqadd8+mvns+clz+rev (strlen, strcpy); memcpy_arm — v4-совместим, без pld; memcmp — word-выравнивание computed-jump | 0 (memcpy_arm), pld нет почти везде; NEON-варианты отдельно | memcpy_arm: 4-word ldm/stm ×2 (32B/итер); strlen: 1 word/итер | `.include <machine/asm.h>`, ENTRY/END/RET/RCSID, `.L`-лейблы, cfi/fnstart опционально | Средняя: strlen/strcpy — лучший открытый uqadd8-паттерн; memcpy — устаревший 1997 | **ПОРТ-кандидат**: strlen_arm.S, strcpy_arm.S (BSD-2); memcmp.S избегать (BSD-4 Wasabi) или взять ARM Ltd-часть |
| 7 | **Newlib/Picolibc** libc(machine)/arm: strcmp-armv6.S (+armv4/armv4t), memcpy.S(диспетчер), memchr.S, memset-arm.S | **BSD-3** (ARM Ltd) | strcmp (v6/v4/v4t), memcpy (только v7a/v7m asm), memchr, memset (arm/thumb) | strcmp-armv6: ldrd, uadd8, **sel**, uxtb, rev, clz — всё ARMv6 (uxt*/sel/rev = v6) | 0 | ldrd 8B/итер в strcmp | `.arm`, макросы strcmp_epilogue_aligned, arm_asm.h prologue/epilogue (cfi/fnstart через макросы) | Высокая для strcmp; memcpy/memset для нас — нет asm | **ПОРТ-кандидат**: strcmp-armv6.S |
| 8 | **FreeBSD** lib/libc/arm/string | BSD-2/3/**4** | = NetBSD-2003 импорт + strlen (Houchard 2005) | = memcpy_xscale (Woodford): ldr/strd-расписание без ldm/stm, pld каждые 32B | 9 | strd-пары (8B) | как NetBSD | Низкая-средняя: XScale-специфичное расписание write-buffer; дубль NetBSD 2003 | ОТКЛОНИТЬ (дубль; проще смотреть первоисточник в NetBSD) |
| 9 | **libcofi** (simonjhall/copies-and-fills) | **LGPL-2.1** (заимствован misaligned-loop из glibc) | memcpy, memset | A32; unaligned ldr/str в малых размерах (рассчитано на включённый SCTLR.U); pld [r1,#128] | 12 | 8-word ldm, **split 2×4-word ldm / 2×4-word stm** (совет tufty), 32B/итер | GNU, `.func/.global`, `/* */` | **Высокая**: автор работал именно против ARM1176 (Pi), README — концентрат фактов о single-issue ARM11 | **СПРАВОЧНИК** (LGPL, заимствование из glibc) — но README и split-цикл = прямой источник идей |
| 10 | **musl** src/string | MIT | все функции — чистый C | нет asm | — | — | — | Низкая (C-база сравнения) | СПРАВОЧНИК (C-only, подтверждено) |
| 11 | Circle (rsta2) | BSD-3-ish | memcpy/memset — компиляторные | нет | — | — | — | Отсутствует | ОТКЛОНИТЬ |
| 12 | memcpy_armv6m (visenri) | не разбирался глубоко | memcpy | **ARMv6M (Thumb-1)** — не A32 | — | — | — | Нет (не наш ISA) | ОТКЛОНИТЬ |

## 2. Детальные разделы

### 2.1 arm-mem (bavison) — главный кандидат

- Происхождение: https://github.com/bavison/arm-mem, master (tree bf03f0f6901c и ранее; репо создан 2013-01-22, push 2024-03-18 — это опубликованный исходник библиотеки **libarmmem**, поставлявшейся в Raspbian/Arch Linux ARM для Pi 1; преемник libcofi_rpi.so — см. archlinuxarm.org/forum/viewtopic.php?f=31&t=5684, raspberrypi.stackexchange.com/questions/43396/what-does-libcofi-do). Автор Ben Avison (RPi Foundation / RISC OS Open Ltd) — инженер, писавший оптимизации под ARM1176 профессионально.
- Лицензия: **BSD-2-Clause**, шапка каждого файла: «Copyright (c) 2013, Raspberry Pi Foundation / Copyright (c) 2013, RISC OS Open Ltd … Redistributions of source code … 1./2.; Neither the name of the copyright holder … without specific prior written permission». Вендоринг по правилам проекта (BSD-2) — разрешён.
- Файлы: `memcpymove-v6l.S` (memcpy+__mempcpy+memmove из одного кодового тела через макрос `memcpy backwards`), `memset-v6l.S`, `memcmp-v6l.S`; v7l-варианты и `strlen-v7l.S` — для v7 (нам не нужны, но strlen-v7l можно адаптировать, убрав movw/movt). Общий `arm-mem.h` — макросы preload-арифметики (write-block alignment).
- ISA (подсчёт мнемоник v6l-троицы): mov/orr/tst/cmp+условные, ldr/str (+b/h), ldmia/stmia, ldmdb/stmdb (обратный memmove), ldmib, push/pop, rsb, subs/adc (adceqs), **rev** (v6), pld ×6 (+ генерируемые макросами preload_leading_step1/2, preload_trailing, preload_all — до ~13 вызовов `pld` в тексте). Нет v4-only (rsc/swp нет), нет v7-only, нет NEON. Всё A32.
- Цикл memcpy (aligned): `ldmia S!,{8 рег}` → `pld [S, OFF]` → два `stmia D!,{4 рег}` → `subs N,#32`; unaligned: `unaligned_words`-макрос с mov/orr-шифтами, 8 word/итер; размерный диспетчер long/medium/short по prefetch_distance; memmove = тот же файл с `backwards=1`.
- memset: 4-word stmia 16B/итер, без pld (верно: prefetch записи бесполезен), выравнивание до 16.
- memcmp: 8-word через rev/clz-дизамбигуацию? — фактически: word-чтение, rev + подсчёт; pld на оба источника с prefetch_distance*32+16.
- Синтаксис/адаптация на наш тулчейн:
  1. `.section .note.GNU-stack,"",%progbits` — убрать (Linux-guard, под `#ifdef` уже).
  2. `.arch armv6`/`.object_arch armv4` — `.object_arch` в clang IAS не поддержан: удалить строку (или заменить на `.arch armv6` и снять её).
  3. `.altmacro` — clang поддерживает; если нет — развернуть макросы вручную (их немного).
  4. Постфиксные условия `ldmcsia`/`ldmnedb` — при отказе clang переписать в префиксные (`ldmiacs`…; для ldm/stm UAL-форма ставит cond между мнемоникой и суффиксом).
  5. `.req`-алиасы на APCS-имена (a1/a2/a3/a4/v1-v6/sl/ip) — переписать на r-имена (clang знает и те и те; безопаснее r-имена).
  6. `.cfi_*`-директивы — удалить (Mach-O не использует DWARF CFI из asm; clang IAS на Mach-O может ругаться).
  7. `@`-комментарии и `/* */` — clang IAS ок; `#`-immediates ок; `ldr =label` нет (литерал-пулов нет — хорошо); `.func/.type STT_FUNC` — clang поддерживает `.type` только в ELF-режиме? На Mach-O `.type`/`.globl` ок (`.type` игнорируется/ошибка — проверить; при ошибке удалить).
  8. Квадратное выражение `32-2log2cl` в arm-mem.h (строка 75, backwards-ветка preload_leading_step2) — вероятный GNU-ас-специфичный склейка `2*log2cl`; проверить при порте, переписать явно `32-2*log2cl`.
- Известные проблемы: не найдены открытые issue (issues закрыты/отсутствуют); в Raspbian arm-mem имел баг-фиксы вне этого репо (внимание: мастер-ветка 2024 г. — самая свежая версия). Подписи: memcmp в arm-mem возвращает стандартные знаковые разницы; покрыт тестом test.c (author's harness — не запускать у нас без ревизии).
- Релевантность ARM1176: максимальная из всех найденных — код писался целенаправленно под Pi 1 (ARM1176JZF-S, 32 KiB L1, строка 32 B — те же параметры кэша, что у iPhone 3G), с учётом «write-block»-поведения и медленного PLD-попадания в L2 (комментарии preload-макросов).

### 2.2 fastarm (hglm) — memcpy/memset, MIT

- Происхождение: https://github.com/hglm/fastarm (2013-06-02 … 2013-07-21, ~100 коммитов, Harm Hanemaaijer; tree master 5672faadc092d65644187037664bb0d9692c3898). Последний коммит 5672faadc092 «Fix compilation on armv6» (добавил `.arch armv7a`/`.fpu neon` декларации в new_arm.S — т.е. сами инструкции ARMv6-чистые, декларации нужны только NEON-вариантам). Ключевые: 8d6d5c3c «Add new NEON-optimized memcpy», 962fc1c2 «Add missing files memcpy_hybrid…», 4d0c55c1 «Fix bug in NEON+Thumb2 memset» (NEON-часть нам не нужна).
- Наследие: arm_asm.S = Siarhei Siamashka (c) 2006-2008 + Hanemaaijer (MIT); ветка `memcpy_armv5te` происходит от mplayer `fastmem-arm9.S` (garage.maemo.org), что видно из комментария в шапке. `new_arm.S` — «new memcpy» Hanemaaijer 2013 (не-overfetch).
- Лицензия: **MIT** (текст в шапках; LICENSE-файла нет, GitHub license: null — это нормально для этого репо). memcpy-hybrid.S — Linaro **BSD-3** (cortex-strings memcpy_hybrid, (c) 2010-2011 Linaro) — в benchmark-наборе.
- Функции: memcpy (два семейства), memset; только они. strcmp/strlen отсутствуют.
- ISA: new_arm.S (не-NEON путь): mov/orr/bic/rsb/tst/cmp, ldm/stm 4-word (16B/итер), ldrb/strb/strh, pld (по line_size и prefetch_distance), `add pc, pc, r4` computed jump-table для размеров (быстрый путь ≤256), nop-паддинг. arm_asm.S memcpy_armv5te: ldm/stm 8-word (r3-r6,r7,r8,r10,r11), pld с catch-up-дистанцией (r9), UNALIGNED_MEMCPY shift-варианты 1/2/3. NEON (vld1/vst1/vmov) — вырезать секции.
- Параметры RPi-конфига: `memcpy_variant 32, 3, 8, 0` = line_size 32 (строка кэша ARM1176!), prefetch_distance 3 (=96 B), write_align 8 (2-word stm), fast path ≤256 B. `memset_variant write_align 8/32`. Прямо в Makefile: «RPI selects optimizations for the armv6-based Raspberry Pi».
- Синтаксис/адаптация:
  1. Убрать `.fpu neon`, заменить `.arch armv7a` → `.arch armv6` (или удалить), `.object_arch armv4` — удалить (clang).
  2. `THUMB()/ARM()`/`W()`-макросы — выколоть (у нас A32-only; CONFIG_THUMB не определяем).
  3. `asl`-алиас (`orr r3, r3, ip, asl #…`) — clang принимает, но при ошибке заменить на `lsl`.
  4. `[r0 :32]` — alignment-hint в strne (new_arm.S) — clang может не принять; заменить на `[r0]`.
  5. `//`-комментарии — ок через cpp; `.p2align` ок; `.func/.endfunc/.type function` — на Mach-O `.type` может не быть — удалить.
  6. Мелочь-баг: new_arm.S строка внутри `.if EARLY_PREFETCHES == 3`: `pld [ip, #(2 * \line_size)] )` — лишняя скобка (мёртвая ветка для RPi-конфига: EARLY=4); при активации другой конфигурации сломает сборку.
  7. arm_asm.S мелочь: в epilogue малых копий `ldrbge ip, [r0]` — мёртвое чтение из dest (безвредно, но мусор; при порте удалить).
- Релевантность: автор мерил именно на Pi (README: «Try ./benchmark --memcpy al on the Raspberry Pi platform»); comment о preload-стратегии 32 B против 64 B (важно для ARM1176: L2-задержки).
- Известные проблемы: NEON+Thumb2 memset баг был исправлен (4d0c55c1); для нас значимых не найдено.

### 2.3 Linux kernel arch/arm/lib — эталон дизайна (GPL)

- Файлы/история: memcpy.S + copy_template.S (+ memmove.S, memset.S, csumpartialcopy*.S) — см. `.local/vendor_survey/linux/SOURCES.md`. Создание шаблона: **7549423000fc 2005-11-01 Nicolas Pitre «[ARM] 2947/1: copy template with new memcpy/memmove»** (MontaVista; Created Sep 28, 2005; мотивировка в commit message: preempt-safety + производительность, измерения на StrongARM в тексте коммита). 2239aff6ab2b 2008-03-31 — CALGN (включается только для Feroceon). pld-гейтинг: `arch/arm/include/asm/assembler.h`: `#if __LINUX_ARM_ARCH__ >= 5 → PLD(code...) code` — т.е. **все v5TE+ ядра, включая ARMv6/ARM1176, всегда собирались с 4×pld-шаблоном**; «какие версии ядра ввели pld/8-word для ARMv6» → сам шаблон (8-word + PLD) с момента введения (2.6.15-эра), отдельного более позднего «включения pld для v6» нет. UAL-перевод: e44fc38818ed 2019-02-17 Stefan Agner.
- Лицензия: **GPL-2.0-only** (SPDX в каждом файле). Вендорить нельзя — только справочник для собственной реализации.
- ISA: 8-word ldm/stm (r3-r6,r8,r9,ip,lr / +r10 в unaligned), 4×pld (28/60/92/124) в прологе + 1 pld в цикле, `add pc, pc, ip` jump-таблицы хвостовых слов, sbcsne/rsb/cmn, `mov/orr lspull/lspush` (= lsr/lsl-шифты) — всё v4/5TE+ кроме pld. memmove: обратный ldmdb/stmdb 8-word + pld с отрицательными смещениями, overlap-check `subs ip, r0, r1; cmphi r2, ip; bls __memcpy`. memset: Russell King 1995-2000; базовый вариант 4×`stmia {r1,r3,r8,lr}` (64B/итер, без pld), CALGN-вариант 8-word; хвост movs-декодером. r9/r10 сохраняются (stmfd {r5,r6,r8,r9} / {r5,r6,r8-r10}); fp(r11) сохраняется как frame-pointer (2021+).
- Синтаксис/адаптация: извлечение без kernel-заголовков (ENTRY/ENDPROC/UNWIND/PLD/CALGN/W() — расписать руками); `.macro forward_copy_shift` оставить (clang поддерживает `.macro/.rept`); `@`-комменты ок; `.align 5` (2^5=32) совпадает с Apple-семантикой `.align`; `lsl/lsr`-формы UAL уже. r9-использование — заменить на «наши» регистры с учётом Apple ABI (у нас r9 изменяем — совместимо; но шаблон сохраняет r9 — можно не сохранять и выиграть регистр при собственной реализации).
- Известные проблемы: CVE-2020-6096 — это в glibc-клоне (см. 2.4); в ядре — размер size_t, проблема не относилась. unwind-аннотации меняли SP-семантику (ba999a040274) — не наша забота.
- Релевантность: **высшая как справочник** — этот же шаблон лежит в U-Boot/ядре, структурно близок к Apple (8-word + 4×pld вперед + pld в цикле).

### 2.4 glibc sysdeps/arm — клон Linux-шаблона + уникальный armv6/strlen

- memcpy.S (master) = шаблон Питра с cfi-аннотациями, `(C) 2006`; PLD-гейтинг `#if !defined(__ARM_ARCH_2__…4T…5…5T__)` (v5TE+ → pld). Отличия от ядра: ARM_ALWAYS_BX-вариант, push/pop-форма. История: 791de44658c1 2013-03-11 «ARM: Use r10 instead of r9» (наш r9 изменяем — можно вернуть r9 и не сохранять r10); **79a4fa341b8a 2020-07-08 Evgeny Eremin CVE-2020-6096 «fix memcpy and memmove for negative length»** (известный баг: при len как int<0 ветка уходила в огромный цикл; у нас size_t — но при порте проверить входы). memset.S (LGPL, `lsl $8` — `$`-иммедиаты заменить на `#`), armv6/strlen.S (**f5ad94e02ab6 2013-03-07 Richard Henderson «arm: Implement armv6 optimized string routines»**; Wilco fix 538e9e454de7 2014-08-07 для strcpy): ldrd 8B/итер + **uqsub8**-детекция нулей + rev/clz + pld [r0,#64/#128] — единственный зрелый открытый strlen такого рода. armv6t2/memchr.S — uadd8/sel + **cbz (T32-only)** — в A32 не собирается без переписывания.
- Лицензия: **LGPL-2.1+** — справочник; исключение: если владелец проекта решит иначе (правила: «вендорить нельзя без решения владельца»).
- Релевантность: memcpy — дубль ядра (держать как контроль того, как шаблон выглядит с cfi/UAL); strlen — кандидат на «реставрацию»: наш strlen (589 инстр. на n=256) против uqsub8-подхода — структурный выигрыш в 4-8 раз на длинных строках.

### 2.5 Bionic (donut→gingerbread) — то, что работало на ARM11-телефонах

- Файлы: libc/arch-arm/bionic/{memcpy.S, memset.S, strlen.c, memcmp.S}, теги android-1.6_r1 (fde8642fc4), 2.0_r1 (5c3282684), 2.2.1_r2 (916387213), 2.3.7_r1 (3f14ff34dfb). ARMv6-путь memcpy не менялся с 2008; eclair добавил только NEON/ARMv7-вариант (`#if __ARM_ARCH__ == 7 || defined(__ARM_NEON__)`, PREFETCH_DISTANCE 32*4, vld1 128B-цикл — нам не нужен).
- Лицензия: **Apache-2.0** (AOSP-шапки). Permissive, вендорить можно технически; правила проекта вендорят BSD — требуется решение владельца/аттрибуция NOTICE.
- memcpy.S (donut): 3 pld на входе (dst+src+src+32), cache-line (0x1F!) выравнивание dst на 32, main loop `ldmia r1!,{r4-r11}; PLD(r12,#64); stmia r0!,{r4-r11}` + «cheap ARM9 preload» `ldrhi r3,[r12],#32` (чтение как псевдо-prefetch — сработает и на ARM1176, но это РЕАЛЬНОЕ чтение за пределами диапазона при кратных границах — комментарий в коде сам признаёт: SIGSEGV возможен при завышенном len; для iOS с guard-страницами опасно — вырезать при порте); non_congruent-путь: loop8/16/24 — 8-word ldm + orr/mov шифты + 8-word stm, pld [r1,#64]. Комментарии в коде про ARM926/«critical word first» — писали с оглядкой на ARM9/ARM11. Замечание: pld-дистанции 64 B — под линию 64 B (Cortex-A8/A9 эпоха патча); на ARM1176 линия 32 B — при порте пересчитать дистанции (или сравнить оба варианта в Unicorn — это дёшево).
- memset.S: bzero+memset; splat `lsl/lsr`; выравнивание dst до 32; основной цикл 8-word stmia 32B/итер; хвосты movs-декодером. Без pld.
- strlen.c: C+inline-asm; sub 0x01/0x80-магия (`sub t,v,#0x80808080>>7; and; bics`), 8×анролл, pld [s,#64]; работает на v4+; __builtin_prefetch.
- memcmp.S (gb): «Optimized memcmp() for ARM9 … would not be optimal on XScale or ARM11, where more prefetching and use of PLD will be needed» — прямо из шапки; 16B/итер, PLD(r0)/(r1).
- Синтаксис: divided-форма (ldrcsb/strmib/stmmiia/ldmmiia), `//` и `/* */`, `.fnstart/.save/.pad` (EHABI — удалить на Mach-O), `.align` (GNU 2^n), PLD-макрос из machine/cpu-features.h → заменить на буквальный `pld`.
- Релевантность: высокая — единственный набор, реально поставлявшийся на ARM11-устройства (HTC Dream msm7201 = ARM1136-класс); плюс историческая ценность: это одна из веток того же семейства идей, что и Apple-рутина (8-word + pld + cache-line-выравнивание dst).

### 2.6 NetBSD common/lib/libc/arch/arm/string

- Состав и версии — в `.local/vendor_survey/netbsd/SOURCES.md`. Два поколения: (a) 1997 Brinicombe/Carson memcpy_arm.S/memmove (4-word ldm/stm ×2, без pld, до сих пор дефолт для не-XScale); (b) **2012-2013 Matt Thomas** — strlen_arm.S/strcpy_arm.S/memset_arm.S (ARMv6: uqadd8+mvns+clz+rev; v5-пути через #ifdef), memcpy_neon, «naive»-версии, селекторы. memcmp.S — Wasabi 2003 (Steve C. Woodford) + ARM Ltd 2002.
- Лицензии: BSD-2 (NetBSD Foundation) для memcpy_arm/strlen_arm/memset_arm/strcpy_arm — вендорить можно; memcmp.S — **BSD-4 Wasabi (advertising)** + ARM Ltd BSD-3 — по правилам проекта BSD-4 не входит в вендоримый набор (BSD-2/BSD-3) — избегать.
- ISA: strlen_arm.S v6-путь: `ldr r3,[r0],#4; uqadd8 r3,r3,r1(0xfefefefe…); mvns r3,r3; beq loop; rev+clz` — 4 инструкции на слово, без pld. strcpy_arm.S — uqadd8-детекция + word-копии, несколько маршрутов. memset_arm.S — вариант `_ARM_ARCH_DWORD_OK` (strd). memcmp.S — computed jump по выравниванию, word-сравнение, kernel-only hand-scheduled 6-byte compare.
- Синтаксис: `.include <machine/asm.h>`, ENTRY/END/RET/RETc/RCSID — заменить; `.L`-лейблы ок; cfi/fnstart опционально — удалить; APCS `.req`-имён нет (r-имена) — хорошо.
- Известные проблемы: signed-compare баги в strlen/strnlen/strncpy с size_t > 2 ГБ — исправлены в 2023 (f7ef70193971, 93d74239843c, bda49849ce3c); наш truncation-мир (size_t 32-bit) не затрагивается, но брать фиксы не обязательно — исходники trunk уже содержат.
- Релевантность: strlen/strcpy — лучшие открытые uqadd8-реализации (без pld — для кэш-резидентных строк это может быть даже быстрее; pld в цикле на ARM1176 стоит ~4-6 инструкций бюджета). memcpy_arm — устарел (1997), брать не надо.

### 2.7 Newlib / Picolibc — ARM Ltd strcmp-armv6

- strcmp-armv6.S: (c) 2012-2014 ARM Ltd, BSD-3; ldrd (8B/итер), uadd8, **sel**, uxtb, rev, clz; pre-check первого байта (опция STRCMP_NO_PRECHECK); регистры r4-r7 (сохраняются), ip. uxtb/sel/rev/uadd8 — ARMv6-инструкции, ARM1176 поддерживает. Picolibc (main) несёт те же файлы с минимальными правками (11810 vs 11787 байт), шапки совпадают.
- memcpy.S в newlib/picolibc — диспетчер: armv7a/armv7m asm, для остальных memcpy-stub.c (asm для ARMv6 нет). memchr.S — ARM Ltd (12748 в picolibc), просмотрен факт наличия, полный ISA-разбор не делался (не критично).
- Лицензия: **BSD-3 ARM Ltd** — вендорить можно.
- Релевантность: strcmp — прямой кандидат (у нас strcmp 1544 инстр. на n=256 — uadd8/sel-подход даёт word-сравнения).

### 2.8 FreeBSD lib/libc/arm/string

- Полный импорт NetBSD-2003 (см. SOURCES): memcpy.S = memcpy_xscale.S Woodford (без ldm/stm: ручное расписание ldr/strd, pld каждые 32 B, 128B/итер; 46KB — 4 маршрута выравнивания), memset/memmove/bzero — Woodford/Brinicombe, strcmp/strncmp — ARM Ltd 2002, strlen — Houchard 2005 (BSD-2, word + tst-маски). Лицензии как у NetBSD (включая BSD-4 Wasabi).
- Релевантность: XScale-специфичное расписание write-buffer — на ARM1176 малопригодно; дубль NetBSD. ОТКЛОНИТЬ (первоисточник смотреть в NetBSD).

### 2.9 libcofi / copies-and-fills (Simon Hall, 2012)

- https://github.com/simonjhall/copies-and-fills (master, 2012-07…08; «0.13.7313fbe» в AUR-пакете libcofi_rpi-git: pkgdesc «Optimised memcpy/memset implementation for ARM11 used in Raspberry Pi»). Это и есть легендарный libcofi_rpi.so, который LD_PRELOAD-ом заменял glibc-memcpy на Pi 1 (позже заменён arm-mem).
- Лицензия: **LGPL-2.1** — «The inner loop of the misalignment path is derived from the GNU libc ARM port» (README + шапка). Справочник.
- ISA: memcpy: pld [r1]/[#32]/[#64] каскадом на входе; выравнивание dst до 32B; aligned fast_loop: `ldmia {r4-r7}; ldmia {r8-r11}; stmia {r4-r7}; pld [r1,#128]; subs; stmia {r8-r11}` — **split 2×4-word ldm / 2×4-word stm с pld между** (авторский совет «tufty»); mis_1/2/3_loop — 8-word ldm + orr/lsr-шифты, 32B/итер. Малые размеры: `ldr r3,[r1]`/`str` — опирается на hardware-unsigned-unaligned (SCTLR.U на ARM1176; у нас в Unicorn контролируем сами). memset: два stm 2×16B вместо одного 32B (авторские Pi-числа: 1300-1400 против 1000-1100 MB/s; весь libcofi: «up to 680 MB/s» / eff. 339 MB/s — авторские измерения на Pi, не наши).
- Ценность README (концентрат фактов single-issue ARM1176): «Coding with an understanding of single-issue is important»; «Prefetch instructions must be far from the load instruction, as it appears the load/store pipe is busy for a while after a large load instruction is issued»; «copies via VFP were slower at peak by ~25%»; «byte transfers have much worse performance than expected»; «getting the destination 32b aligned gives much greater throughput».

### 2.10 Прочее

- musl — C-only подтверждено (листинг src/string — только .c; MIT). База сравнения алгоритмов, не asm.
- Circle (rsta2) — memcpy/memset компиляторные (lib/string.cpp), lib/memory.cpp — MMU-init; не источник оптимизаций.
- visenri/memcpy_armv6m — ARMv6M/Thumb (RP2040) — не A32, отклонить.
- raspbian glibc-2.13 — стандартный glibc-шаблон (PLD включён сборкой под armv6); ускорение делалось preload-библиотеками (libcofi → arm-mem), не правкой glibc.
- Cortex-strings memcpy_hybrid — живёт в fastarm как memcpy-hybrid.S (Linaro BSD-3), NEON/armv7 — вне нашего ISA.

## 3. Структурное сравнение с Apple-эталоном (203 инструкции, 4× pld, широкие ldm/stm)

Ближе всего по структуре к Apple-рутине:
1. **Linux/glibc copy_template**: 8-word ldm/stm + 4×pld-пролёт + pld в цикле + computed jump хвостов — почти та же анатомия (Apple, вероятно, из той же идеи-школы; MontaVista/Pitre 2005 и Apple libc — современники).
2. **bionic donut memcpy**: 8-word ldm/stm + pld в цикле + выравнивание dst до кэш-линии + 3 pld на входе — та же анатомия, но pld-дистанции 64B.
3. **arm-mem memcpymove-v6l**: 8-word ldm → pld → 2×4-word stm — и параметризованный prefetch_distance; плюс честный memmove из того же тела.
4. **libcofi fast_loop**: split 2×4 ldm / 2×4 stm + pld посередине — минимальный по регистровому давлению вариант (r4-r11 всё равно).
Отличие наших текущих research/memstr_a32.s copy (42/102/342 инстр. на n=64/256/1024) от Apple 32/56/152 — в основном за счёт (а) отсутствия 8-word ldm/stm-цикла с pld-пролётом и (б) более дорогого пролога/эпилога и хвостов; arm-mem/fastarm/bionic дают три независимые точки сравнения в Unicorn.

## 4. Ranked shortlist на ПОРТ (для измерения в Unicorn в раунде 2)

1. **arm-mem memcpymove-v6l.S + memset-v6l.S** (BSD-2, RPi Foundation+ROOL) — написано под ARM1176, 8-word ldm + 2×4 stm + pld-макросы, memmove бесплатно. Правки: убрать `.object_arch`, `.cfi_*`, `.note.GNU-stack`; `.altmacro` проверить; постфикс-условия при необходимости; APCS `.req`→r-имена; expr `32-2log2cl` переписать. Экспортировать как `fa_memcpy`/`fa_memmove`/`fa_memset` (не libc-имена).
2. **fastarm new_arm.S (конфиг RPI: memcpy_variant 32,3,8,0 + memset_variant 8)** (MIT) — параметризованный pld-дизайн, быстрый путь ≤256B, не-overfetch; извлечь только не-NEON макросы. Правки: `.fpu neon`/`.arch armv7a` снять, NEON-ветки удалить, `asl`→`lsl`, `[r0 :32]`→`[r0]`, мёртвую `)`-строку убрать.
3. **bionic donut memcpy.S + memset.S** (Apache-2.0, AOSP 2008) — исторический ARM11-стандарт; убрать «cheap ARM9 preload»-ldr (guard-страницы), пересчитать pld-дистанции 64→32 или оставить как вариант A/B для Unicorn; divided-условия переписать в UAL (clang скорее всего примет, но проверка обязательна); EHABI-директивы удалить.
4. **NetBSD strlen_arm.S + strcpy_arm.S** (BSD-2, Matt Thomas 2012/13) — uqadd8/mvns/clz/rev word-паттерн без pld; заменить machine/asm.h на свои ENTRY/RET; зафиксировать v6-ветку через `_ARM_ARCH_6`→константу.
5. **Newlib/Picolibc strcmp-armv6.S** (BSD-3 ARM Ltd) — ldrd+uadd8+sel+uxtb; из arm_asm.h нужны только prologue/epilogue — заменить на push/pop вручную.

Справочник (обязателен к чтению при порте): Linux/glibc copy_template (GPL/LGPL), libcofi README + split-цикл (LGPL), glibc armv6/strlen.S (LGPL; реставрация uqsub8-strlen своими словами при желании), linaro memcpy-hybrid (BSD-3).

Не вендорить: Wasabi BSD-4 memcmp (NetBSD/FreeBSD), GPL/LGPL-файлы без решения владельца, ARMv6T2/Thumb-only (glibc armv6t2/memchr — cbz), NEON/ARMv7 ветки.

## 5. Замечания по всем кандидатам (сквозные)

- Нигде не встречено ARMv4-only-инструкций (rsc/swp) в кандидатах на порт; pld присутствует в arm-mem/fastarm/bionic/linux/glibc; ldm/stm максимум 8-word; r12(ip) используется как scratch везде (ок по ABI); r9 в linux/glibc/fastarm(arm_asm) — сохраняется (у нас изменяем — при собственной реализации можно освободить регистр); bionic/arm-mem используют r9 как копирующий регистр без сохранения (r9 callee-saved в AAPCS! — для Apple ABI r9 изменяем, для AAPCS-окружения это была бы ошибка; нам ок).
- `.align`-семантика: GNU `.align n` на ARM = 2^n (как Apple `.align n`) — совпадает; `.p2align` эквивалент.
- Литерал-пулы (`ldr =label`/`.ltorg`) встречаются только в glibc armv6/strlen.S (`ldr ip, =0x01010101`) — при порте заменить на movw-эквивалент через orr-сборку или .ltorg-пул; в остальном пулов нет.
- EHABI (.fnstart/.save/.pad) встречается в bionic/fastarm(new_arm через asm_function нет, только arm_asm .func), arm-mem нет (cfi), NetBSD — опционально; на Mach-O удалять.
- `.type/.func/.size` — Mach-O: `.globl` достаточно; `.type` в clang на Mach-O игнорируется с варнингом или ошибкой в зависимости от версии — удалить.
- Про «PLD на L2 может быть slow»: обсуждения — arm-mem (комментарии preload-макросов про write-block), fastarm README (32B против 64B preload-стратегии; «On earlier Cortex A9 models, 32 byte preloads are required»), libcofi README (prefetch далеко от load). ARM1176 L2 (L2 в контроллере памяти Pi — там своя специфика; на iPhone 3G L2 внутри чипа 1270-серии? — вне скоупа desk research; для Unicorn-измерений pld либо работает по модели Unicorn, либо игнорируется — в отчёте помечать, что Unicorn не моделирует pld-задержку достоверно).
- Проверка корректности при порте: у каждого кандидата есть хвосты <4/16/32B и unaligned-пути — гонять через наш valgrind-подобный тест (research/native/tests), а также极端ные n: 0,1,2,3,4,15,16,31,32,64,255,256,4096 и src/dst-выравнивания 0-3.

## 6. Список локальных каталогов

`.local/vendor_survey/{fastarm,linux,glibc,bionic,netbsd,freebsd,newlib,picolibc,musl,rpi}/` — каждый со своим SOURCES.md (URL/коммит/лицензия). Машиночитаемо: `out/research/vendor_survey/memstr_catalog.json` (platform: desk_research_no_measurements).
