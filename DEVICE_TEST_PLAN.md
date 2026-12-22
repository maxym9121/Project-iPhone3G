# Stage 1.3 • обязательные физические испытания

Без телефона проверены только построение команд, запрет внешнего адреса, проверка версии и явное подтверждение удаления через фикстуры. Проверенной версии libimobiledevice для 8C148 в этой среде нет. Нужны доверенный USB-хост с драйверами, [libimobiledevice](https://libimobiledevice.org/docs/libimobiledevice/1.3.0/index.html), [libusbmuxd](https://github.com/libimobiledevice/libusbmuxd/blob/master/docs/iproxy.1), установленный на телефоне SSH, проверенные ключи хоста и вход по ключу mobile и root. Не отключать проверку ключа хоста или TLS. Если старый lockdown не поддерживается, зафиксировать ошибку и использовать SSH по доверенной локальной сети. Восстановление и перепрошивку не выполнять.

После [сборки](TOOLCHAIN.md) использовать из корня PowerShell с настроенным PYTHONPATH. Подставить свой UDID, не публиковать его. Если в Windows 11 нет idevice_id, list вызывает pnputil для подключённых USB и показывает только идентификаторы продуктов Apple. Этот режим не определяет модель, UDID, состояние доверия и версию ОС.

```powershell
python native/device.py list
python native/device.py info --udid $id
python native/device.py tunnel --udid $id
# В другом окне
python native/device.py status
python native/device.py status --host 192.168.1.25 --port 22
python native/device.py logs --udid $id
python native/device.py crash --udid $id
python native/device.py install --name ConsoleHello --apply
python native/device.py run --name ConsoleHello
python native/device.py remove --name ConsoleHello --apply
```

Туннель привязан к 127.0.0.1:2222, логи и туннель остановить Ctrl+C. SSH-команды сверяют sysctl hw.machine и SystemVersion.plist с iPhone1,2 / 4.2.1 / 8C148. status выводит версию ядра, df, vm_stat (если доступен), системные пути и каталог кешей. Свободная память оценивается по числу свободных страниц и размеру страницы из vm_stat. Отсутствие отдельного файла не доказывает отсутствия библиотеки в кеше. [Crash reports](https://github.com/libimobiledevice/libimobiledevice/blob/master/tools/idevicecrashreport.c) сохраняются в out/crashes с -k, исходники на устройстве сохраняются. Логи считать приватными.

Установка ограничена диагностическими проектами release, при конфликте путей останавливается. Передаётся проверенный пакет через stdin SSH во временный файл. Сначала проверить резервную копию и возможность удаления. По одному приложению за раз, сначала ConsoleHello. Для UIKitTest обновить uicache под mobile, запускать через SpringBoard. Это короткий тест делегата с явным завершением процесса, stdout при запуске с иконки может быть недоступен. Дополнительно испытать [Mini](native/README.md).

| Диагностика | Условие PASS |
|---|---|
| ConsoleHello | puts вывел Hello, iPhone 3G! |
| FoundationTest | NSString из abc имеет длину 3 |
| ObjectiveCRuntimeTest | найдены NSObject, селектор init и первые буквы имён |
| MemoryTest | запись блока 4096 байтов и проверка краёв |
| AllocatorTest | bump-арена и пул фиксированных блоков без перекрытия канареек |
| AllocProbeTest | TLSF-пул, арена и пул слотов: канарейки без перекрытия, изолированные дыры не обслуживают крупные запросы, после освобования всё с сливается, инварианты TLSF выполнены |
| LZ4Test | блочное сжатие и распаковка LZ4: round-trip совпадает на четырёх паттернах данных и размерах 1–16384, повреждённый поток не выдаёт ложное совпадение, недостаточная capacity возвращает отказ |
| StreamTest | потоковый CRC-32 при порциях 64–4096 совпадает с целым буфером; LZ4 round-trip целого режима и независимых блоков 512 совпадает, сумма размеров блоков согласована |
| CryptoTest | официальные векторы FIPS-197 (AES-128/192/256) и RFC 8439 (блок-функция и шифрование ChaCha20) проходят; round-trip AES и ChaCha20 на статическом буфере возвращает исходные данные |
| TLSFTest | корректное выравнивание, целостность блоков, исчерпание и слияние свободных блоков TLSF в статическом пуле |
| MemoryStringTest | C и A32 копирование, заполнение, длина и сравнение строк совпадают на граничных размерах и выравниваниях |
| DSPTest | C, intrinsic и A32 DSP-ядра (SAD8, dot16, обмен R/B, RGB565, насыщающее сложение, альфа-смешение) дают одинаковые результаты на выровненных и смещённых буферах, включая насыщение и крайние значения |
| ThreadTest | pthread_join получил указатель и значение 42 |
| FileSystemTest | временный файл, запись, позиционирование и чтение 42 |
| SQLiteTest | создание таблицы в памяти |
| SocketTest | открытие и закрытие TCP-сокета без подключения |
| UIKitTest | вызван делегат, sender равен sharedApplication |
| CoreGraphicsTest | цветовое пространство RGB имеет три компонента |
| CoreAnimationTest | чтение opacity возвращает 0.5 |
| OpenGLESTest | текущий контекст ES1, доступна строка GL_VERSION, GL_NO_ERROR |

Ожидается журнал START → PASS и код 0. FAIL с кодом 1 означает отрицательную проверку. Отсутствие START, сигнал, отказ SSH или dyld учитывать отдельно. Записывать время, версию ОС, пакет, код, stdout, stderr и crash log для каждого прогона. Повторить после холодного старта.
