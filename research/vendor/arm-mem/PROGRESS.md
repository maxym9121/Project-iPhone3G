# Stage 1.2j-4 PROGRESS — mem/str primitives (subagent armv6-memopt)

Обновляется после каждого значимого шага (директива координатора по устойчивости
к API-лимиту). Коммитов не делаю. Логи длинных прогонов: out/exp/j4_mem/*.log.

## Статус по брифу

| Пункт | Статус | Что сделано |
|---|---|---|
| strlen (NetBSD порт) | код написан, тесты не запускались | research/memopt_str.s `_mem_length_opt`: байт-выравнивающая головка + uqadd8/mvns/clz/rev word-цикл; provenance в шапке |
| strcmp (newlib адаптация) | код написан, тесты не запускались | research/memopt_str.s `_mem_compare_opt`: precheck первого байта, ldrd x2 при 8-выравнивании, joint byte head вместо down-align (page-safety), байт-цикл для разных классов выравнивания |
| strncmp | код написан, тесты не запускались | research/memopt_str.s `_mem_strncmp_opt` — собственный word-at-a-time с синдромом strcmp; байт-точен (чтения строго в [s,s+n)); NetBSD strncmp.S — байт-цикл ARM Ltd BSD-3 (не использован, слабее) |
| memcmp (arm-mem порт) | код написан, тесты не запускались | research/memopt_mem.s `_mem_memcmp_am`: полный порт memcmp-v6l (BSD-2), адаптации как в memarm.s 1.2i-1; ПРОВЕРЕНО: upstream read-exact (все чтения в [s,s+n), хвост ldrh/ldrb) — wrapper не нужен; возвращает знак -1/0/1 |
| memchr | код написан, тесты не запускались | research/memopt_str.s `_mem_memchr_opt` — собственный bounded uqsub8×2+orrs (двойной uqsub8 отсекает ложные срабатывания при c>byte); байт-точен |
| деление | asm написан, хост-проверка не сделана | research/memopt_div.s: CLZ-нормализованное (6 функций, семантика divstd: 0/0→0, rem(a,0)=a, INT_MIN/-1→INT_MIN); исправлен баг: r3 не инициализировался в bmi-путях |
| VFP-copy | asm написан, замеры не сделаны | research/memopt_vfp.s: 32/64/128Б × pld 0/1 (d0-d7, volatile); матрица выравниваний — в стенде |

## Изменённые/созданные файлы

- research/memopt_str.s (новый) — strlen/strcmp/strncmp/memchr
- research/memopt_mem.s (новый) — memcmp порт
- research/memopt_div.s (новый), research/memopt_div.h (новый) — деление
- research/memopt_vfp.s (новый) — VFP варианты
- research/memopt_manifest.json (новый) — ИЗОЛИРОВАННЫЙ манифест (projects.json не тронут: там править нельзя; MemoryStringTest-копия + memopt источники + -DMEMOPT_SOURCES + no_builtin divstd.c)
- research/memstr.h / research/memstr.c — C-референсы strncmp/memcmp/memchr + объявления
- diagnostics/MemoryStringTest.c — diagnose-добавления ПОД #ifdef MEMOPT_SOURCES (платформенный билд из projects.json их не компилирует — линковка не ломается; прямые вызовы, никаких blx)
- native/tests_memstr.py — манифест+out= изоляция, guard-матрица новых ops, деление (guest divstd-vs-memopt), diagnose-хуки, отчёт в out/exp/j4_mem/memopt_report.json (закреплённый out/research/memstr.json НЕ перезаписывается)

## Ключевые проектные решения (для отчёта)

1. Манифест-копия вместо projects.json (файл под запретом; параллельные агенты). Точка интеграции для главного агента: добавить memopt_*.s в sources MemoryStringTest в projects.json и решить, оставлять ли define MEMOPT_SOURCES.
2. Overread-политика: length/compare (word-пути) — word-granularity за NUL, но НЕ за границу страницы (прямые выровненные чтения; 4096 % 4/8 == 0); strncmp/memchr — байт-точные. В тестах гранулярность границ через OVERREAD-словарь.
3. memcmp-v6l upstream read-exact — единственное отклонение от upstream: символы/ELF-директивы (как memarm.s).
4. Деление: magnitude-adaptive k = clz(den)-clz(num) → k+1 итераций; adc-сдвиг частного через C от cmp.

## Последний прогон

- Пока не было успешного прогона тестов. Следующая команда:
  `PYTHONPATH=.local/runtime python native/tests_memstr.py` (из корня; python = Miniconda в PATH)
- Точка возобновления: запустить прогон, разбирать ошибки сборки/тестов по очереди
  (сборка манифеста → guard → деление → diagnose), затем --report, хост-проверка
  деления 200k+ пар (out/exp/j4_mem/divcheck), VFP-стенд, README-провенанс,
  финальный отчёт.
