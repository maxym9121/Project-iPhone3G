# Контракты API

[legacy.h](compat/legacy.h) — точные сигнатуры, включая типы аргументов и результаты. [api.json](compat/api.json) — install names и разрешённые внешние имена. Следующий реестр применяется ко всем именам каждой строки. Версия означает стандарт или целевой профиль, не установленную версию библиотеки 8C148. Подтверждение интерфейса документацией не гарантирует присутствия на телефоне. Минимальную версию iOS для каждой функции без оригинальных заголовков не устанавливаем.

## Документированные интерфейсы

| Имена в заголовке | Контракт и источник |
|---|---|
| puts, exit, malloc, free, tmpfile, fputc, fgetc, fseek, fclose | C99, [POSIX.1-2008](https://pubs.opengroup.org/onlinepubs/9699919799/functions/contents.html). FILE используется только как указатель |
| socket, close, pthread_create, pthread_join | POSIX.1-2008, [socket](https://pubs.opengroup.org/onlinepubs/9699919799/functions/socket.html), [pthread_create](https://pubs.opengroup.org/onlinepubs/9699919799/functions/pthread_create.html), [Apple](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Multithreading/CreatingThreads/CreatingThreads.html) |
| sqlite3_open, sqlite3_exec, sqlite3_close | [SQLite C API v3](https://sqlite.org/cintro.html), без зависимости от версии файла БД |
| zlibVersion | [zlib 1.x](https://zlib.net/manual.html) |
| glGetString, glGetError | [Khronos ES 1.1](https://registry.khronos.org/OpenGL/api/GLES/gl.h) |

## Экспериментальная проекция на Darwin ILP32, iOS 4.2.1

| Имена | Источник и ограничение |
|---|---|
| objc_getClass, class_getName, sel_registerName, sel_getName | [Objective-C 2.0](https://developer.apple.com/documentation/objectivec/objective-c-runtime), указатели Class, SEL и id одинаковой ширины, точные исторические typedef требуют сверки |
| NSObject alloc/init/release, NSAutoreleasePool drain, NSString stringWithUTF8String:/length | [Foundation MRC](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/MemoryMgmt/Articles/mmRules.html), [NSString](https://developer.apple.com/documentation/foundation/nsstring), NSUInteger 32 бита |
| UIApplicationMain, UIApplication sharedApplication | [UIKit](https://developer.apple.com/documentation/uikit/uiapplicationmain%28_%3A_%3A_%3A_%3A%29-1yub7/). Передача имени делегата строкой |
| CFStringCreateWithCString, CFStringGetLength, CFRelease | [Core Foundation](https://developer.apple.com/documentation/corefoundation/cfstringcreatewithcstring%28_%3A_%3A_%3A%29), CFIndex как signed long |
| CGColorSpaceCreateDeviceRGB, CGColorSpaceGetNumberOfComponents, CGColorSpaceRelease | [Core Graphics](https://developer.apple.com/documentation/coregraphics/cgcolorspacecreatedevicergb%28%29), непрозрачный указатель |
| CALayer layer/setOpacity:/opacity | [QuartzCore](https://developer.apple.com/documentation/quartzcore/calayer/opacity?language=objc), float |
| EAGLContext initWithAPI:/setCurrentContext: | [EAGL](https://developer.apple.com/library/archive/documentation/3DDrawing/Conceptual/OpenGLES_ProgrammingGuide/WorkingwithOpenGLESContexts/Workingwit.html), ES1=1, BOOL моделируется signed char |
| UIWindow, UILabel, UIColor и UIView в исходном Mini | [UIKit](https://developer.apple.com/documentation/uikit), локальные объявления в native/mini.m, Frame не является SDK CGRect |

Darwin-специфичные непрозрачные типы pthread и FILE, числовые AF_INET/SOCK_STREAM и имена dylib предварительны. Внутренние символы dyld_stub_binder и __objc_empty_cache получены из импортов компилятора/линкера. Это не публичные API. Не подключать одновременно совместимые объявления и заголовки SDK с теми же именами. Неизвестный импорт останавливает проверку. Временные dylib лежат в _link_only, в пакеты включаются только явные продукты из графа. Проверка экспортов описана в [отчёте ABI](ABI_VALIDATION.md).
