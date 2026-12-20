# Stage 1.2e • состояние проверки оригинальной системы

## Что проверено

Загружен [оригинальный IPSW с сервера Apple](https://secure-appldnld.apple.com/iPhone4/061-9853.20101122.Vfgt5/iPhone1,2_4.2.1_8C148_Restore.ipsw) по адресу из [каталога IPSW](https://api.ipsw.me/v4/ipsw/iPhone1,2/8C148). Размер 338579762 байта. SHA-256 98e5969c3baed660c9a26e94cd7ed4b3cdb7175900f448bcc2223bf885835ce0 соответствует каталогу. Прошли проверка CRC всех 27 записей ZIP, сверка Restore.plist и BuildManifest.plist по сборке. Restore.plist указывает iPhone1,2, 4.2.1 и 8C148. SystemRestoreImages/User содержит 038-0015-002.dmg (301752320 байтов). Заголовок encrcdsa v2 указывает на шифрование. Другие два .dmg находятся в контейнерах IMG3. Копии библиотек верхнего уровня в ZIP нет.

Проверена целостность архива, не HFS+. Оригинальные dyld и библиотеки не извлекались, их экспорты и выполнение не проверены. Архив остаётся в .local. Отсутствие WSL не причина блокировки. Для работы без телефона необходима уже доступная для чтения копия системы 8C148 с правом использования. Не передавайте ключи, пароли или личные данные.

## Воспроизведение

В корне после native/suite.py с настроенным PYTHONPATH. Входные файлы используются только для чтения. Файл .local/root/System/Library/CoreServices/SystemVersion.plist должен относиться к 8C148. Сохранять системные пути, например .local/root/usr/lib/libSystem.B.dylib. Для полного кеша указать файл .local/dyld_shared_cache_armv6. Не смешивать версии. Имена и происхождение локальных файлов сверяет владелец, скрипт автоматически не аттестует версию отдельных библиотек.

```powershell
python native/inventory.py '.local/iPhone1,2_4.2.1_8C148_Restore.ipsw'
python native/inventory.py .local/root --built > out/system.json
python native/inventory.py .local/dyld_shared_cache_armv6 --built > out/cache.json
python native/image32.py .local/root/usr/lib/dyld
python native/loader32.py .local/root /usr/lib/libSystem.B.dylib strlen
python native/loader32.py .local/dyld_shared_cache_armv6 /usr/lib/libSystem.B.dylib memcpy
```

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
