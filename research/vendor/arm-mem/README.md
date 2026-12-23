# arm-mem (вендоринг Stage 1.2i-1)

## Происхождение

- Upstream: <https://github.com/bavison/arm-mem> (master; создан 2013-01-22,
  последний push 2024-03-18), автор Ben Avison; RISC OS Open Ltd и
  Raspberry Pi Foundation. Бывшая основа `libarmmem` в Raspbian.
- Использованные файлы (нетронутые оригиналы зеркалируются в
  gitignored `.local/vendor_survey/rpi/arm-mem/`):
  - `memcpymove-v6l.S` — SHA-256 `2e6ad1d9948fa19e…`;
  - `memcmp-v6l.S` (Stage 1.2j-4, [PROGRESS.md](PROGRESS.md)) — SHA-256 `413a87bf9f30122e59f9a5122cfb8ab0824d4745ee25d14879bea86912a1cd0e`
  - `memset-v6l.S` — SHA-256 `251f2fa5bbca46c9…`;
  - `arm-mem.h` — SHA-256 `4e2dbc61b800189c…`
  (полные хеши — `.local/vendor_survey/_analysis/all_hashes.txt`).
- Почему именно arm-mem: единственный из обследованных наборов
  ([memstr_catalog](../vendor_survey/memstr_catalog.md)), написанный
  специально под ARM1176/Raspberry Pi 1 (та же 32-байтовая линия L1, что
  у iPhone 3G); memmove получается из того же тела выбором направления;
  параметризованная дистанция предвыборки.

## Лицензия (BSD-3-Clause)

~~~text
Copyright (c) 2013, Raspberry Pi Foundation
Copyright (c) 2013, RISC OS Open Ltd
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
~~~

Файла LICENSE в репозитории upstream нет; текст из шапок файлов.

## Что попадает в проект

`research/memarm.s` — один файл, портированный под LLVM IAS / Mach-O A32
и наш пайплайн. Символы: `_mem_copy_am` (memcpy), `_mem_move_am`
(memmove, направление выбирается сравнением), `_mem_fill_am` (memset).
mempcpy не переносился (не нужен проекту).

## Список адаптаций (всё, чем порт отличается от оригинала)

1. GNU-подстановка параметров макросов целыми токенами переписана в
   backslash-форму LLVM (в телах макросов и в аргументах вложенных
   вызовов: `unaligned_words \backwards, \align, …`).
2. Комбинированные GNU-мнемоники разобраны: `ldrmib`→`ldrbmi`,
   `ldrcsh`→`ldrhcs`, `strmib`→`strbmi`, `strcsh`→`strhcs`,
   `ldmcsdb`→`ldmdbcs`, `stmcsdb`→`stmdbcs`, `ldmcsia`→`ldmcs`,
   `stmcsia`→`stmcs`, `ldmnedb`→`ldmdbne`, `stmnedb`→`stmdbne`,
   `ldmneia`→`ldmne`, `stmneia`→`stmne`, `adceqs`→`adcseq`.
3. Удалены ELF-директивы: `.cfi_*`, `myfunc`/`.func`/`.endfunc`/`.type`/
   `.size`, `.arch`/`.object_arch`/`.altmacro`, блок `mempcpy`,
   `.note.GNU-stack`-guard.
4. APCS-алиасы (`a1..a4`, `v1..v6`, `sl`, `ip`, `lr`) разрешены в явные
   r-номера и подняты на уровень файла (нумерация `v5..v7` в LLVM
   неоднозначна); алиасы memset переименованы в `FS/FN/FD0..FD3`
   (конфликт с memcpy-набором).
5. **Отклонение от upstream по корректности**: в medium-пути вызов
   `memcpy_leading_15bytes backwards, align` передаёт голый
   неопределённый символ `align` (GNU оценивает как 0 → 8-байтовый
   `ldm` по источнику неизвестного выравнивания — UNPREDICTABLE на
   строгом ARMv6). Порт передаёт литерал `1` (пословные unaligned
   `ldr` — легальны на ARMv6). Цена — до одного лишнего `ldr` на
   8 байт в medium-пути (16 ≤ n < 96).
6. Обход бага GAS `.word 0xE210513C` (= `ands DAT2, D, #15`) сохранён
   дословно (в LLVM декодируется как легальная инструкция).
7. `orr FD0, FD0, lsl #8` (memset, сокращённая GNU-форма) дополнена
   до полной `orr FD0, FD0, FD0, lsl #8`.
8. Символы переименованы под конвенцию проекта; `prefetch_distance`
   оставлен равным upstream (3 = 96 Б).

## Проверка

Guard-матрица `native/tests_memstr.py` (вариант `am` для copy/fill и
`move`-покрытие через `diagnose()` MemoryStringTest): размеры 0–1024,
выравнивания 0–3, границы страниц, canary-байты, callee-saved
r4–r8/r10–r11, ISA-аудит каждой исполненной инструкции, Release и Debug.
Автономный смоук (`out/exp/memrepro/`): 22 размера × 49 пар смещений —
0 расхождений; memmove-перекрытия (fwd/bwd) — 0; page-end — 0 фолтов.
