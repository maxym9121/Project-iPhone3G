# LZ4 1.10.0

Yann Collet, BSD-2-Clause: [LICENSE](LICENSE). Исходная ревизия:
[`ebb370ca83af193212df4dcbadcc5d87bc0de2f0`](https://github.com/lz4/lz4/tree/ebb370ca83af193212df4dcbadcc5d87bc0de2f0)
(тег `v1.10.0`).

SHA-256 оригинальных файлов до локальных изменений:

- `lz4.c`: `9396f7de527bc8435de9c7569fb7998e56545a84b4f3c2d808c0235c01774539`
- `lz4.h`: `26b82efc53d1570f3b54eef02e9c4764c1ad374ff03cac04e2ced5ea4d4c552f`
- `lz4hc.c`: `126cafafdb91767e6e55238298a910903851b35b2cee27ce80ae2280469ee232`
- `lz4hc.h`: `e43824e8a9ba16f54100c4ccbccfa5782a858ca9ab83c48aac303fea3e76e21e`

Локальных изменений в исходниках нет. Вместо правок используются флаги
сборки: `-DLZ4_FREESTANDING=1` (внутренние копии вместо `string.h`) и
`-DLZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION=1` (без `stdlib.h`;
блочные `LZ4_compress_default`/`LZ4_decompress_safe` выделения памяти не
выполняют, память под состояние даёт вызывающий; HC-вариант в freestanding
сборку не входит). `lz4file.h` не вендорится — файловое потоковое API не
используется. На хосте сборка без этих флагов.
Границы запросов (размеры, буферы, `LZ4_compressBound`) наложены вызывающим
кодом в `diagnostics/LZ4Test.c` и `research/lz4_bench.c`; алгоритм не менялся.

Исходный текст лицензии сохранён в заголовках `lz4.c`/`lz4.h` и в `LICENSE`.
Диагностический DEB включает уведомление в
`usr/share/doc/local.legacy.lz4test/copyright`; при отдельном распространении
хостового бинарника приложить `LICENSE`.
