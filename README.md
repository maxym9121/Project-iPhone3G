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

## Stage 1.1
[Сборка ARMv6 и установка](native/README.md) · [Mini.app и hello](release/Mini.zip) · [Пакет DEB](release/legacy-mini_1.1-1_iphoneos-arm.deb). Восстановлены шесть исходных коммитов в обычном Git-репозитории. Исторический bundle охватывает только этапы 0–5.


## Stage 1.2
[Инструментарий](TOOLCHAIN.md) · [Аудит](ABI_VALIDATION.md) · [Системные API](SDK_COMPATIBILITY.md). Минимальные диагностические приложения находятся в diagnostics/. Их пакеты создаются локально. Mini сохранён отдельно.


[Работа с системными образами](SYSTEM_IMAGES.md) · [Проверка на телефоне](DEVICE_TEST_PLAN.md) · [Источники инструментов и CI](TOOLCHAIN_SECURITY.md)
