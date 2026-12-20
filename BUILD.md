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
