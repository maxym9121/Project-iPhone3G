# Независимая проверка Stage 1.1

Объекты исследования — файлы коммита 9602af3 после подписи. Новый image32.py читает таблицы nlist, адреса сегментов, LC_UNIXTHREAD и export trie отдельно от audit.py и dyldinfo. Повторный разбор дал ARM 12/6, MH_EXECUTE, 0x40201 и точки входа 0x7f6c и 0x7c38. LLVM 15 в режиме arm1176jzf-s и Capstone декодируют 27 и 144 слова A32 после исключения литералов. Это две реализации декодирования, LLVM также входит в компилятор. Ограничения — форма stub_helper известна для данного ld64, косвенные переходы не доказаны, инструкция в намеренно ложной таблице данных может остаться незамеченной. Тестируется конкретный код, анализатор не предназначен для доверия произвольным программам.

### Вызовы и runtime

[ABI Apple ARMv6](https://developer.apple.com/documentation/xcode/writing-armv6-code-for-ios) допускает SP кратный 4 при вызове, r7 как FP и изменяемый r9. Clang -### показал apcs-gnu, soft, objc-runtime=ios-4.2.1. Это Darwin с передачей FP через целые регистры/стек, нельзя подставлять Linux EABI hard-float. start.s обнуляет r7, читает argc и argv до округления SP вниз по 8, вызывает main и exit. Входное состояние стека и инициализация окружения без штатного crt1 на 8C148 ещё не подтверждены. Сравнение — [dyldStartup.s](https://github.com/apple-oss-distributions/dyld/blob/dyld-195.6/src/dyldStartup.s).

У Mini найдены __objc_classlist, class_ro_t, MiniDelegate и applicationDidFinishLaunching: с типом v12@0:4@8. IMP соответствует символу и инструкции. [objc4-493.9](https://github.com/apple-oss-distributions/objc4/blob/objc4-493.9/runtime/objc-runtime-new.h) служит ориентиром для формата. Frame из четырёх float имеет ту же раскладку, что и две пары CGPoint/CGSize на 32 битах, но это другое имя и кодировка типа. objc_msgSend получает self, _cmd, x и y через r0–r3, ширину и высоту через стек. Мок не реализует регистрацию, наследование, autorelease, обработку отсутствующего селектора и callback из UIApplicationMain. Не доказаны наличие __objc_empty_cache, все селекторы и поведение без rootViewController.

### Загрузка

* [dyld-132.13](https://github.com/apple-oss-distributions/dyld/blob/dyld-132.13/src/ImageLoaderMachO.cpp) и [195.6](https://github.com/apple-oss-distributions/dyld/blob/dyld-195.6/src/ImageLoaderMachO.cpp) обрабатывают LC_DYLD_INFO_ONLY. Неизвестные команды с LC_REQ_DYLD фатальны. У LC_FUNCTION_STARTS и LC_DATA_IN_CODE этот бит отсутствует. Это аргумент в пользу совместимости, но не испытание точного dyld и ядра. Нет LC_MAIN, LC_BUILD_VERSION и chained fixups.
* [Листинг Mini](release/Mini.audit) показывает non-lazy __objc_classrefs, __objc_data и dyld_stub_binder, lazy _UIApplicationMain, _exit, _objc_msgSend. Эмулятор заранее записывает адреса в слоты, пропускает helper, настоящие ленивые привязки и поиск по ordinal. Проверка экспортов требуется на оригинальных библиотеках. Сгенерированные заглушки не воспроизводят их версии и реэкспорты.
* ldid создаёт ad hoc SHA-1, 4096 байтов на страницу, CodeDirectory 0x20400. Совпадение девяти хешей на файл не доказывает принятие новой версии старым ядром, доверие к подписи или покрытие Info.plist. Сравнить с [XNU](https://github.com/apple-oss-distributions/xnu/tree/xnu-1504.15.3) и [исторической линией ldid](https://github.com/tpoechtrager/ldid/blob/master/ldid.cpp). При отказе сначала сохранить журнал.
* DEB состоит из ar 2.0, control.tar.gz и data.tar.gz USTAR с обычными путями и правами 0755, без zstd и скриптов. [Формат Debian](https://manpages.debian.org/dpkg-dev/deb.5.en.html). Старый dpkg, архитектурная политика конкретного jailbreak и обновление кеша иконок требуют телефона.

### Идентификация платформы

[Каталог IPSW](https://ipsw.me/iPhone1%2C2/) указывает iPhone1,2_4.2.1_8C148_Restore.ipsw. Не перепутать с 3GS. Архивы [Libsystem-125](https://github.com/apple-oss-distributions/Libsystem/tree/Libsystem-125), [ld64-123.2](https://github.com/apple-oss-distributions/ld64/tree/ld64-123.2), [cctools-782](https://github.com/apple-oss-distributions/cctools/tree/cctools-782) и [переход GCC 4.2 → LLVM GCC/Clang](https://developer.apple.com/library/archive/documentation/CompilerTools/Conceptual/LLVMCompilerOverview/index.html) дают исторический контекст. Нельзя приравнивать теги macOS к сборке телефона. Точные версии ядра, dyld, objc4, libSystem и закрытых Foundation, UIKit, CoreGraphics, QuartzCore, OpenGLES на iPhone1,2 не установлены. Получить uname -a, CFBundleVersion и LC_ID_DYLIB с устройства, сверить ProductBuildVersion. Для прав на SDK см. [ограничения Apple](native/README.md). Публичная доступность IPSW сама по себе не даёт разрешения на извлечение и публикацию.

### Локальные данные

Достаточно законно доступной распакованной копии системных файлов в .local/root. Скрипт ничего не распаковывает из зашифрованного образа. Для исследования подойдёт также iPhoneOS4.2.sdk из Xcode 3.2.5 из [Apple Downloads](https://developer.apple.com/download/all/) в разрешённой среде. SDK и прошивка не нужны для тестов. Не добавлять файлы в Git.

```
python native/image32.py out/native/Mini.app/Mini --root .local/root
python native/image32.py .local/dyld_shared_cache_armv6
python native/image32.py .local/dyld_shared_cache_armv6 --image /usr/lib/libSystem.B.dylib
```

Чтение thin и big-endian FAT32 со срезом ARMv6, старого индекса dyld_v1 и встроенных образов с абсолютными файловыми смещениями. Только несмещённые 32-битные class_ro и прямые методы экземпляров. Не реализованы восстановление оптимизированных указателей, рекурсивный реэкспорт, категории и сравнительный анализ селекторов. not found требует проверки реэкспортов, unavailable означает отсутствие файла. Формат [shared cache](https://github.com/apple-oss-distributions/dyld/blob/main/include/mach-o/dyld_cache_format.h) менялся. [DyldExtractor](https://github.com/arandomdev/DyldExtractor) и [dsc_extractor](https://github.com/apple-oss-distributions/dyld/blob/main/other-tools/dsc_extractor.cpp) не подтверждены для armv6. Для [QEMU versatilepb](https://www.qemu.org/docs/master/system/arm/versatile.html) нужна отдельная модель периферии iPhone, поэтому проверка CPU выполняется в Unicorn.


Обнаруженная неоднозначность: байты 40 f2 00 00 могут означать Thumb-2 MOVW в состоянии T или допустимую условную инструкцию A32 в состоянии ARM. Нельзя определять Thumb простым поиском байтов. Проверяются CPSR.T, флаги символов, ветвления и состояние процессора при исполнении.
