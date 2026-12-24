# Сборка
Из корня проекта. На этой машине для Python использовать `& ~/miniconda3/python.exe`. Все результаты в out/.

## 1
ПК: python probe.py, python -m unittest, gcc hello.c -o out/hello.exe. Linux Ubuntu 22.04: bash setup.sh, затем SDK=/opt/iPhoneOS4.2.sdk bash build.sh. SDK предоставляет владелец. Сохранить .local/*.rev для фиксации версий, первая загрузка берёт HEAD. При несовместимости ld64 нужен старый релиз с armv6. check.py проверяет заголовки и контейнер подписи, подлинность не устанавливает. До переноса изучить out/*.audit. По доверенному USB SSH скопировать Lab.tar.gz в /var/tmp, распаковать там tar xzf Lab.tar.gz, выполнить ./hello. При отсутствии /Applications/Lab.app скопировать туда cp -R Lab.app /Applications/, выставить chown -R root:wheel /Applications/Lab.app и chmod 755 /Applications/Lab.app/Lab, запустить uicache от mobile, открыть Lab. Не заменять системные приложения.

## 2
gcc -Wall -Wextra -Werror -Os bench.c -o out/bench.exe, затем ./out/bench.exe > out/windows.csv. На телефоне ./bench > phone.csv и забрать по USB SSH. UI пишет Documents/ui.csv через 250 тиков, также NSLog. Проверить права каталога на устройстве.

## 3
Открыть preview.html на ПК. В Lab сменить тему и прокрутить 1000 строк, выбрать карточку и вызвать диалог.

## 4
В PowerShell выполнить . ./host.ps1 (точка с пробелом сохраняет PATH), затем python -m unittest. out/net.exe https://example.org/ путь-к-ca.pem 2> timings.csv. Использовать доверенный актуальный PEM. Запрос напрямую, редиректы запрещены. Сеть и TLS замеряются отдельно по фазам одного запроса. Для Linux gcc net.c -lcurl -o out/net, нужна libcurl >= 7.85.

## 5
После . ./host.ps1 запустить ./out/reader.exe https://example.org/ ca.pem --bookmark либо подать UTF-8 HTML на stdin без аргументов. До 512 КиБ входа и 128 КиБ текста, это не предел RSS. Использовать отдельную приватную папку: last.txt перезаписывается, history.txt и bookmarks.txt хранят полные адреса открытым текстом. Не вводить секретные URL. Для опциональной сборки net и reader указать CURL_PREFIX с include и lib статических ARMv6 libcurl и Mbed TLS без дополнительных зависимостей. Эти библиотеки не поставляются.


## Stage 1.1
Для hello и Mini использовать [проверенную сборку без Apple SDK](native/README.md). Старые инструкции раздела 1 относятся к экспериментальной Linux-сборке Lab.


## Stage 1.2
[Манифесты, сборка и проверки](TOOLCHAIN.md). В корне репозитория запустить python native/setup.py, затем python native/suite.py. В ходе работы использовался Python 3.13.9 x64.

## Stage 1.2j

Из корня после установки из native/setup.py использовать PowerShell x64.
Для измерений нужен GCC x64. Проверка платформы по умолчанию использует
быстрые колбэки при доступном GCC. Для сравнения с исходным измерителем
установить FAST_METER=0. Ключи и SDK не требуются.

```powershell
$env:PYTHONUTF8='1'
$env:PYTHONPATH='.local/runtime'
. ./host.ps1
& ~/miniconda3/python.exe -m unittest
& ~/miniconda3/python.exe research/check_cryptoarm.py
& ~/miniconda3/python.exe research/pixman_port/check_host.py
& ~/miniconda3/python.exe research/collect_jpeg.py
& ~/miniconda3/python.exe research/gen_jpeg_guest.py --check
& ~/miniconda3/python.exe native/suite.py
& ~/miniconda3/python.exe research/tests_research.py CryptoOsslAsmGuestNumbers
& ~/miniconda3/python.exe native/unified.py
& ~/miniconda3/python.exe native/guard.py
git diff --exit-code -- release
```

Запускать последовательно. Генератор JPEG обновляет заголовки тестового
корпуса. Для расширенной проверки деления добавить
`native/tests_memstr.py --division-stress`. Сценарий телефона и ограничения
описаны в [отчёте](research/STAGE_12J.md).

Для полного ретроспективного прогона запускать также
`& ~/miniconda3/python.exe research/tests_research.py` с тем же PYTHONPATH.
Эта команда включает тесты ранее извлечённых образов при наличии локальных
данных, повторно создаёт производные файлы под .local/work и требует
работающего tmpfile() у хостовой библиотеки C. Использовать только локально,
не передавать .local или соответствующие журналы в CI.
