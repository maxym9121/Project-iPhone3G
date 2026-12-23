# pixman ARMv6 (вендоринг Stage 1.2i-2 + 1.2j-2)

## Происхождение

- Upstream: <https://github.com/aseprite/pixman> — зеркало
  <https://gitlab.freedesktop.org/pixman/pixman>; проект pixman
  (<https://www.pixman.org>).
- Файлы-источники (нетронутые оригиналы в gitignored
  `.local/vendor_survey/pixman/`, хеши — `SOURCES.md` там же):
  - `pixman-arm-simd-asm.S` — SHA-256 `83433543f31d5303ff2df6a7d3802c8df9fde70d0fb32d7db10116d0105a2bf7`;
  - `pixman-arm-simd-asm.h` — SHA-256 `b51b075ca6ad6e936b81dc00a70c15c09585ba8421d3dec7a30d846731d9de37`;
  - `pixman-arm-asm.h` — SHA-256 `fd886363f34f6c8c2ce2ab11f822da7fef7f72431ddfdbd7cbda92f6efd8f7ea`;
  - `COPYING` (MIT, полный текст ниже) — SHA-256 `fac9270f0987b96ff4533fca3548c633e02083cbba4a0172a3b149b2e4019793`.
- Файл `pixman-arm-simd-asm.S` — актуальное имя исторического
  `pixman-armv6.S` (Siarhei Siamashka, 2010; переработан Ben Avison,
  RISC OS Open / Raspberry Pi Foundation, 2012–2015 в серию коммитов
  9eb6889 / 91f32ce / ab587b4 / 4ad769c / 4ee85b0). Заявления о
  производительности в коммитах — бенчмарки авторов на Raspberry Pi 1
  (ARM1176JZF-S @700MHz), не наши измерения.
- Выбор: единственный открытый набор 18 функций композитинга на ARMv6
  media-инструкциях (uqadd8/sel/uxtab16/pkhbt/mla…) со скелетом
  `generate_composite_function` — 3-фазный pld-префетч по строкам
  (leading/middle/trailing), pixld/pixst-чанки 1–16 байт; тот же класс
  задач и тот же профиль ISA, что перепись WebCore (Stage 1.2h).
  Детали — `research/vendor_survey/codec_catalog.md` §2.1, план §6.

## Лицензия (MIT)

`COPYING` upstream — общий текст MIT («agreed upon by most
contributors»); портированные файлы несут собственные шапки, цитата
шапки `pixman-arm-simd-asm.S`/`.h` дословно:

> Copyright © 2012 Raspberry Pi Foundation
> Copyright © 2012 RISC OS Open Ltd
>
> Permission to use, copy, modify, distribute, and sell this software and its
> documentation for any purpose is hereby granted without fee, provided that
> the above copyright notice appear in all copies and that both that
> copyright notice and this permission notice appear in supporting
> documentation, and that the name of the copyright holders not be used in
> advertising or publicity pertaining to distribution of the software without
> specific, written prior permission.  The copyright holders make no
> representations about the suitability of this software for any purpose.  It
> is provided "as is" without express or implied warranty.
>
> THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
> SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
> FITNESS, IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY
> SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
> WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN
> AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
> OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS
> SOFTWARE.

Шапка `pixman-arm-asm.h` дополнительно несёт «Copyright © 2008 Mozilla
Corporation / © 2010 Nokia Corporation» (тот же MIT-стиль). Автор .S/.h:
Ben Avison (bavison@riscosopen.org). Тексты шапок сохранены и в
сгенерированном `research/dspvfp_px.s` (блок Provenance).

## Что попадает в проект

Заход 1 — 4 функции из плана каталога §6.5, все присутствуют в
upstream (замена не потребовалась):

| функция | формат src → dst | символ | смысл |
|---|---|---|---|
| `src_0565_8888` | r5g6b5 → a8r8g8b8 | `_dsp_px_src_0565_8888` | RGB565→ARGB, репликация бит каналов, A=0xFF (аналог `dsp_rgb565`) |
| `src_x888_0565` | x8r8g8b8 → r5g6b5 | `_dsp_px_src_x888_0565` | ARGB→RGB565, усечение каналов, A отброшен |
| `add_8_8` | a8 → a8 | `_dsp_px_add_8_8` | dst = sat8(dst+src), read-modify-write (профиль `dsp_sat8`) |
| `over_8888_8888` | a8r8g8b8 → a8r8g8b8 | `_dsp_px_over_8888_8888` | premultiplied OVER: dst = sat8(src + mul255(dst, 255−a_src)), нулевой src — пропуск |

Заход 2 (Stage 1.2j-2) — остальные 14 из 18; семантика каждого
C-референса сверена построчно с upstream (`pixman-combine32.c`,
`pixman-fast-path.c` релиза 0.40.0):

| функция | формат | символ | смысл |
|---|---|---|---|
| `src_8888_8888` | 8888 → 8888 | `_dsp_px_src_8888_8888` | копия (blt) |
| `src_0565_0565` | 0565 → 0565 | `_dsp_px_src_0565_0565` | копия |
| `src_8_8` | a8 → a8 | `_dsp_px_src_8_8` | копия |
| `src_n_8888/0565/8` | solid → 8888/0565/a8 | `_dsp_px_src_n_*` | заливки (5-й аргумент — значение цвета) |
| `src_x888_8888` | x888 → 8888 | `_dsp_px_src_x888_8888` | копия с A=0xFF |
| `over_8888_n_8888` | 8888 × solid-mask → 8888 | `_dsp_px_over_8888_n_8888` | OVER с маской-цветом: se=mul(src,m), dst=sat8(se+mul(dst,255−mul(a_src,m))) |
| `over_n_8_8888` | solid × a8-mask → 8888 | `_dsp_px_over_n_8_8888` | solid через 8-битную маску (повсюду в UI) |
| `over_reverse_n_8888` | solid OVER_REVERSE → 8888 | `_dsp_px_over_reverse_n_8888` | dst = sat8(dst + mul(src, 255−a_dst)) |
| `over_white_8888_8888_ca` | white × ca-mask → 8888 | `_dsp_px_over_white_8888_8888_ca` | per-lane sat8(mask+mul(dst,255−mask)) |
| `over_n_8888_8888_ca` | solid × ca-mask → 8888 | `_dsp_px_over_n_8888_8888_ca` (+`_helper`) | full ca-blend; вход — 12-байтный диспетчер: color==−1 → хвостовой переход в over_white |
| `in_reverse_8888_8888` | 8888 IN_REVERSE → 8888 | `_dsp_px_in_reverse_8888_8888` | dst = mul(dst, a_src), читаются только альфа-байты src |
| `over_n_8888` | solid OVER → 8888 | `_dsp_px_over_n_8888` | dst = sat8(src + mul(dst, 255−a_src)) |

Плюс 4 копии `*_nopl` (over_8888_8888, over_n_8_8888,
over_reverse_n_8888, over_n_8888) с prefetch_distance=0
(PREFETCH_TYPE_NONE) — варианты без pld для физического бенчмарка
Stage 1.3; Unicorn не моделирует кеш ARM1176, поэтому выбор варианта
по числу хуков сознательно не делается.

Файлы проекта:

- `research/dspvfp_px.s` — портированный asm (сгенерирован, не править
  руками; все 18 функций + 4 `_nopl` + весь скелет префетча);
- `research/dspvfp_px.c/.h` — проект-собственные C-референсы с точной
  семантикой pixman (формулы round-to-nearest через 257/256 uxtab16,
  sat8-насыщение, правила нулевых пикселей; для захода 2 — ветвно-свободные
  формулы там, где upstream-шорткаты являются точными тождествами
  mul_round(x,255)=x, mul_round(x,0)=0, что доказано и проверено guard'ами);
- `research/pixman_port/convert_pixman.py` — конвертер (воспроизводит
  .s из `.local/vendor_survey/pixman/`; повторный прогон байт-в-байт);
- `research/pixman_port/media_profile.py` — статическая перепись
  media-инструкций собранных ядер против тел upstream-макросов с гейтом
  (равенство множеств без pld + закреплённый профиль over_8888_8888 из 1.2i-2);
- проверки: `diagnostics/DSPTest.c` (C↔A32 в госте, diagnose()==0),
  `native/tests_dsp.py` (`test_pixman_kernels`, guard-матрица +
  `--report` с параметром `--report-dir`; дефолт — прежний
  `out/research`).

## Список адаптаций (всё, чем порт отличается от оригинала)

1. Три GNU-as исходника (`.S` + два `.h`) слиты в один файл; C
   препроцессор удалён: `#ifdef __ELF__` разрешён в «нет» (выкинуты
   `.hidden`/`.type`; `.global` оставлен), блок `.note.GNU-stack`
   выкинут, `DEBUG_PARAMS` выключен, `#define IS_END_OF_GROUP`
   подставлен в единственное место использования.
2. ELF-директивы `.func`/`.endfunc` выкинуты; `.arch armv6`,
   `.object_arch armv4`, `.altmacro` семантика перенесена: `.arch`/
   `.object_arch` не нужны (цель задаётся `-mcpu=arm1176jzf-s`),
   `.altmacro` сохранён.
3. GNU-подстановка параметров целыми токенами переписана в
   backslash-форму LLVM (в телах макросов и в аргументах вложенных
   вызовов); `&`-склейка (`WK&reg1`, `uqadd8&cond`) заменена на
   `WK\reg1`, `uqadd8\cond` — форма `\&name` нашим LLVM 15 не
   поддерживается (проверено, out/exp/pixprobe).
4. Имена .irp-итераторов сделаны явными (`\SAVED_REG`): LLVM не
   подставляет их голыми токенами даже под `.altmacro`.
5. `pixldst`/`pixld`/`pixst`/`pixst_baseupdated` несут целые мнемоники
   в параметрах (op/opm) вместо GNU-склейки букв `op&m&cond&ia`.
   Заход 2: условные формы выпущены по-настоящему — `ldmia{cond}`/
   `stmia{cond}` (современная форма LLVM; GNU-склейка `ldm{cond}ia`
   вроде `ldmnedb` отвергается — разобрана в `ldmdbne`) и
   `ldrb{cond}`/`strh{cond}`/`strb{cond}` — их требуют blit-функции
   (`FLAG_COND_EXEC` у src_8888_8888/src_0565_0565/src_8_8) и
   narrow-пути 0565/8-байтных dst. Asserts `cond==""` остались только
   на `stmdb`-путях `pixst_baseupdated`: каждое FLAG_DST_READWRITE
   ядро upstream идёт под FLAG_BRANCH_OVER, где условный код выпускается
   безусловно за ветвлениями.
6. Комбинированные GNU-мнемоники разобраны: `adceqs`→`adcseq`,
   `ldmnedb`→`ldmdbne` (прецедент — порт arm-mem).
7. Счётчик смещения в цикле over_8888_8888 передаётся как
   `%(PROCESS_OFF)` — принудительное GNU %eval: наш LLVM вычисляет
   `%expr` только в позициях аргументов, `.if`/`ldr` получают уже
   вычисленный литерал.
8. Литеральные пулы (`ldr =imm`, `.ltorg`) сохранены как в upstream —
   наш IAS их поддерживает и помечает data-in-code (это видно
   native/isa.py при аудите); `.ltorg` внутри `over_n_8_8888_newline`
   работает так же.
9. Символы переименованы: `pixman_composite_<op>_asm_armv6` →
   `_dsp_px_<op>`; тело over_n_8888_8888_ca генерируется как
   `_dsp_px_over_n_8888_8888_ca_helper`, а 12-байтный диспетчер
   upstream (`ldr ip,[sp]; cmp ip,#-1; beq over_white`) воспроизведён
   над ним дословно с символа `_dsp_px_over_n_8888_8888_ca`.
10. Вызовы `generate_composite_function` нормализованы (аргументы через
    запятые, комментарии сняты) — у upstream для src_n_*/over-группы
    запятые пропущены; наборы макросов каждой функции заданы явными
    списками (префиксный фильтр захода 1 не различает
    `over_n_8888`/`over_n_8888_8888_ca`).
11. 4 копии `*_nopl` — те же макросы, prefetch_distance=0.

## Что перенесено и что нет

- Перенесено: все 18 функций (4 захода 1 + 14 захода 2, см. таблицы)
  + полный скелет `generate_composite_function` (leading/middle/trailing
  префетч, narrow/medium/wide пути, spill line-vars, `.word`-трюк
  stmdb/ldmia для line-saved regs — сохранён как в upstream).
- Не перенесено: `pixman-arm-simd-asm-scaled.S` (scaled nearest),
  C-файлы fast-path таблиц (`pixman-arm-simd.c`, `pixman-arm.c`),
  `pixman-arm-common.h` (обёртки pixman API) — C-таблицы не нужны:
  вызовы ядер идут напрямую по контракту скелета.

## Выясненные предусловия upstream (не баги порта)

- Вызов с width == 0 не поддержан самим upstream-скелетом: в narrow
  пути `preload_line` для случая src_bpp > dst_w_bpp зацикливается.
  Проверка по всем 18: условию src_bpp > dst_w_bpp удовлетворяет
  ТОЛЬКО `src_x888_0565` (32→16); у остальных либо src_bpp ≤ dst_w_bpp
  (ветка «1–2 кэш-линии» завершается), либо канал пуст (src_bpp=0 у
  solid-ядер, mask_bpp=0). Для fill-ядер (src_n_*, prefetch_distance=0)
  префетча нет вовсе. pixman никогда не вызывает fast path с пустой
  строкой; проверяющие оболочки (`diagnostics/DSPTest.c`,
  `native/tests_dsp.py`) пропускают w==0 только для `src_x888_0565`,
  всем остальным — включая `over_n_8888_8888_ca` (mask 32 = dst 32) и
  `in_reverse_8888_8888` — подают w==0 в guard-матрице.
- Вход, выход и маска выровнены по размеру пикселя. Сдвиг строки на один
  пиксель сохраняет это свойство. Несколько путей используют LDM/STM,
  поэтому прохождение в Unicorn со сдвигом на байт у 32-битного пикселя
  не гарантирует корректности на ARM1176. Произвольный сдвиг на байт
  проверяется отдельно в C. Высота положительна, шаг строки ≥ ширины.
- `over_n_8888_8888_ca` читает 5-й аргумент ([sp]) ещё до пролога
  скелета — это значение solid-цвета по контракту pixman; высота стека
  (ARGS_STACK_OFFSET 36 + пуш констант 16 + резерв WK0 4 + spill) —
  upstream-арифметика, сохранена как есть.

## Метрология

Счётчики — кодовые хуки Unicorn ARM1176 (`native/tests_dsp.py
--report`; с 1.2j-2 путь отчёта задаётся `--report-dir`, дефолт —
`out/research/dsp.json`), НЕ такты и НЕ измерения на устройстве;
ПК-числа — отдельная категория. Upstream-заявления о Mpix/s — из
коммит-сообщений авторов (RPi1), не воспроизводились нами.

### Проверка после восстановления 1.2j-2

Из корня в PowerShell после `native/setup.py` выполнить

```powershell
$env:PYTHONPATH=(Resolve-Path .local/runtime).Path
& ~/miniconda3/python.exe research/pixman_port/check_host.py
& ~/miniconda3/python.exe native/tests_dsp.py --report
& ~/miniconda3/python.exe -I research/pixman_port/convert_pixman.py --check
& ~/miniconda3/python.exe research/pixman_port/media_profile.py
```

Для двух последних команд нужны три оригинала .S/.h из раздела
«Происхождение» в `.local/vendor_survey/pixman/` с указанными SHA-256.
Сборка, матрица и тест GCC используют файлы репозитория без этих оригиналов.
Конвертер проверяет хеши, сохраняет полные лицензионные шапки и
генерирует UTF-8 с LF. Флаг `--check` сверяет байты без записи.
В перепись теперь входит тело CA за диспетчером из трёх инструкций,
а у четырёх вариантов без префетча проверяется ноль PLD при сохранении
количества каждой media-инструкции. Наличие тех же мнемоник лишь
проверяет перенос. Результаты дополнительно сверяются с моделью Python.

На ПК GCC `-Os` прошёл 792 сравнения с моделью с канарейками вокруг
трёх буферов и независимыми шагами строк. Для ARMv6 на ПК проверены
Release и Debug, включая `diagnose()` с четырьмя `_nopl` и повторные
сборки DEB. Матрица Unicorn (3291 вызов Pixman на профиль)
контролирует границы каждой строки,
включая запрет чтения padding, сохранность ABI, край страницы,
запись на месте и четыре варианта без PLD. Исправлено сравнение
на месте с отдельным источником в DSPTest. В старом отчёте метки
aligned и shifted у ряда ядер обозначали одинаковые адреса. Теперь
aligned начинается на границе страницы, shifted сдвигает каждый
активный буфер на один его пиксель.

### Сравнение на ПК в Unicorn ARM1176

Одна выровненная строка 256 пикселей, сборка Release. В парах слева
проектный C `-Os`, справа A32. Код — расстояние в байтах между символами
Mach-O с возможными пулами литералов, у CA включён диспетчер.

| Ядро | Хуки кода | Прочитано данных, Б | Записано данных, Б | Чтения стека | Код, Б |
|---|---:|---:|---:|---:|---:|
| src_8888_8888 | 3353 / 271 | 1024 / 1024 | 1024 / 1024 | 11 / 13 | 152 / 552 |
| over_8888_8888 | 16929 / 3792 | 2048 / 3072 | 1024 / 1024 | 15 / 14 | 252 / 3188 |
| over_n_8_8888 | 19754 / 5112 | 1280 / 1280 | 1024 / 1024 | 786 / 16 | 284 / 14780 |
| over_n_8888_8888_ca | 25900 / 9951 | 2048 / 2048 | 1024 / 1024 | 787 / 1041 | 328 / 10040 |

У копирования при сдвиге A32 меняется с 271 до 290 хуков. Для 16
пикселей изменение заметнее, с 53 до 67. У A8-маски сокращены
обращения к стеку, однако развертка занимает почти 15 КБ. У CA,
наоборот, больше чтений стека. Полный размер функции не равен
размеру горячего пути. Включать все специализации сразу в приложение
без проверки давления на кеш инструкций преждевременно.

`media_profile.py` отдельно сравнивает OVER на 320 пикселях. В обоих
случаях ниже ровно половина источника прозрачна, остальные пиксели
непрозрачны. Серии — две половины строки, чередование — через пиксель.

| Шаблон | Хуки C / A32 / без PLD | Чтение A32, Б | Запись A32, Б |
|---|---:|---:|---:|
| Серии | 12833 / 2768 / 2637 | 3200 | 640 |
| Чередование | 12833 / 4728 / 4597 | 3840 | 1280 |

Ветвь пропуска прозрачного блока экономит записи только для целых
пустых групп. У полностью прозрачной строки A32 читает 2560 Б против
1280 Б в C при нуле записей в обоих случаях. Два варианта A32 имеют
одинаковые счётчики данных в этих опытах. Выбор PLD остаётся открытым.
На iPhone1,2 нужны повторные замеры обоих вариантов для узких строк
и 320 пикселей, выровненных и сдвинутых буферов, серий и чередования,
повторного использования строки и обхода большого изображения. Время,
промахи кеша и цена переходов из хуков не выводятся.
