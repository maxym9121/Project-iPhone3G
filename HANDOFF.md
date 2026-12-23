# Project-iPhone3G • передача после Stage 1.2

**Телефон недоступен. Текущая задача — Stage 1.2j (см. дорожную карту и описание подэтапов ниже, раздел «Stage 1.2j в работе»). После её завершения следующая обязательная задача — первый физический запуск ConsoleHello на iPhone1,2 с iOS 4.2.1 (8C148), см. ниже.** До появления телефона физический тест остаётся открытым. Результаты Windows и Unicorn не подтверждают работу iOS.

## Stage 1.2j в работе — чекпойнт возобновления (обновлён 2026-12-23 после перерывов; база интеграций: `10070a7`)

Подготовка 1.2j опубликована (`718c671`: ROADMAP + параметр `out=` в `native/legacy.py::Workspace` для изоляции параллельных сборок; гостевые сборки субагентов идут в `out/exp/j1_crypto`, `out/exp/j2_dsp`, `out/exp/j3_jpeg`, `out/exp/j4_mem`).

Перерывы оркестрации (зафиксировано для истории): (1) пятичасовой API-лимит оборвал всех трёх субагентов волны 1 — возобновлены SendMessage'ом с сохранением контекста; (2) диск D: временно исчезал из системы (раздел пропадал из таблицы разделов), после возврата диска незакоммиченное состояние агентов осталось целым. Правила устойчивости (действуют): каждый субагент ведёт PROGRESS.md в своей зоне (путь см. ниже), полные логи длительных прогонов — на диске в `out/exp/jX/*.log`; главный агент фиксирует завершённые части в ветке `wip/stage-1.2j` (push на origin для защиты от потери диска; CI на wip ожидаемо красный до интеграции — это норма), в `main` попадают только проверенные подэтапы (полный `native/suite.py` перед каждым коммитом).

### Точки возобновления по подэтапам (точны на момент этого чекпойнта)

- **1.2j-2 pixman — ЗАВЕРШЁН и независимо проверен** (все 18 ядер + 4 `_nopl`; конвертер byte-repro, гистограммный гейт, guard-матрица 3 м 50 с, 16/16 счётчиков, tests_platform DSPTest — всё зелёное, проверено основным агентом лично). Файлы: `research/dspvfp_px.c/.h/.s`, `research/pixman_port/{convert_pixman.py,media_profile.py}`, `native/tests_dsp.py`, `diagnostics/DSPTest.c`, `research/vendor/pixman/README.md`. Документация (STATUS.md, research/README.md) подготовлена. Осталось: полный `native/suite.py` на объединённом дереве (блокирован незавершённым CryptoTest крипто-агента), затем коммит «Stage 1.2j-2» + push main. Отчёт агента и счётчики: `out/exp/j2_dsp/dsp.json` (686 строк), логи `out/exp/j2_dsp/{final_matrix,final_census}.log`.
- **1.2j-1 криптография — в работе** (агент прерван лимитом, возобновлён). Файлы: `research/vendor/openssl-arm/{ossl_sha1,ossl_sha256,ossl_poly1305,ossl_ghash}_armv4.S` + расширенные README/конвертер, `research/cryptoasm.c/.h`, новые `research/cryptoarm_{sha256,poly1305,ghash,ctr,gcm}.*`, `research/cryptoarm_bench.c`, `diagnostics/CryptoTest.c`, `native/tests_crypto.py`. Точка возобновления: отладка GHASH-векторов (подозрение: gh-порядок над шифртекстом vs открытым текстом); после — гостевые gates в `out/exp/j1_crypto`, selftest-интеграция, счётчики, TLS-notes, отчёт. Прогресс: `research/vendor/openssl-arm/PROGRESS.md`, логи `out/exp/j1_crypto/`.
- **1.2j-3 JPEG — в работе** (возобновлён). Файлы: `research/vendor/jpeg/` (вендор), `research/jpeg_{api.h,bench.c,colorout.c,decode.c,fs_stdio.c,mempool.c,sjlj.h,sjlj.s,srcmem.c,guest_crcs.h,guest_images.h}`, `research/jpeg_fscompat/`, `research/collect_jpeg.py`; гость (diagnostics/JpegTest.c, native/tests_jpeg.py) — НЕ начат на момент чекпойнта. Хост-конвейер зелёный (76 строк, гейты). Точка возобновления: фиксация SHA-256 корпуса в progress-файле, проверка детерминизма повторным прогоном, затем гостевой JpegTest через JPEG_TEST_WS=out/exp/j3_jpeg/projects.json (паттерн в брифе агента; Meter держит 540-КиБ сегмент — проверено; символы Meter — по полному Mach-O-имени `_diagnose`). Прогресс: `research/jpeg_progress.md`, логи `out/exp/j3_jpeg/`.
- **1.2j-4 memstr — в работе** (агент запущен). Бриф — в промпте запуска (strlen NetBSD/newlib strcmp/arm-mem memcmp/memchr/strncmp, деление CLZ vs restoring divstd, VFP-copy исследование; page-edge + overread-политика обязательны). Прогресс: `research/vendor/arm-mem/PROGRESS.md`, логи `out/exp/j4_mem/`.
- **Очередь**: 1.2j-5 LZ4-горячие циклы (слот освободится после крипто/JPEG), 1.2j-V независимая проверка (после волны 2), 1.2j-6 единый стенд + сценарий Stage 1.3 (главный агент).
- Интеграция: по одному коммиту на подэтап; порядок 1.2j-2 → 1.2j-1 → 1.2j-3 → 1.2j-4 → 1.2j-5; полный `native/suite.py` выполняется на объединённом рабочем дереве ПЕРЕД первым коммитом серии и повторно при существенных изменениях; STATUS.md/research/README.md — только главный агент.

## Исходная точка

Репозиторий [maxym9121/Project-iPhone3G](https://github.com/maxym9121/Project-iPhone3G), основная ветка `main`, рабочий каталог `D:\Project-iPhone3G`. На старте 1.2g-2 рабочее дерево было чистым, HEAD, origin/main и GitHub совпадали на `62c3d0f49d916b25c777fb911cab5ed9b720416e`. Для работы над 1.2g-2 использовалась ветка `stage-1.2g`; исходная точка следующего подэтапа определяется по актуальному `main`. Использовать обычную .git в корне. Старые out/history и bundle не отражают последующие этапы.

В начале сессии прочитать [AGENTS.md](AGENTS.md), проверить отсутствие чужих изменений и сравнить три хеша. Не сбрасывать локальные правки.

```powershell
git status -sb
git fetch origin main
git rev-parse HEAD origin/main
git ls-remote origin refs/heads/main
```

Сохранять ARM1176JZF-S, A32, MRC, экран 320×480 и бюджет 128 МиБ. Вычисления выполняются на телефоне. Без вычислительных прокси, ARMv7, NEON и отключения TLS. Для каждого подэтапа обновлять STATUS.md, тестировать, проверять индекс, коммитить отдельно, выполнять git push origin main без force и повторять сверку.

## Архитектура и карта репозитория

| Путь | Назначение |
|---|---|
| native/setup.py, native/legacy.py | Установка в .local и CLI. Читает projects.json, упорядочивает зависимости, компилирует, линкует, подписывает и пакует. Поддержаны C, ограниченные C++11 и Objective-C++, Objective-C, ARM-ассемблер, архивы, dylib, консоль и .app |
| compat/legacy.h, compat/api.json | Минимальные объявления, install names и разрешённые импорты. Временные dylib в _link_only используются только линкером. [Происхождение API](SDK_COMPATIBILITY.md) |
| native/start.s, native/build.py, native/mini.m | Собственная точка входа, исходная сборка hello и Mini. [Отдельная инструкция Stage 1.1](native/README.md). Не усложнять Mini |
| native/image32.py, isa.py, audit.py, inventory.py | В каталоге native находятся анализаторы Mach-O, FAT32, импортов, экспортов, классов, подписей и старого кеша dyld. [Ограничения ABI](ABI_VALIDATION.md) |
| diagnostics/, probes/, loader/ | 12 диагностик, смешанный проект Calling и две собственные тестовые библиотеки Numbers и Routines |
| native/smoke.py, native/loader32.py | Эмуляция CPU, обработчики импортов, перенос адресов и связывание. Нет ядра и графической системы iPhone |
| native/device.py | USB, проброс SSH, сведения об устройстве, журналы и операции с диагностическими DEB |
| release/, out/, .local/ | Отслеживаемые Mini.zip, DEB, хеши и отчёты Stage 1.1. Локальные результаты в out, зависимости и частные файлы в .local. Последние два каталога не публиковать |
| native/suite.py, native/guard.py, .github/workflows/armv6.yml | Повторная сборка, проверки бинарников, пакетов и фикстур, контроль индекса, CI на Windows |
| Корень проекта | bench.c, main.m, Panel.h, preview.html, net.c и reader.c — ранние прототипы. Старые setup.sh, build.sh и probe.py не входят в актуальную сборку |

## Воспроизведение

Windows x64, PowerShell, CPython 3.13.9 из Miniconda. Clang/LLVM 15.0.7, ld64-609, dyldinfo и machocheck из WinCrossBinsAppleAll v1.3. ldid 2.1.5-procursus8, Capstone 5.0.6, Unicorn 2.1.4. [Хеши и лицензии](TOOLCHAIN_SECURITY.md). Первая установка требует HTTPS. Для автономной установки сохранить apple.zip, ldid.exe и wheels в .local. SDK и WSL для основного пути не нужны.

```powershell
Set-Location D:\Project-iPhone3G
$py = "$HOME/miniconda3/python.exe"
& $py native/setup.py
if ($LASTEXITCODE) { throw "setup" }
$env:PYTHONPATH = "$PWD/.local/runtime"
& $py native/suite.py
if ($LASTEXITCODE) { throw "suite" }
& $py native/guard.py
if ($LASTEXITCODE) { throw "guard" }
git diff --exit-code -- release
if ($LASTEXITCODE) { throw "release changed" }
& $py native/legacy.py all ConsoleHello --config release
& $py native/legacy.py verify ConsoleHello --config release
```

Пакет — `out/platform/release/diagnostics/ConsoleHello.deb`. Варианты CLI и форматы проектов в [TOOLCHAIN.md](TOOLCHAIN.md). guard.py проверяет индекс, поэтому повторить после git add. Не добавлять SDK, IPSW, дампы, ключи, UDID или журналы телефона.

## Что проверено

* [GitHub Actions на исходной ревизии](https://github.com/maxym9121/Project-iPhone3G/actions/runs/50688499849). 40 тестов с учётом guard — 8 анализа, 17 платформы, 5 диагностики, 9 загрузчика и 1 защиты индекса. Отдельно verify.py пересобирает hello и Mini, проверяет подписи, упаковку и повреждённые образцы.
* Две сборки каждого из 14 пакетов совпали в каждом профиле. Это 12 диагностик, Delta и Calling. Для Debug устранена зависимость N_OSO от времени и префикса пути. Совпадение для произвольных версий инструментов не гарантировано.
* Подтверждены отдельные вызовы с аргументами в регистрах и стеке, возврат структуры, VFP, сценарий отказа выделения памяти и связывание двух собственных dylib. Реализации memcpy, memset, strlen и fabs принадлежат проекту. getpid моделируется. Тестовые обработчики заменяют системные функции.

## Открытые ограничения и незавершённые задачи

Оригинальный IPSW проверен и хранится локально. Системный DMG зашифрован. Нет читаемых оригинальных библиотек. При наличии разрешённой копии 8C148 выполнить `& $py native/inventory.py .local/root --built > out/system.json` после полной сборки. Проверить ошибки чтения и реэкспорты. В тестовом каталоге разрешены 2 из 101 импортов по 18 образам, для остальных отсутствовал поставщик. Это не результат проверки iOS. [Методика](SYSTEM_IMAGES.md).

Загрузчик связывает lazy-слоты заранее, не выполняет полноценную инициализацию runtime и не поддерживает все виды fixups. Не проверены реальные malloc/free, SQLite и objc4. Анализ инструкций зависит от разметки литералов ld64. Режим --sdk экспериментальный. В C++ отсутствуют STL, исключения и RTTI. На данном ПК нет idevice_id и iproxy. Резервный поиск через pnputil не определяет модель и версию ОС.

## Предположения, не подтверждённые физическим устройством

1. Старый dpkg примет пакеты iphoneos-arm, а jailbreak — подпись SHA-1 ad hoc CodeDirectory 0x20400.
2. Реальный dyld обработает LC_UNIXTHREAD, LC_DYLD_INFO_ONLY и служебные команды, разрешит все импорты и запустит start.s без штатного crt1.
3. ABI структур, стек, селекторы и метаданные классов совпадут с runtime 8C148. SpringBoard откроет Mini и появится UILabel.
4. USB, lockdown, SSH, сбор crash logs и vm_stat будут доступны. Диагностики завершатся ожидаемыми кодами. Память, скорость, графика и сеть телефона ещё не измерены.

## Stage 1.2g — ARMv6 Performance Research Toolkit (в процессе, предшествует Stage 1.3)

Цель — воспроизводимая инфраструктура исследования производительности ПК/эмуляция до получения телефона. Результаты этого этапа — ссылочные (ПК/Unicorn), не измерения физического iPhone 3G; не путать с критериями PASS Stage 1.3.

Завершено (1.2g-1, коммит `87578da`):
* [research/](research/README.md) — хостовые микробенчмарки аллокаторов: malloc/free, bump-арена, пул фиксированных блоков (`research/alloc_bench.c`), сборщик в JSON/CSV (`research/collect.py`, вывод в `out/research/`, не публикуется).
* Автотесты корректности (`research/tests_research.py`) — проверка по канарейкам на границах блоков для каждого аллокатора и размера, выполняются до измерения скорости.
* Диагностика `AllocatorTest` (bump-арена и пул над статическими буферами, без malloc) добавлена в `diagnostics/projects.json` по существующей ABI-схеме, прогоняется в `native/suite.py` вместе с остальными 14 пакетами (итого 15 побайтно воспроизводимых DEB в Release и Debug), критерий PASS добавлен в [DEVICE_TEST_PLAN.md](DEVICE_TEST_PLAN.md).

Завершено (1.2g-2): интегрирован [TLSF 3.2](research/vendor/tlsf/README.md), добавлен `TLSFTest`. Хостовые проверки прошли, `TLSFTest` вернул 0 в Unicorn в Release и Debug, 16 DEB в каждом профиле воспроизводятся побайтно.

Завершено (1.2g-3): добавлены C/A32 реализации `memcpy`-подобного копирования, `memset`, `strlen` и `strcmp`, `MemoryStringTest` и независимые guard-проверки. 140 сравнений прошли в Release/Debug, отчёт отделяет кодовые callback-и и обращения к памяти от стенда. `native/suite.py` и хостовые регрессии прошли.

Завершено (1.2g-4): шесть ARMv6 DSP-ядер (`research/dsp.c`, `research/dsp_a32.s`) в C, intrinsic и A32 вариантах, стенд счётчиков гостя `native/guest_metrics.py`, тесты `native/tests_dsp.py` (176 конфигураций в Unicorn) и диагностика `DSPTest`. `native/suite.py` прошёл: 18 побайтно воспроизводимых DEB в каждом профиле, `DSPTest` вернул 0 в Unicorn в обоих профилях.

Завершено (1.2g-5): `native/tests_memstr_opt.py` собирает `MemoryStringTest` при -O0/-O1/-O2/-O3/-Os (`Workspace` принял параметр `opt`; сборки изолированы в `out/research/opt/`), guard-матрица проходит на каждом уровне, счётчики A32 инвариантны к уровню. Отчёт `out/research/memstr_opt.json/.csv` (700 строк). Полная матрица -O/-Os/LTO остаётся незавершённой (последний пункт 1.2g).

Завершено (1.2g-6): диагностика `AllocProbeTest` с probe_*-функциями для счётчиков гостя (`native/tests_alloc.py`, отчёты `out/research/alloc_guest.json` и `alloc_frag.json`) и хостовая фрагментация (`research/frag_bench.c`, `research/collect_frag.py`, отчёт `out/research/frag.json/.csv`, детерминированные значения закреплены в `research/tests_research.py`). `native/suite.py` прошёл: 19 побайтно воспроизводимых DEB в каждом профиле.

Завершено (1.2g-7): вендорен [LZ4 1.10.0](research/vendor/lz4/README.md) (BSD-2, без правок исходников; freestanding через флаги и fscompat-шимы), диагностика `LZ4Test` (round-trip/порча/tight-capacity в обоих профилях), счётчики `native/tests_lz4.py` (`out/research/lz4_guest.json`), хостовый бенчмарк (`research/lz4_bench.c`, `collect_lz4.py`, `out/research/lz4.json/.csv`, коэффициенты закреплены в `tests_research.py` — теперь 13 тестов). Добавлены `research/memstd.c` и `research/divstd.c` (проектные memcpy-примитивы и деление ARMv6), пропуск data-in-code в аудите ISA, стек-окно стенда 64 КиБ. `native/suite.py` прошёл: 20 побайтно воспроизводимых DEB в каждом профиле. Следующий подэтап — потоковая обработка.

Не начато (оставшиеся пункты технического задания 1.2g, по порядку):
* Исследование потоковой обработки и пикового потребления памяти.
* Сравнение переносимых AES и ChaCha20 с проверкой по официальным тест-векторам.
* Сравнение `-O2/-O3/-Os` и LTO с сохранением совместимости ARMv6/iOS 4.2.1.
* Нативные диагностические пакеты для оставшихся пунктов (по образцу AllocatorTest) для последующего запуска на iPhone.

Известные ограничения: реализации LZ4/AES/ChaCha20 пока не включены; перед включением нужны закреплённые ревизии и сверка лицензий. Хостовые цифры производительности ПК не подтверждают и не предсказывают производительность ARM1176JZF-S — ядро, прошивка и оригинальные системные библиотеки этим этапом не изменяются и не эмулируются сверх уже существующего `native/smoke.py`/`loader32.py`.

Сборка и тесты (из корня, PowerShell, как в разделе «Воспроизведение» выше):
```powershell
$env:PYTHONPATH = "$PWD/.local/runtime"
& $py native/suite.py        # включает сборку и проверку AllocatorTest, TLSFTest и MemoryStringTest
& $py native/guard.py
& $py research/tests_research.py   # корректность хостовых аллокаторов + запись out/research/*.json,*.csv
git diff --exit-code -- release
```

## Stage 1.3 — первый приёмочный тест

1. Следовать [DEVICE_TEST_PLAN.md](DEVICE_TEST_PLAN.md). Проверить резервную копию, возможность удаления, доверенный ключ SSH, доступ mobile и root. Установить совместимые libimobiledevice и libusbmuxd на ПК при необходимости. При отсутствии телефона отметить блокировку, не имитировать успешный запуск.
2. Выполнить list, info и tunnel по инструкции. В другом окне проверить status, записать iPhone1,2, 4.2.1, 8C148, ядро, jailbreak, память и место. При несовпадении цели остановиться. Включить сбор журналов.
3. Проверить отсутствие конфликта /usr/bin/ConsoleHello. Только на подготовленном устройстве выполнить следующую последовательность, проверяя результат каждого действия.

```powershell
& $py native/device.py install --name ConsoleHello --apply
if ($LASTEXITCODE) { throw "install" }
& $py native/device.py run --name ConsoleHello
$runExit = $LASTEXITCODE
Write-Output "ConsoleHello exit $runExit"
& $py native/device.py remove --name ConsoleHello --apply
```

Критерий успеха — START, Hello, iPhone 3G!, PASS, код 0 и подтверждённое удаление. При сбое сохранить локально stdout, stderr, syslog и crash log, указать последнюю успешную операцию. В STATUS.md занести обезличенный результат. После успеха перейти к остальным диагностикам по одной и двум запускам Mini из SpringBoard. Не выполнять восстановление, jailbreak или перепрошивку.
