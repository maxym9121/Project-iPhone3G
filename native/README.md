# Stage 1.1 • запуск ARMv6

Цель — iPhone1,2 с iOS 4.2.1 (8C148), jailbreak. Проверенное окружение сборки — Windows x64, Python 3.13.9 с pip. На ПК не нужны права администратора, WSL и Apple SDK. Из корня репозитория в PowerShell

```powershell
$py = "$HOME/miniconda3/python.exe"  # или абсолютный путь к Python 3.13 x64
& $py native/setup.py
if ($LASTEXITCODE) { throw "setup" }
$env:PYTHONPATH = "$PWD/.local/runtime"
& $py native/verify.py
if ($LASTEXITCODE) { throw "verification" }
Get-FileHash release/*.deb, release/*.zip
Get-Content release/SHA256SUMS
```

Первый запуск скачивает пакеты в .local. Проверяются SHA-256 архивов инструментов, зафиксированные при первой загрузке по HTTPS. Это не независимая проверка подписи поставщика. Сохраните .local для автономной пересборки. В проверенном окружении сравнить результат с Git можно командой `git diff --exit-code -- release`. Вывод ld о deprecated iOS 4.2.1 ожидаем. Старые setup.sh, build.sh и probe.py не входят в этот процесс.

## Что создаётся

* [hello](hello.c) вызывает puts, [Mini](mini.m) создаёт NSAutoreleasePool, вызывает UIApplicationMain и показывает UILabel в UIWindow. Это отдельный тест без изменений Lab. [Стартовый код](start.s) передаёт argc/argv из стека в main и возвращает статус через exit.
* [build.py](build.py) использует Clang 15.0.7 с armv6-apple-ios4.2.1, ARM1176JZF-S и A32. Собственные объявления и временные Mach-O dylib задают имена библиотек и минимальный набор экспортов для ld64-609. Это не общий SDK. Заглушки остаются в out/native, их нельзя устанавливать на телефон. Исполняемые файлы требуют настоящие библиотеки iOS. Поле sdk в LC_VERSION_MIN_IPHONEOS заполнено линкером по минимальной версии, оно не подтверждает наличие SDK.
* out/native/hello и out/native/Mini.app подписаны на уровне исполняемых файлов через ldid -S -Cadhoc -Hsha1. Формат SHA-1 выбран для старого загрузчика. Подпись ad hoc не удостоверяет автора. Проверка не гарантирует, что конкретный jailbreak примет CodeDirectory 0x20400 или что его dyld поддерживает все команды.
* [hello.audit](../release/hello.audit) и [Mini.audit](../release/Mini.audit) содержат команды, импорты dyld, адреса и полный листинг A32. [audit.py](audit.py) проверяет MH_EXECUTE, 12/6, точный минимум 0x40201, LC_UNIXTHREAD, путь dyld, библиотеки по ordinal и символы, наличие привязок, флаг ad hoc и совпадение всех SHA-1 страниц. Проверяются именно эти две компоновки. Для каждой секции инструкций применяется узкий список допустимых A32 мнемоник, отдельно учитываются пулы LC_DATA_IN_CODE и слова данных в helper ld64. Thumb-флаги символов и старт в Thumb запрещены. Это анализ собранных образцов, не универсальная верификация ISA для произвольных файлов.
* [smoke.py](smoke.py) загружает машинный код в Unicorn 2.1.4 ARM1176, подставляет тестовые точки входа вместо импортов. Делегат вызывается отдельно. Тест проверяет строку, размеры, последовательность ключевых вызовов и код выхода. Ленивое связывание, dyld, UIKit, реальный дисплей и загрузку на iOS не моделирует.
* [verify.py](verify.py) собирает дважды, сравнивает байты и проверяет повреждения, архивы и права 0755. [Mini.zip](../release/Mini.zip) содержит hello и Mini.app. [DEB](../release/legacy-mini_1.1-1_iphoneos-arm.deb) использует ar, gzip, USTAR и iphoneos-arm. Скриптов установки нет.

## Проверка на устройстве

1. На резервном устройстве с возможностью восстановления проверить версию, наличие dpkg и отсутствие конфликтов по путям /Applications/Mini.app и /usr/bin/legacy-hello. Если файлы уже существуют, остановиться и определить их владельца. Сверить SHA-256 с [манифестом](../release/SHA256SUMS).
2. Передать .deb через доверенное USB SSH в /var/tmp. Под root выполнить `dpkg -I /var/tmp/legacy-mini_1.1-1_iphoneos-arm.deb` и `dpkg -c /var/tmp/legacy-mini_1.1-1_iphoneos-arm.deb`, затем `dpkg -i /var/tmp/legacy-mini_1.1-1_iphoneos-arm.deb`.
3. Под mobile выполнить `/usr/bin/legacy-hello`, затем `echo $?`. Ожидаются Hello, iPhone 3G! и код 0. Выполнить uicache, если установлен, открыть Mini из SpringBoard дважды. Зафиксировать результат, версию jailbreak, syslog и crash log. При ошибке сверить экспорты libSystem.B, libobjc.A, Foundation и UIKit на целевой сборке, прежде всего dyld_stub_binder и __objc_empty_cache. Не отключать системные проверки для диагностики.
4. Для удаления под root выполнить `dpkg -r local.legacy.mini`, затем повторить обновление кеша под mobile.

## Исследование и запасной путь

* На машине wsl --status сообщает об отсутствии WSL. Для отдельной Linux-среды по [инструкции Microsoft](https://learn.microsoft.com/en-us/windows/wsl/install) в PowerShell администратора выполнить `wsl --install -d Ubuntu-22.04`, перезагрузиться, завершить первичную настройку Linux и проверить `wsl -l -v`. Если версия 1, выполнить `wsl --set-version Ubuntu-22.04 2`. Установка Windows-компонентов не выполнялась.
* [Исторический Theos r599](https://github.com/theos/theos/commit/13de4497ac781ada3b2404e46429e01ac97c2247) описывает ветку SDK 6.0 только ARMv7. [Современная документация Theos](https://theos.dev/docs/32-bit-deployment) предупреждает об ограничениях новых линкеров. Старый make-проект сам по себе не даёт совместимости.
* [cctools 855 и ld64 236.3](https://github.com/tpoechtrager/cctools-port/tree/cctools-855-ld64-236.3-1) и [845 и ld64 134.9](https://github.com/tpoechtrager/cctools-port/tree/cctools-845-ld64-134.9-1) — кандидаты для исторической Linux-сборки. Их не запускали. Проверены [Windows-архив v1.3](https://github.com/LongDirtyAnimAlf/fpcupdeluxe/releases/tag/wincrossbins_v1.3) и связанный [порт ld64](https://github.com/LongDirtyAnimAlf/ld64-msys). Clang 16.0.6 из Zig 0.11.0 тоже выпустил ARMv6 объект, в итоговой сборке используется только комплектный 15.0.7. [ldid 2.1.5-procursus8](https://github.com/ProcursusTeam/ldid/releases/tag/v2.1.5-procursus8) имеет готовую версию для Windows, поэтому старую ветку ldid собирать не потребовалось.
* [Архив Apple](https://developer.apple.com/download/all/) требует учётной записи. Наличие конкретного Xcode 3.2.5 с iOS SDK 4.2 в доступной пользователю выдаче не подтверждено. Раздел 2.4 [соглашения Apple](https://developer.apple.com/support/downloads/terms/apple-developer-program/Apple-Developer-Program-License-Agreement-English.pdf) ограничивает применение Apple SDK на компьютерах других производителей. Разрешение на использование полного SDK под Windows/WSL не установлено. Для этого этапа ничего вручную загружать от Apple не требуется.
