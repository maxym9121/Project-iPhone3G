# IJG libjpeg 9f (JPEG decoder/encoder)

Independent JPEG Group, IJG-лицензия (permissive, FSF/OSI-признанная):
[LICENSE](LICENSE) — дословная выписка из [IJG-README](IJG-README)
(полный апстрим README сохранён рядом; условие (1) лицензии — «README must
be included» — выполняется именно им).

Источник: официальный архив `https://www.ijg.org/files/jpegsrc.v9f.tar.gz`,
SHA-256
`04705c110cb2469caa79fb71fba3d7bf834914706e9641a4589485c1f832565b`
(release 9f of 14-Jan-2024; загрузка и проверка хешей — см.
`../../.local/vendor_survey/ijg-jpeg/SOURCES.md` — из git-дерева каталог
`.local` недоступен, файл приложен в отчёте Stage 1.2j-3 и лежит в
локальном недоверенном каталоге загрузок).

Выбор источника (сравнение по критериям этапа): jpeg-9f против jpeg-6b —
у 6b есть scaled DCT 1/2,1/4,1/8 (DCT_scaled_size) и построчный
jpeg_read_scanlines, но 6b не поддерживается с 1998 года (десятки
накопленных исправлений декодера недоступны), у 9f — общий механизм
scale_num/scale_denom с настоящими scaled-IDCT (быстрее scaled-декод),
актуальные исправления и тот же пермиссивный статус. Цена выбора —
больший __text (9-я серия тащит 12x12/16x16 IDCT для block_size 12/16 и
арифметическое декодирование, всё мёртвым грузом линкуется — честно
зафиксировано ниже). Не вендорились libjpeg-turbo (SIMD = только NEON,
ARMv6-путей нет — codec_catalog.md §2.5) и stb_image (фолбэк не
понадобился).

## Что вендорено (без единого изменения)

50 файлов: полный декодерный набор (`jd*.c`, `jerror.c`, `jcomapi.c`,
`jutils.c`, `jmemmgr.c`, `jidct*.c`, `jquant*.c`, `jaricom.c`, включая
`jdarith.c` — арифметическое декодирование включено по умолчанию
jmorecfg.h), энкодерный набор для хостового генератора корпуса (`jc*.c`,
`jfdct*.c`, `jdatadst.c`), все используемые заголовки (`jpeglib.h`,
`jpegint.h`, `jmorecfg.h`, `jerror.h`, `jdct.h`, `jmemsys.h`, `jinclude.h`,
`jversion.h`, `jconfig.cfg` как справочный шаблон). Полные SHA-256 каждого
файла перечислены ниже; любой чек-суммный расход — сигнал постороннего
изменения.

НЕ вендорены (осознанно, вместо них — внешние шимы/замены на уровне
манифеста сборки; файлы не изменялись и не переносились):

- `jmemnobs.c` — менеджер памяти заменён на `research/jpeg_mempool.c`
  (статическая арена с watermark);
- `jdcolor.c` — цветовой конвертер заменён на `research/jpeg_colorout.c`
  (RGB565/RGB888/RGBA8888/GRAY-выходы; jdcolor остался в каталоге
  загрузок для справки);
- `jdatasrc.c` — memory-source заменён на `research/jpeg_srcmem.c`
  (в jdatasrc living jpeg_stdio_src тянет fread/fseek);
- приложения/CLI (`cjpeg.c`, `djpeg.c`, `jpegtran.c`, `rdjpgcom.c`,
  `wrjpgcom.c`, `example.c`, `transupp.*`, `cdjpeg.*`, rd*/wr* форматы) —
  не нужны.

## Адаптации — ВСЕ снаружи вендоренных файлов

Ни один вендоренный байт не изменён. Вся адаптация — флаги сборки,
конфиг-заголовки и внешние модули (паттерн research/vendor/lz4):

- `research/jpeg_fscompat/jconfig.h` — freestanding-конфиг (версия ABI 90;
  HAVE_STDDEF/STDLIB → fscompat-шимы; `NO_GETENV` — jmemmgr не тянет
  getenv/sscanf; на MinGW-хосте — блок boolean/HAVE_BOOLEAN как в
  jconfig.cfg);
- `research/jpeg_fscompat/{stddef,stdio,string,stdlib}.h` — минимальные
  заголовки для гостя (`-nostdinc`), на хосте — `#include_next` до
  настоящих; stdio-шим: FILE/stderr/fprintf/sprintf декларации, stdlib —
  `exit→jpeg_fs_exit`; string — memcpy/memset/memmove/memcmp/strncpy
  (определения: research/memstd.c — без изменений, и
  research/jpeg_fs_stdio.c для strncpy);
- `research/jpeg_mempool.c` — jmemsys-хуки поверх статической арены
  (JPEG_POOL_BYTES; bump-аллокатор, watermark-метка пиковой памяти,
  backing store запрещён ERREXIT-ом как в jmemnobs);
- `research/jpeg_colorout.c` — `jinit_color_deconverter()`: ITU-R BT.601
  фиксированной точкой (таблицы Cb/Cr без умножений во внутреннем цикле,
  клампинг через штатный sample_range_limit), выходы RGB565 (упакованный
  LE-halfword, байтовые стора — выравнивание), RGB888, RGBA8888 (opaque),
  GRAY ( luminance-only путь библиотеки, хрома не декодируется);
  формат выбирается `jpeg_out_set_format()` до start_decompress,
  `out_color_space=JCS_UNKNOWN` держит декодер в общем (не merged)
  конвейере;
- `research/jpeg_srcmem.c` — memory data source (синтетический EOI на
  исчерпании — усечённый поток даёт диагностируемый мусор/ошибку, не
  зависание);
- `research/jpeg_sjlj.{h,s}` — мини setjmp/longjmp A32 Mach-O (jmp_buf:
  r4–r11, sp, lr — 10 слов; `returns_twice`-декларация; сиг-вариант не
  нужен); хост-бенч использует штатный setjmp через JPEG_HOST_SETJMP;
- `research/jpeg_fs_stdio.c` — гостевой сток jerror.c: stderr/fprintf
  (последнее сообщение в статическом буфере, диагностика — по
  `err->msg_code`), jpeg_fs_exit (никогда не возвращается), strncpy;
- `research/jpeg_decode.c` — ЕДИНАЯ последовательность декодирования для
  гостя и хост-бенча (dct_method=JDCT_ISLOW, scale 1/denom, полосный
  вывод ≤max_rows строк, CRC32 со потоком, watermark после destroy);
- `research/jpeg_softfloat.s` — три VFPv2-хелпера (`__muldf3`,
  `__truncdfsf2`, `__floatunsidf`) из мёртвой JDCT_FLOAT-ветки jddctmgr
  (DCT_FLOAT_SUPPORTED жёстко определён в jmorecfg.h); на runtime не
  вызываются;
- `research/gen_jpeg_guest.py` + `research/jpeg_gen/*.s` — гостевые
  объекты декодерного набора. Причина и механика: аудит ISA
  (native/isa.py, общий файл вне зоны этапа) запрещает мнемонику `blx`,
  а AAPCS-непрямые вызовы (libjpeg построен на таблицах методов:
  `mem->alloc_small`, `entropy->...`) компилируются в `blx reg` на любом
  ARMv5T+ таргете — 380 штук в бинарнике при прямой сборке .c. `blx reg`
  архитектурно легален на ARM1176 (ARMv5T+), но пока политика аудита не
  менялась, декодерный набор компилируется этой же цепочкой clang под
  `-mcpu=arm7tdmi` (codegen v4t: `mov lr,pc` + `bx reg` + филлер, без
  Thumb и без blx; подмножество ARMv6) и входит в гостевой манифест
  готовыми `.s` из `jpeg_gen/`. Вендоренные .c читаются скриптом только
  на чтение — провенанс по построению. Файлы без `blx` в кодогенерации
  (jaricom.c, jutils.c, jidctflt.c, jidctfst.c, jidctint.c,
  jpeg_decode.c, jpeg_fs_stdio.c) остаются обычными `.c`. Перегенерация:
  `python research/gen_jpeg_guest.py`.

Гостевой манифест-запись (диагностика `JpegTest`, интегрируется главным
агентом в diagnostics/projects.json; рабочая копия для разработки —
`out/exp/j3_jpeg/projects.json`):

```json
"JpegTest": {
  "kind": "console",
  "sources": ["runner.c", "JpegTest.c",
    "jaricom.c-подмножество: ../research/vendor/jpeg/{jaricom,jutils,jidctflt,jidctfst,jidctint}.c",
    "../research/jpeg_gen/{jcomapi,jerror,jmemmgr,jdapimin,jdapistd,jdarith,jdcoefct,jddctmgr,jdhuff,jdinput,jdmainct,jdmarker,jdmaster,jdmerge,jdpostct,jdsample,jquant1,jquant2,jpeg_mempool,jpeg_colorout,jpeg_srcmem}.s",
    "../research/jpeg_decode.c", "../research/jpeg_fs_stdio.c",
    "../research/jpeg_sjlj.s", "../research/jpeg_softfloat.s",
    "../research/memstd.c", "../research/divstd.c"],
  "libs": [],
  "defines": ["JPEG_FREESTANDING=1", "JPEG_POOL_BYTES=262144"],
  "include_dirs": ["../research/jpeg_fscompat", "../research",
                   "../research/vendor/jpeg"],
  "no_builtin_sources": ["../research/memstd.c", "../research/divstd.c"],
  "copyright": "../research/vendor/jpeg/LICENSE"
}
```

(пути в рабочей копии — `../../../research/...` от out/exp/j3_jpeg; при
возврате на прямую сборку .c — если аудит когда-нибудь разрешит `blx` —
заменить блок `jpeg_gen/*.s` на соответствующие `vendor/jpeg/*.c`.)

## Границы и ограничения (честно)

- ARMv6-специфики в коде libjpeg НЕТ: IJG 9f — чистый портируемый C,
  SIMD-путей не имеет вовсе (в отличие от turbo). Ассемблер этапа —
  только собственные jpeg_sjlj.s и jpeg_softfloat.s.
- Декодер и энкодер обмениваются через файл-формат; энкодер нужен
  только хост-генератору корпуса, в гостевой билд не входит.
- Whole-image coefficient arrays (progressive/multi-scan) живут в арене:
  память progressive = O(кадр коэффициентов) против O(полосы) у baseline
  — измерено и зафиксировано в отчёте (хост: 0.07 МБ против 0.5 МБ на
  320×240; 19 против 72–108 МБ на 4000×3000).
- Цветовое пространство JPEG: YCbCr, GRAYSCALE, RGB-источники; CMYK/YCCK
  и big-gamut (BG_YCC) — чистый отказ JERR_CONVERSION_NOTIMPL.
- 12-bit (block_size 12/16) не используется; соответствующие IDCT-функции
  9f линкуются как мёртвый код (цена выбора 9-серии,см. __text в отчёте).

## SHA-256 вендоренных файлов (без изменений)

```
505942bc301a3c7174654e1c8fc6fa06f011f8a69456df2c168110f677ad50c9  jaricom.c
9df003047ec1916d760fdbf081004573f801a56b8c6d8fac9d888b3c9156aa45  jcapimin.c
7bca1a1cb62aa9fa0cdcd100b7f1ed34054bbf3ab21b8308528409be131bcce4  jcapistd.c
4183c2b16885d5d37b254deb2440e9b9780131066b3c2e9acfa50782a9e3d95b  jcarith.c
8440b7337996c9b546ff1f23e853ef7101905483a223b00175c989a5fa3cc1ac  jccoefct.c
dbf70ff56dd4332c0723d56d7d7e4fb9ef4c7345bfc3b59e29dbb8fe8b3eab8e  jccolor.c
390d4b4696c582cdf9e8672757bdbbfce00a81e5a7dfa887029e5fe8cbdd6fe9  jcdctmgr.c
59b92c9bfd80ec0a884783302b1c7a976de19918c65b18f67bd0f2cb1797cda2  jchuff.c
2a3bb48dadcd724722247a7bcd9366d05e5eafb170f6f4c655fa1fb91aeea2d7  jcinit.c
d358d565ec492651ff2b6ee227aa2eef62f8aee216616cd1bee11078c72d47ee  jcmainct.c
63b0e2d7ad8dae851e3e04b0ba0a034de35a177a43eb156e8af6094c9dd6eb68  jcmarker.c
ca505c62c4e90acbdfd3dde594e1940d8e12c27c176e5c6aba097c0b6c151fbd  jcmaster.c
4818c5d799a230bbd5a640ccbd91c4cccbc7c3aa0aa32c657379aa057c4fc5c2  jcomapi.c
5baa1d48e9e2cb0d23c3bc54e5336a1632fe343a58574af0a11714f5fd0bd15f  jconfig.cfg
8818b2817c0013550546291b8437f51694bf325df4e249ce0305bc7071daca6d  jcparam.c
4fe2fb652afd9fc6dcb63c99bb4170b2d1c6b07d5eaa7ebac1892b5e41da43b9  jcprepct.c
e741dabf5afd6ec8adf2cfcf3083ed2d5e22120446d7047c60b19d12af91cebf  jcsample.c
08f1cbc2fa0ee52bdc51bccf8235b5716aed3956493d2ba00a2ea95b1e23a9d5  jdapimin.c
7ab72726314f327f0bff4db02e8d496177252822d892c277d1e2867bf318222e  jdapistd.c
1f7e1379de1e3f28b0c0ce37214671ed1adee973337012ba3b090797e3dfb67e  jdarith.c
d17f16e57b96a06880f2910c10ca3038a0e718c5165b4f017d5363da8a8141ad  jdatadst.c
b939f037f3b3803003cdaf7b13ee67a98e202452ea04d79209f44401f1e072e6  jdcoefct.c
03aa49a92773968f1c51a1c1798969e0824bcf1a989047bf37ffc8bb35d78da1  jdct.h
dc45631065d1b3d287b6d9f03917bab5330fd8e2f26ca914e07b3a0c34dd8bb8  jddctmgr.c
4cb60a0543d371135a70f83412f0b7a531772c1280a9e8117cd9e712454098b8  jdhuff.c
e393d18d28d0d1ad62c5808eda4fdcd27b042ee6dccac168bdd0584c91e9f76a  jdinput.c
cc53a86cf6667b4c2e12d9e57d9d0a046e6c2a382e9e6709ccd26f54cd5005a3  jdmainct.c
5b1e5937083de4dbfc9c785627a47d33a8b34a40f7adcfdf42ddd4c886af0259  jdmarker.c
f22d56f50b15eda4c229ee48de3caef519e987f9996aac68ad908bb379327a2f  jdmaster.c
98e5880511e6718890f3e2de0b0c04182c79d4a8fdc7dd770a6d9136bcac4ed3  jdmerge.c
f873dd3a08eedee9a32c1e343cfbdc3380d2e245e1eab2c416d4e1a62cc9586e  jdpostct.c
63f827be8f5ad4450980823786804a7282eb5034e66ad1227f6f026680b99ef0  jdsample.c
25cf6eabb557092228121d3f67c35101849d620dc9eb357ad7376751d7bd8f2e  jerror.c
7cda61a9413f996ace004b3523381170905be368b8e56067e33f15f178c96319  jerror.h
b37f6698fa56f907b0a09894ee93e16d6125e343de37e9574c2a904dbd6fa1b4  jfdctflt.c
8a3c2d8a69729688c2389234480d4b36f0d449017e39e506c13771efc14d788f  jfdctfst.c
5ee0daf5c714b305f1e5d55ff2d8c014d7f6b418ba5efa3156932e8024665132  jfdctint.c
ad82e58ec6bf62a569766858e04c1758c04054a5e8c1e7718a4477d1ea7b4762  jidctflt.c
b293918685a620364a856da02ef6435b1d03c3ef90173cec6d4e9a2cb25794b4  jidctfst.c
5d2cb947a19ada7a0ff2d5ece852ca8ca17c4ce3c9bd33e11b6c40e83deb361b  jidctint.c
d08bb20611f3ce02a090a6a60a8e59ec0236c6563d9dde2ee8c5060bce395e48  jinclude.h
e2a05715f0134dbc54bf6155f2b4daaa7fd296e278b532d712841c916dbb537c  jmemmgr.c
dbe87b534bc93f9ea54492589e69307b492aff8a377fa3c9c8b54a54de488397  jmemsys.h
cd3c5e77ef5c97e4c5834db61cf569c10c407a2b3718a14a0f17b5c8de2339a9  jmorecfg.h
43d711c8fd4a877d18a19af895974234fae71ec7331a6676d06be7759ce2c01d  jpegint.h
3596bf2a4b586e9d103a80abc77acbc30bb5984494106510ff3e2f01e0bd7d79  jpeglib.h
968bb406d2eab822c7e1350a626ce71ac1dc18f17643b844395c5d71fc2ac1ca  jquant1.c
b85524872aabc671963b09708c76a4212ae6b991180924087455f092ca44cc2f  jquant2.c
c07b9997e3638fc45998e14f8a7050c000500f3dc12f8fdfce2e87fa55adcc22  jutils.c
21c74877f3328e55740c0fb6ca6cb476c0e40a4d9c3ac5b7da52ab97d11b9f46  jversion.h
```

Плюс сгенерированные артефакты каталога: `LICENSE`
(7b4ca8cfa6998698aa1f0cf5a544ba187d9f87f2e79fd7a4e15cb94c95873678) и
`IJG-README`
(7c25493a9f64fed34d01445467341bda77bc1cdbeccbe33558659ef173fb9ff2).
