# Stage 1.2e/1.2h • состояние проверки оригинальной системы

## Что проверено (Stage 1.2e)

Загружен [оригинальный IPSW с сервера Apple](https://secure-appldnld.apple.com/iPhone4/061-9853.20101122.Vfgt5/iPhone1,2_4.2.1_8C148_Restore.ipsw) по адресу из [каталога IPSW](https://api.ipsw.me/v4/ipsw/iPhone1,2/8C148). Размер 338579762 байта. SHA-256 98e5969c3baed660c9a26e94cd7ed4b3cdb7175900f448bcc2223bf885835ce0 соответствует каталогу. Прошли проверка CRC всех 27 записей ZIP, сверка Restore.plist и BuildManifest.plist по сборке. Restore.plist указывает iPhone1,2, 4.2.1 и 8C148. SystemRestoreImages/User содержит 038-0015-002.dmg (301752320 байтов). Заголовок encrcdsa v2 указывает на шифрование. Другие два .dmg находятся в контейнерах IMG3. Копии библиотек верхнего уровня в ZIP нет.

## Что проверено (Stage 1.2h-1) — расшифровка и извлечение

Root-DMG расшифрован собственным инструментом `research/dmg_decrypt.c` (AES-128-CBC из проверенного `research/crypto.c` с векторами FIPS-197 и новый SHA-1/HMAC-SHA-1 `research/sha1.c` с векторами RFC 6234 и RFC 2202; синтетический round-trip encrcdsa в selftest). Схема: данные с `dataOffset`=122880, `dataSize`=301627252, блок 4096, IV чанка = первые 16 байт HMAC-SHA1(hmac-ключ ‖ BE32(номер чанка)); ключ вики — это 16 байт AES + 20 байт HMAC (72 hex-символа, 16+20=36). Ключ хранится только в `.local/rootfs.key` (gitignored) и в репозиторий не попадает; источник — [The Apple Wiki](https://theapplewiki.com/wiki/Keys:Jasper_8C148_(iPhone1,2)). Расшифровка 301,6 МБ — ≈12 с на ПК (GCC -O2, только справочное время ПК).

Целостность расшифрованного образа (`research/dmg_inspect.py` → `out/research/dmg_integrity.json`): таблица из 2417 чанков (2354 zlib — каждый полный поток zlib с собственным Adler-32, покрывает все 681 500 672 байта тома; 59 raw; 3 zero; 1 sparse) без пропусков и перекрытий; заголовок тома HFSX ('HX', версия 5, блок 4096, 166382 блоков × 4096 = ровно объёму чанков; 16693 файла, 5716 папок) и альтернативный заголовок в конце тома совпадают по ключевым полям. SHA-1 тома 1e5839d2bef1017e4891b28902da019ba82e26e3, SHA-256 расшифрованного файла 55c93ae2b869c01d18d392aee9db2eb54d5efc8161eb33f6a3b8f4b42a1ac8b7 (отпечатки для воспроизводимости). Метаданные Apple nsiz/cSum (SHA-1-дайджест b1bddf96…, CRC 7AEA46A8) не воспроизводятся ни над целым томом, ни над срезом 632 МБ — их точный предмет в образе не задокументирован; в отчёте зафиксированы как есть, решающая проверка — Adler-32 самих zlib-потоков.

`research/hfsx_extract.py` извлёк дерево в `.local/root`: 5957 файлов (572 644 132 байта), 742 симлинка и 238 хардлинков записаны в манифест (`out/research/fs_extract.json`) без воспроизведения на NTFS, 9994 файла с пустым data fork созданы пустыми; SystemVersion.plist подтверждает 8C148. Кеш скопирован в `.local/dyld_shared_cache_armv6` (166 722 970 байт; на образе он лежит в `System/Library/Caches/com.apple.dyld/`).

Главное открытие: **кеш в restore-образе усечён**. Таблица из 360 записей содержит лишь 124 валидных образа; остальные 236 указывают на области без Mach-O-заголовков и с несимметричными путями (199 записей без пути + 37 с путём без заголовка; разложение уточнено Stage 1.2h-V) — следы предыдущих сборок кеша. Полных образов CoreFoundation, Foundation, UIKit, CoreGraphics, libSystem.B в кеше нет, и на диске их тоже нет: каталоги `.framework` содержат только `Resources` и `_CodeSignature`, а `/usr/lib` — только `dyld`, `dic`, `info`. Полные образы есть для WebCore, Accelerate, libvDSP, CoreText, AVFoundation, CoreLocation, GameKit, QuickLook, libobjc.A, libsqlite3, libkxld и др. (124 шт.). Исполняемые файлы демонов и приложений (например, MobileSafari, 727 КБ) лежат на диске. Откуда устройство берёт отсутствующие бинарники — за пределами этого образа: update/restore-рамдиски (расшифрованы `research/img3_decrypt.c`, тип `rdsk`, тома HFS+ по ~128 файлов) их не содержат. Для исследований 1.2h это значит: реализации memcpy/memset/strlen/strcmp/аллокатора берутся из `/usr/lib/dyld` (статический libc dyld-179.7: `_memcpy`==`_memmove` 0x2FE225AC, `_memset` 0x2FE22490, `_strlen` 0x2FE22AA8, `_strcmp` 0x2FE22230, `_malloc` 0x2FE0E79C, `_free` 0x2FE0E744), а DSP-аудит — по 124 полным образам кеша и 74 образам дерева.

## Воспроизведение

В корне после native/suite.py с настроенным PYTHONPATH. Входные файлы используются только для чтения. Файл .local/root/System/Library/CoreServices/SystemVersion.plist должен относиться к 8C148. Сохранять системные пути, например .local/root/usr/lib/libSystem.B.dylib. Для полного кеша указать файл .local/dyld_shared_cache_armv6. Не смешивать версии. Имена и происхождение локальных файлов сверяет владелец, скрипт автоматически не аттестует версию отдельных библиотек.

```powershell
python native/inventory.py '.local/iPhone1,2_4.2.1_8C148_Restore.ipsw'
python research/collect_dmg.py            # selftest + decrypt + verify (+fixture)
python research/dmg_inspect.py            # повторная проверка целостности
python research/hfsx_extract.py           # извлечение дерева в .local/root
python native/inventory.py .local/root --built > out/system.json
python native/inventory.py .local/dyld_shared_cache_armv6 --built > out/cache.json
python native/image32.py .local/root/usr/lib/dyld
python native/loader32.py .local/root /usr/lib/dyld strlen
python native/loader32.py .local/dyld_shared_cache_armv6 /System/Library/PrivateFrameworks/WebCore.framework/WebCore strlen
```

Расшифровка требует локальных файлов: `.local/work/038-0015-002.dmg` (извлечённый из IPSW) и ключа в `.local/rootfs.key` (72 hex-символа с [The Apple Wiki](https://theapplewiki.com/wiki/Keys:Jasper_8C148_(iPhone1,2))). Рамдиски: `research/img3_decrypt.c <вход> <выход> <iv> <key>` с IV/ключами того же источника.

Каталог описывает экспортируемые имена, install name, фактические команды загруженного файла, ошибки разбора и сравнение импортов. Для cache читается индекс старого формата и встроенные Mach-O по смещению, не создаются восстановленные копии dylib. Команды самого файла dyld не являются списком всех поддерживаемых им команд. Для части символов потребуется ручная сверка re-export, зависимостей с алиасами и оптимизированных указателей. Не считать not found окончательным доказательством отсутствия API. Разбор закрытых системных компонентов на устройстве остаётся отдельной задачей.

## Наблюдаемые уровни исполнения

| Уровень | Результат |
|---|---|
| Оригинальная iOS | Прочитаны открытые метаданные контейнера. Выполнено 0 системных функций Apple |
| Свой гостевой код | Clang и ld64 создали libNumbers и libRoutines. CPU ARM1176 выполняет собственные реализации четырёх функций, результаты совпали с ожиданиями Python. strlen вернула 12, memcpy скопировала 12 байтов, memset заполнила 17 байтов, fabs(-2.5) дала 2.5 |
| Связывание | Проверены pointer rebase внутри dylib, non-lazy чтение внешней переменной 33 и переход через lazy-слот к функции другой dylib, результат 42. Привязка слотов выполняется заранее |
| Заглушки | getpid в тесте svc возвращает фиксированное 314. В tests_platform malloc/free и exit моделируются. В smoke.py обработаны вызовы ObjC, отсутствуют настоящий runtime и графический стек |
| Полная система | Нет эмуляции ядра, потоков, файловой системы, TLS потоков, графики или загрузки iPhone |

```powershell
python native/tests_loader.py
python native/inventory.py out/platform/release/loader/test-root --built > out/fixture-catalog.json
python native/loader32.py out/platform/release/loader/test-root /usr/lib/libRoutines.dylib fabs
```

На двух собственных библиотеках проверен весь список из 18 продуктов release и Stage 1.1. Из 101 пары образ-импорт разрешены два символа проекта, остальные 99 отмечены unavailable. Это проверка методики, не перечень отсутствующих API iOS.

### Границы загрузчика

Используется готовый dyldinfo из комплекта ld64 для декодирования [compressed dyld info](https://github.com/apple-oss-distributions/dyld/blob/dyld-195.6/src/ImageLoaderMachOCompressed.cpp). Поддержаны прямые импорты с абсолютными install names, проход по зависимостям нужных символов и обычные pointer fixups. Неиспользуемый dyld_stub_binder обнулён. Нет полной обработки weak bindings, старых таблиц relocations, инициализаторов, resolver, @rpath, TLS и вызовов ОС. Для кеша отдельно проверяется гипотеза о заранее связанных несмещённых отображениях и доступных nlist. Режим кеша не проверен на оригинале. Для вызова доступны четыре тестовых сигнатуры, лимит 200000 инструкций и 2 секунды. Не передавать недоверенные бинарники.

Реальные malloc/free потребуют инициализации аллокатора и VM, SQLite — как минимум libc, блокировок и VFS, objc4 — регистрации образов и селекторов, TLS и синхронизации. Без читаемых образов нет трассировок, по которым можно выбрать минимальный набор системных вызовов. Заглушками эти результаты не замещены. [touchHLE](https://github.com/touchHLE/touchHLE) реализует API ранних приложений на высоком уровне. [QEMU для старых устройств](https://github.com/devos50/qemu-ios) моделирует конкретные SoC и периферию, запуск iPhone1,2 8C148 здесь не подтверждён. Для отдельных процедур выбран Unicorn с готовым ядром эмуляции ARM и ограниченным перехватом прерываний.
