# PROGRESS — Stage 1.2j-1 «Advanced cryptography» (субагент crypto-aes-chacha)

Обновляется после каждого значимого шага. Дата последнего обновления: 2026-12-23, ~23:30.

## 1. Статус по пунктам брифа

| Пункт | Статус | Что сделано |
|---|---|---|
| 1. SHA-1 asm | ГОТОВ | ossl_sha1_armv4.S (конвейер, 4 однолитеральных пула .LK_* + сигнатура в jt32-регионах), обёртка crypto_ossl_sha1_hash (padding в C, блоки в asm), векторы RFC 6234 (asm==C==python, свип n=0..1000 в госте) |
| 2. SHA-256 asm | ГОТОВ | ossl_sha256_armv4.S (регион K256+терминатор), C-референс research/cryptoarm_sha256.c/.h (RFC 6234 тесты 1,2,4 в госте; тест 3 million-a — sha256_selftest_big только на хосте), обёртка crypto_ossl_sha256_hash |
| 3. Poly1305 asm | ГОТОВ | ossl_poly1305_armv4.S (только хвостовая сигнатура в jt32; r9 легален в Apple ABI), streaming-обёртка init/update/final (pad=1 для полных блоков, pad=0 для хвоста с 0x01), C-референс cryptoarm_poly1305.c/.h (RFC 8439 §2.5.2 + A.3 #1,2,4,5-9), контекст 60+16 Б |
| 4. AES-CTR | ГОТОВ | cryptoarm_ctr.c/.h над СУЩЕСТВУЮЩИМ AES (оба пути: portable C и asm через crypto_ossl_aes_*), ширина счётчика 128 (NIST SP 800-38A F.5) и 32 (RFC 3686 §4, GCM), векторы F.5.1/3/5 + RFC 3686 #1,3,9 через ОБА пути, документировано в .h |
| 5. GHASH asm+C | ГОТОВ | ossl_ghash_armv4.S (rem_4bit в jt32), C-референс cryptoarm_ghash.c (spec-алгоритм + портированный из OpenSSL gcm128.c gcm_init_4bit с ARM-свапом — provenance в README), векторы McGrew-Viega cases 2,3,4,14 + cross-check entry4, asm==C equality. rem_4bit — публичная таблица; Htable — key-dependent (строится из ключа ДО любых данных сообщения; не data-dependent) — задокументировано |
| 6. AES-GCM | ГОТОВ | cryptoarm_gcm.c (CTR-32 + GHASH + tag, CT-сравнение тега, decrypt только после успешной проверки, IV=12 fast path + GHASH-J0 для остальных), векторы McGrew-Viega cases 1-5,13-16 через оба пути; asm-путь GCM использует asm-AES + asm-GHASH |
| 7. Montgomery | ГОТОВ (negative result) | armv4-mont.S НЕ переносится: без BN-слоя нет измеримого потребителя и вектор-проверяемого результата; задокументирован кандидатом на RSA в README («Not vendored here»), исходник в .local/vendor_survey уже зеркалирован и хеширован |
| 8. TLS-читаемость | ГОТОВ | research/cryptoarm_tls_notes.md: покрытие (AES-GCM/ChaCha20-Poly1305/SHA-256), пробелы (HMAC-SHA-256, HKDF, X25519/ECDSA/RSA, сертификаты), честные CT-ограничения |

## 2. Изменённые/созданные файлы (все — моя зона)

Изменены:
- research/vendor/openssl-arm/convert_from_netbsd_pregen.py (4 новые конверсии; byte-stable для старых двух)
- research/vendor/openssl-arm/README.md (provenance 4 файлов + gcm128.c, адаптации, API, CT, negative result)
- research/cryptoasm.c / cryptoasm.h (обёртки sha1/sha256/poly1305/ghash + crypto_ossl_selftest_1_2j, коды 30-38)
- diagnostics/CryptoTest.c (зонды 1.2j-1 + diagnose коды 30-38)
- native/tests_crypto.py (строки, пиннинг к хосту, кэпы Meter)

Созданы:
- research/vendor/openssl-arm/ossl_sha1_armv4.S, ossl_sha256_armv4.S, ossl_poly1305_armv4.S, ossl_ghash_armv4.S (генератор)
- research/cryptoarm_sha256.c/.h, cryptoarm_poly1305.c/.h, cryptoarm_ghash.c/.h, cryptoarm_ctr.c/.h, cryptoarm_gcm.c/.h
- research/cryptoarm_bench.c (хост-харнесс; шим out/exp/j1_crypto/host/ossl_host_shim.c)
- research/cryptoarm_tls_notes.md
- diagnostics/projects_j1_crypto.json (ИЗОЛИРОВАННАЯ копия манифеста для параллельной разработки; CryptoTest расширен моими источниками; НЕ интегрирована в общий projects.json — на усмотрение координатора при интеграции)
- research/vendor/openssl-arm/PROGRESS.md (этот файл)

## 3. Последние прогоны

- Хост (MinGW, ПК-категория): сборка+прогон `gcc -O2 -std=c11 -Wall -Wextra -Werror -fno-strict-aliasing -Iresearch research/cryptoarm_bench.c research/crypto.c research/crypto_selftest.c research/sha1.c research/cryptoarm_sha256.c research/cryptoarm_poly1305.c research/cryptoarm_ghash.c research/cryptoarm_ctr.c research/cryptoarm_gcm.c out/exp/j1_crypto/host/ossl_host_shim.c -o out/exp/j1_crypto/host/cryptoarm_bench.exe && ./out/exp/j1_crypto/host/cryptoarm_bench.exe` — ВСЕ selftest=0, META-референсы: sha256_ct=3790, sha1_ct=2624, poly1305_tag=2027, ghash_ct=2544, ctr_ct=522772, gcm_ct=522524; ПК-нс/Б: sha256 4.88, sha1 7.32, poly 4.88, ghash 80.57, ctr 41.50, gcm 126.95.
- Гость: `PYTHONPATH=.local/runtime python native/tests_crypto.py` — Release+Debug: тест guest_vectors_and_roundtrips ПРОЙДЕН (41 строка, все гейты, векторы, asm==C, гость==хост по 4096-чексуммам). Counter_matrix упал на ОШИБКЕ ГЕЙТА (не данных): sha256_hash/openssl_armv4_asm row set — гейт ждал asm-строки у семей с единым C+asm зондом. Лог: C:\Users\maxym9121\AppData\Local\Temp\claude\...\tasks\bujyvgyxm.output (1337 c).
- Точечные замены (release): ossl_selftest rc=0 hooks=6 489 350; gcm_selftest_c 4 745 844; gcm_selftest_asm 503 241 (asm-GHASH в GCM дал 9.4x); ctr_c 243 283; ctr_asm 77 173; ghash_selftest 458 009; poly1305 14 693; sha256 59 685.

## 4. Точка возобновления

1. Рефактор CryptoTest.c: разбить зонды sha256_hash/sha1_hash/poly1305/ghash на пары _c_roundtrip/_asm_roundtrip (чистая метрология asm vs C).
2. Обновить tests_crypto.py (строки ~57: 2+1+4+8 + 12 пар×4/2 размеров), гейт counter_matrix (impl-фильтры по факту), row count.
3. Перегнать: `PYTHONPATH=.local/runtime python native/tests_crypto.py > out/exp/j1_crypto/suite.log 2>&1` (Release+Debug, ~20-40 мин).
4. Замерить diagnose() (release+debug) для отчёта о бюджете tests_platform: ожидаемо ~7M release / ~35M debug против лимита 16M — ПОДНЯТЬ БЮДЖЕТ координатору (числа уточнить).
5. Финализировать README Verification status числами, финальный отчёт по структуре брифа.

## 5. Ключевые технические факты (для отчёта, не терять)

- Векторы взяты из первоисточников дословно: RFC 6234 §8.5 hashes[] (rfc-editor.org, SHA-256), RFC 8439 §2.5.2+A.3 (rfc-editor.org), SP 800-38A F.5 (nvlpubs.nist.gov PDF), RFC 3686 §6 (rfc-editor.org), McGrew-Viega GCM spec Appendix B (csrc.nist.gov gcm-revised-spec.pdf через web.archive.org). FIPS 180-4 примеров не содержит (перенесены на CSRC/SHAVS) — primary source RFC 6234.
- Сгенерированные .S: ISA-аудит чист; data-in-code регионы обязательны, ld64 отвергает пересечение атомов (метка = атом); у sha1 метки и .word на одной строке апстрима — конвертер делит строку; у K256 конец региона = следующая #if-строка (маркер ".word 0" ловил первый .word таблицы).
- Найденные и исправленные баги: sha1/sha256 wrapper — не копировал хвост сообщения в паддинг-блок и стирал 0x80 (двойное зануление) — исправлено, свип n=0..1000 == python hashlib; sha256_final — хвост буфера не сбрасывался через update — переписан на прямую обработку блоков; gf128_mul — направление битового сдвига (дважды) — исправлено; GCM — CTR начинался с J0 вместо incr32(J0) и GHASH в decrypt шёл после расшифровки — исправлено (SP 800-38D порядок: GHASH по шифртексту ДО keystream); gcm_init — H считался от неинициализированного блока.
- Размеры __text (статика, объекты release): sha1 1508, sha256 4244, poly1305 912, ghash 848 (aes 5372, chacha 2056 для справки).
- Контексты: poly1305 60+16 Б; sha-обёртки 512 Б static scratch каждая; sha256_ctx 108 Б; cryptoarm_ctr_ctx 792 Б; cryptoarm_gcm_ctx 1008 Б (оба расписания AES + Htable 256 Б).
- CT: SHA/Poly CT по построению (Poly с оговоркой про limb-timing, не про ARM1176); GHASH НЕ CT (Htable по нибблям Xi); AES НЕ CT (T-таблицы) — всё в README.
