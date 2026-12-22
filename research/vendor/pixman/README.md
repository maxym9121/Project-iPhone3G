# pixman ARMv6 (вендоринг Stage 1.2i-2)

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

Файлы проекта:

- `research/dspvfp_px.s` — портированный asm (сгенерирован, не править
  руками; 4 функции + весь скелет префетча);
- `research/dspvfp_px.c/.h` — проект-собственные C-референсы с точной
  семантикой pixman (формулы round-to-nearest через 257/256 uxtab16,
  sat8-насыщение, пропуск нулевого src);
- `research/pixman_port/convert_pixman.py` — конвертер (воспроизводит
  .s из `.local/vendor_survey/pixman/`);
- проверки: `diagnostics/DSPTest.c` (C↔A32 в госте, diagnose()==0),
  `native/tests_dsp.py` (`test_pixman_kernels`, guard-матрица +
  `--report`).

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
   в параметрах (op/opm) вместо GNU-склейки букв `op&m&cond&ia`;
   полубайтные/байтные ветки asserts `cond==""` — все достижимые пути
   четырёх функций идут под FLAG_BRANCH_OVER, который выпускает
   условный код безусловно за ветвлениями; форма `stm&cond&db`
   выпущена как `stmdb` (cond всегда пуст на достижимых путях).
6. Комбинированные GNU-мнемоники разобраны: `adceqs`→`adcseq`
   (прецедент — порт arm-mem).
7. Счётчик смещения в цикле over_8888_8888 передаётся как
   `%(PROCESS_OFF)` — принудительное GNU %eval: наш LLVM вычисляет
   `%expr` только в позициях аргументов, `.if`/`ldr` получают уже
   вычисленный литерал.
8. Литеральные пулы (`ldr =imm`, `.ltorg`) сохранены как в upstream —
   наш IAS их поддерживает и помечает data-in-code (это видно
   native/isa.py при аудите).
9. Символы переименованы: `pixman_composite_<op>_asm_armv6` →
   `_dsp_px_<op>`.

## Что перенесено и что нет

- Перенесено: 4 функции захода 1 (см. таблицу) + полный скелет
  `generate_composite_function` (leading/middle/trailing префетч,
  narrow/medium/wide пути, spill line-vars, `.word`-трюк stmdb/ldmia
  для line-saved regs — сохранён как в upstream).
- Не перенесено (заходы далее): остальные 14 из 18 функций
  (`src_8888_8888`, `src_0565_0565`, `src_8_8`, `src_n_*`, `fill_*`,
  `over_8888_n_8888`, `over_n_8_8888`, `over_reverse_n_8888`,
  `over_white_8888_8888_ca`, `over_n_8888_8888_ca(+helper)`,
  `in_reverse_8888_8888`, `over_n_8888`), `pixman-arm-simd-asm-scaled.S`
  (scaled nearest), C-файлы fast-path таблиц (`pixman-arm-simd.c`,
  `pixman-arm.c`), `pixman-arm-common.h` (обёртки pixman API).

## Выясненные предусловия upstream (не баги порта)

- Вызов с width == 0 не поддержан самим upstream-скелетом: в narrow
  пути `preload_line` для случая src_bpp > dst_w_bpp (только
  `src_x888_0565` из наших четырёх) зацикливается. pixman никогда не
  вызывает fast path с пустой строкой; проверяющие оболочки
  (`diagnostics/DSPTest.c`, `native/tests_dsp.py`) пропускают w==0
  только для этого ядра.
- Загрузки/сохранения dst в 32-битных форматах опираются на
  ARMv6-разрешённые невыровненные word-доступы (как и upstream);
  src 0565 в невыровненных путях читается `ldrh` (ARMv6 поддерживает
  невыровненный halfword).

## Метрология

Счётчики — кодовые хуки Unicorn ARM1176 (`native/tests_dsp.py
--report` → `out/research/dsp.json`), НЕ такты и НЕ измерения на
устройстве; ПК-числа — отдельная категория. Upstream-заявления о
Mpix/s — из коммит-сообщений авторов (RPi1), не воспроизводились нами.
