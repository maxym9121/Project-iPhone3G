# Stage 1.2 • Windows x64, CPython 3.13

Из корня репозитория в PowerShell. Первый запуск требует HTTPS, повторная сборка использует .local. Администратор и SDK для штатного профиля не нужны.

```powershell
$py="$HOME/miniconda3/python.exe"
& $py native/setup.py
if ($LASTEXITCODE) {throw "setup"}
$env:PYTHONPATH="$PWD/.local/runtime"
& $py native/suite.py
& $py native/legacy.py new Sample
& $py native/legacy.py all Sample --file projects/Sample/projects.json
& $py native/legacy.py build ConsoleHello --config debug
& $py native/legacy.py sign ConsoleHello --config debug
& $py native/legacy.py verify ConsoleHello --config debug
& $py native/legacy.py package ConsoleHello --config debug
& $py native/legacy.py all '*' --config release
& $py native/legacy.py all Calling --file probes/projects.json
```

[Манифест](diagnostics/projects.json) задаёт имя, kind (console, app, static, dynamic), sources относительно папки манифеста, libs из [API](compat/api.json) и deps с именами библиотек того же манифеста. Зависимости собираются до потребителя, циклы запрещены. Прямые библиотеки перечислять явно, в том числе транзитивные зависимости статических архивов, требуемые при финальной линковке. Уникальные имена папок проектов обязательны. Использовать только собственные доверенные манифесты.

Результаты в out/platform/конфигурация/папка. build включает подпись и проверку исполняемых файлов и dylib. Для статической библиотеки используется BSD ar с индексом ranlib, проверяется содержимое относительно объектных файлов. all также создаёт DEB. При упаковке динамических зависимостей приложение владеет их файлами в /usr/lib. Не устанавливать пакеты с пересекающимися путями. Calling и libDelta предназначены для среды тестов. Подпись не требует ключа. Для запуска на устройстве см. DEVICE_TEST_PLAN.md.

Clang 15.0.7, C, Objective-C MRC, C++11 и Objective-C++ без стандартной библиотеки C++, RTTI, исключений, потокобезопасных локальных static и автоматической инициализации C++ runtime. Поддерживаются .s и .S. Debug задаёт -O0 -g, Release -Os. Полная отладка и dSYM не проверены. Указание --sdk PATH подключает sysroot и настоящие файлы системных библиотек по install name, при наличии разрешённого SDK со срезами ARMv6. Это экспериментальный режим без поддержки .tbd и без автоматического импорта заголовков. Для штатного варианта компиляция с -nostdinc.

### Покрытие

suite.py проверяет Stage 1.1, запускает тесты анализа и дважды собирает каждый профиль в одной среде с побайтным сравнением пакетов. tests_platform.py сверяет все пути, типы, режимы и содержимое диагностических пакетов. В Calling настоящий код C вызывает функцию C++ из .a, Objective-C++ и ARM VFPv2. Для отдельной dylib её позиционно-независимый код отображается со сдвигом и адрес _delta подставляется в импорт вручную. Это не загрузчик. Входные регистры и стек проверены при возврате пары int через скрытый указатель, разбиении double между r3 и стеком, сложении float и возврате r0. Проверены нормальный выход 0 и выход 7 при отказе выделения памяти. Реальные malloc, free, exit и dyld не исполняются. Воспроизводимость между разными ОС и версиями zlib не гарантируется.
