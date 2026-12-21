# Project-iPhone3G • передача после Stage 1.2

**Следующая задача — первый физический запуск ConsoleHello на iPhone1,2 с iOS 4.2.1 (8C148).** Телефон на момент передачи недоступен. До его появления физический тест остаётся открытым. Результаты Windows и Unicorn не подтверждают работу iOS.

## Исходная точка

Репозиторий [maxym9121/Project-iPhone3G](https://github.com/maxym9121/Project-iPhone3G), ветка main, рабочий каталог `D:\Project-iPhone3G`. До коммита передачи рабочее дерево было чистым. HEAD, origin/main и GitHub указывали на [7a2431bb290bf588773914f8e6429d8c394f0c7e](https://github.com/maxym9121/Project-iPhone3G/commit/7a2431bb290bf588773914f8e6429d8c394f0c7e). Следующий коммит меняет только HANDOFF.md и STATUS.md. Использовать обычную .git в корне. Старые out/history и bundle не отражают последующие этапы.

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
