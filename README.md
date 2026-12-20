# Project-iPhone3G
Экспериментальная локальная среда для iPhone 3G 16 GB с jailbreak. Все операции приложения выполняются на телефоне. ПК служит для сборки и контрольных тестов.

[Исследование](PLATFORM_RESEARCH.md) · [Сборка](BUILD.md) · [Проверки](STATUS.md) · [План](ROADMAP.md)

## Локальная проверка
На Windows с MinGW, Miniconda и libcurl запустить из PowerShell

```powershell
. ./host.ps1
& ~/miniconda3/python.exe -m unittest
./out/bench.exe > out/windows.csv
"<p>Hello</p>" | ./out/reader.exe
```

[Макет на ПК](preview.html) открывается без сети. Сборка для iOS экспериментальная.

## История
Создание .git в корне закрыто песочницей. Для текущей рабочей копии использовать git --git-dir=out/history --work-tree=. log --oneline. Перенос в новый каталог с обычной .git через git clone Project-iPhone3G.bundle phone-copy. Bundle содержит исходники, без результатов out/.
