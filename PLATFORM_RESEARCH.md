# iPhone1,2 и iOS 4.2.1
Рабочий обзор по известным интерфейсам. Ссылки для проверки приведены рядом с выводами. Веб-доступ при подготовке не работал, актуальность страниц и тегов не подтверждена.

## Предыдущие решения
[Whited00r](https://www.whited00r.com/) переносил внешний вид поздних iOS на ветку 3.1.3. [Redd00r](https://www.theiphonewiki.com/wiki/Redd00r) ориентировался на семейство 4.x. Темизация и экономия фоновых ресурсов полезны как подход, но не предоставляют новые символы UIKit или инструкции процессора. [Legacy iOS Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) пригоден для исследования восстановления и совместимости конкретного устройства с прошивкой. Перепрошивка не входит в сборку.

[Theos](https://github.com/theos/theos) автоматизирует make, упаковку и Logos. [Linux toolchain](https://github.com/theos/toolchain) нужно проверять по выходным файлам каждой версии. [MobileSubstrate](https://www.cydiasubstrate.com/api/c/MSHookMessageEx/) позволяет перехватывать методы Objective-C. Для SpringBoard нужны точные сигнатуры классов на 8C148, фильтр процесса и проверенный способ отключения расширения при цикле перезапуска. Сначала отдельное приложение без инъекций.

## Компоновка
Кандидаты для Linux x86_64 — [LLVM 14.0.6](https://github.com/llvm/llvm-project/releases/tag/llvmorg-14.0.6) с интегрированным ассемблером и [cctools-port](https://github.com/tpoechtrager/cctools-port) с классическим ld64. Современный ld64.lld нельзя считать совместимым с 32-битным ARM. Исторический ориентир — Xcode 3.2.5 с iOS SDK 4.2. Нужен собственный законно полученный SDK с crt1 и срезами библиотек. [ldid](https://github.com/ProcursusTeam/ldid) создаёт локальную подпись, пригодность которой зависит от настроек jailbreak.

Ожидаем little-endian MH_MAGIC, CPU_TYPE_ARM 12, CPU_SUBTYPE_ARM_V6 6, 32-битные указатели, Darwin PCS, VFP без NEON. Linux armhf и ELF несовместимы. У старого dyld нужен LC_UNIXTHREAD, избегать LC_MAIN, chained fixups и новых форматов экспорта. Проверка заголовка необходима, но не доказывает допустимость каждой инструкции. Сравнить дизассемблирование, неопределённые символы и install names с системными библиотеками. [Mach-O](https://github.com/apple-oss-distributions/cctools/blob/main/include/mach-o/loader.h), [objc4](https://github.com/apple-oss-distributions/objc4). iOS использует современный для своего времени Objective-C runtime. Задавать целевую версию, явные ivar, retain/release и NSAutoreleasePool, исключить ARC, weak и новые селекторы.

## Бюджет
128 МиБ делят ядро, графика, SpringBoard и процессы. Фиксированный доступный лимит неизвестен. [XNU](https://github.com/apple-oss-distributions/xnu) даёт контекст для VM и memorystatus, версия ветки важна. Рассчитывать на завершение под давлением памяти, очищать кеши по memory warning, сохранять состояние при уходе в фон. Измерять resident_size через task_info, не путать с объёмом malloc. Один RGBA-буфер 320×480 занимает 600 КиБ, распакованный снимок 2048² занимает 16 МиБ.

[UIKit](https://developer.apple.com/library/archive/documentation/WindowsViews/Conceptual/ViewPG_iPhoneOS/) на главном потоке, UITableView с повторным использованием строк. Core Graphics для статической отрисовки, Core Animation для transform и opacity. Минимизировать полупрозрачные слои, тени и перерисовку. PowerVR MBX Lite предполагает OpenGL ES 1.1 с фиксированным конвейером, без обязательных шейдеров ES 2.0.

[touchHLE](https://github.com/touchHLE/touchHLE) реализует часть API ранних приложений. [QEMU](https://www.qemu.org/docs/master/system/target-arm.html) с ARM1176 позволяет исследовать инструкции при наличии подходящей машины. Ни один такой тест сам по себе не проверяет драйвер MBX, память и запуск на реальном iPhone 3G.

## Сеть и документы
Кандидаты — [Mbed TLS 3.6 LTS](https://github.com/Mbed-TLS/mbedtls/tree/mbedtls-3.6.0), [curl](https://github.com/curl/curl), [Mozilla CA через curl](https://curl.se/docs/caextract.html). Использовать обслуживаемые патч-релизы, проверить источник энтропии SecRandomCopyBytes, SNI, SAN, часы и цепочку. Собирать статически без ассемблерных оптимизаций до проверки ISA. Память измерять отдельно при разборе CA и handshake. Для HTTP/2 оценить nghttp2, HPACK и один поток. WebSocket требует ограничений фреймов, таймаутов и обработки ping.

[NetSurf](https://www.netsurf-browser.org/) предлагает модульный движок, libhubbub и libcss, потребует портирования фронтенда. [Dillo](https://github.com/dillo-browser/dillo) связан с FLTK, [Links](http://links.twibright.com/) требует графического драйвера и адаптации ввода. [litehtml](https://github.com/litehtml/litehtml) требует C++ runtime, контейнера рисования и собственной сети. Для первых замеров выгоден ограниченный потоковый режим чтения без JS и полного DOM.
