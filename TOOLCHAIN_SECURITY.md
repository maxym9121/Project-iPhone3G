# Источники и доверие

Windows x64. Воспроизводимый набор фиксируется [setup.py](native/setup.py) и [requirements.txt](native/requirements.txt). Все хеши ниже SHA-256. Бинарные зависимости в репозиторий не входят.

| Компонент | SHA-256 |
|---|---|
| [WinCrossBinsAppleAll v1.3](https://github.com/LongDirtyAnimAlf/fpcupdeluxe/releases/tag/wincrossbins_v1.3) | e725309b966223725f786ff7dfdf3a69828e0eb71f5b7a3fd45bfe7a647c1cfc |
| clang.exe 15.0.7 | 036855de7fb97a2cfe1fa1ba46b020a5aae6ebd8c6afe8801f85d9240e3c16ee |
| libLLVM-15.dll | 100d22c1538920ed9ddfc5aa49acf8e5b17762c2f884727541d2a8987f591497 |
| ld.exe ld64-609 | 67943e4c51e65eb48aa096b7764d78d953a0400cce4e7484612868a216d8398d |
| dyldinfo.exe из того же архива | fa485a9d55326cfc2081c8677a03285e1335ec7b61bb943ebfd385b2e25b11c3 |
| machocheck.exe из того же архива | 1852c67270dffb9ceb73ed9fe4c14a020ae835601480d47052631f80d970fbf7 |
| [ldid 2.1.5-procursus8](https://github.com/ProcursusTeam/ldid/releases/tag/v2.1.5-procursus8) | 731054927436b05090e59ea58dd369eb11fcc4aab460c0ba1ae0c3a86b7ca475 |
| [Capstone 5.0.6](https://pypi.org/project/capstone/5.0.6/#files) py3-none-win_amd64 | 761c3deae00b22ac697081cdae1383bb90659dd0d79387a09cf5bdbb22b17064 |
| [Unicorn 2.1.4](https://pypi.org/project/unicorn/2.1.4/#files) cp37-abi3-win_amd64 | d7107500c64ce5c168fbff6bef9485b5db1350050036f4cea568650cf8bdbdf5 |

Значения архива и ldid получены при первой HTTPS-загрузке. Они фиксируют выбранные байты, происхождение независимо не удостоверено. Для колёс сверены метаданные PyPI и локальные файлы. Подпись поставщика и соответствие исходному коду не подтверждены. Локальной .local и системным Python, Git и ОС нужно доверять. Python 3.13.9 из имеющейся установки не входит в архив, его дистрибутив и точные версии инструментов GitHub runner не зафиксированы. Для автономной установки сохранить .local/apple.zip, .local/ldid.exe и .local/wheels/. Повторный запуск setup.py проверяет архивы, распаковывает инструменты и ставит wheels через pip --no-index. Для сборки без установки достаточно сохранённого окружения. Не переносить всю .local между пользователями.

Лицензии проектов: [LLVM](https://llvm.org/LICENSE.txt) Apache-2.0 с исключениями LLVM, [исходники Apple ld64](https://github.com/apple-oss-distributions/ld64) APSL-2.0, [ldid](https://github.com/ProcursusTeam/ldid) AGPL-3.0, [Capstone](https://github.com/capstone-engine/capstone) BSD, [Unicorn](https://github.com/unicorn-engine/unicorn) GPL-2.0 для ядра и BSD для привязок. Общая лицензия комплекта FPC, всех DLL, изменений порта и точная ревизия каждой утилиты не установлены. Не считать разрешением на распространение. Вспомогательные Git, SSH и libimobiledevice не устанавливаются скриптом.

Перед коммитом выполнить python native/guard.py после git add. Проверяется индекс Git, расширения, приватные пути, ключи, некоторые форматы токенов и точная пара ранее проверенных двоичных релизов. Это эвристика, она не обнаружит произвольную вставку SDK в текст или все виды секретов. GitHub Actions проверяет опубликованное дерево, поэтому локальная проверка до отправки важна. В CI нет ключей подписи, SDK, прошивки и подключения к телефону. Workflow проверяет тесты ARMv6 и неизменность Stage 1.1. При изменении инструментов пересмотреть хеши и содержимое архивов вручную.
