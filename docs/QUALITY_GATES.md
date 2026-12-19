# Инструментальные проверки качества (необязательный этап CI)

Базовый `scripts/ci_check.py` (UTF-8, документация, сборка, числа тестов, T8,
ctest) остаётся обязательным и быстрым. Документ описывает дополнительный
«ночной»/ручной этап. Все отчёты пишутся в `build*/` или `tmp/` и не
коммитятся.

## 1. Инструментальное покрытие (gcov)

```powershell
python scripts/coverage_report.py --build-dir build_coverage --jobs 8 --test-jobs 1
```

Скрипт конфигурирует отдельную сборку с `-DBR_COVERAGE=ON` (`--coverage -O0 -g`),
собирает её, запускает `ctest` с `-j 1` (чтобы не терять счётчики gcov) и
агрегирует JSON-вывод gcov. В отчёт входят только исходники `src/`, тестовые
файлы (`*_tests.cpp`, `cli_tests*`, `all_tests.cpp`, `campaign_smoke.cpp`)
исключены. `build/` не трогается. Сводка по умолчанию —
`build_coverage/coverage_summary.md` и парный `.json`.

Базовый замер 2026-12-20 (Windows 11, AMD64, 16 логических ядер, g++ 16.2.0,
ctest 1 поток, 110 с):

| Каталог `src/` | Строк | Покрыто | Доля |
|---|---:|---:|---:|
| core | 11 622 | 10 248 | 88,18% |
| data | 1 672 | 1 523 | 91,09% |
| editor | 1 180 | 208 | 17,63% |
| game | 10 353 | 7 670 | 74,08% |
| render | 1 632 | 682 | 41,79% |
| ui | 5 412 | 3 137 | 57,96% |
| **Всего** | **31 871** | **23 468** | **73,63%** |

Покрытие — строки с ненулевым счётчиком; это не гарантия отсутствия ошибок.
Базовый замер сохраняется в `tmp/code_audit_2026-12-19/logs/coverage_summary.md`.

## 2. Санитайзеры (ASan/UBSan)

```powershell
python scripts/sanitizer_smoke.py            # SKIP, если тулчейн не умеет
python scripts/sanitizer_smoke.py --require  # ошибка, если недоступно
```

В CMake добавлена опция `-DBR_SANITIZE=ON` (`-fsanitize=address,undefined
-fno-omit-frame-pointer -g`). Скрипт сначала компилирует и запускает
маленькую пробу, затем (если рантаймы есть) собирает `build_sanitize` и
прогоняет `ctest -j 1`.

**Текущее ограничение (2026-12-20):** в `toolchain/w64devkit` нет
`libasan`/`libubsan`/`libtsan` и нет clang; проба завершается `SKIP:
тулчейн не поддерживает ASan/UBSan`. На Linux/Clang CI с установленными
рантаймами этап нужно запускать с `--require`. Без санитайзеров Windows-
сборка не проходит эту проверку, и это указано явно, а не скрыто.

## 3. Fuzz-smoke загрузчиков

```powershell
python scripts/fuzz_smoke.py --cases 30 --seed 20261220
```

Детерминированно мутирует базовый сейв (генерируется через `--headless`),
JSON-уровень `assets/levels/level_human_01.json` и карту
`assets/data/maps/w101_s4.brmap`: обрезка, случайные байты, удаление/
вставка, мусорный файл, порча диапазона. Каждый случай запускается
отдельным процессом `blackraven.exe` с dummy SDL; штатная ошибка загрузки
(exit 1) и штатная загрузка (exit 0) допустимы, иной код или таймаут —
дефект. Временные файлы — в `tmp/fuzz_smoke/` (игнорируется git).

Базовый прогон 2026-12-20: seed 20261220, 30 случаев — **27 штатных exit 1,
3 штатных exit 0, 0 падений, 0 таймаутов**. Отчёт —
`tmp/code_audit_2026-12-19/logs/fuzz_smoke_report.md`. Это дымовой
детерминированный тест, а не полноценный coverage-guided фаззер.

## 4. Замеры производительности

```powershell
python scripts/perf_bench.py --repeats 3
```

Замеряет wall-clock одного процесса (запуск + загрузка + работа) при dummy
SDL: `--validate-data`, `--headless 200` и `1000` на миссии 1, `--save-test`,
`--campaign-smoke`, `--core-test-shard 0`. Базовый замер 2026-12-20
(Windows 11, AMD64 Family 25 Model 117, 16 логических ядер, Release-сборка
из `build/`, 3 повтора; числа зависят от машины):

| Сценарий | median, мс | min, мс | max, мс |
|---|---:|---:|---:|
| validate_data | 26,0 | 23,5 | 26,6 |
| headless_200 | 21,3 | 20,8 | 22,8 |
| headless_1000 | 23,6 | 22,5 | 25,6 |
| save_test | 114,8 | 109,3 | 115,2 |
| campaign_smoke | 6 515,8 | 6 478,6 | 6 896,2 |
| core_test_shard0 | 308,5 | 300,7 | 310,2 |

Полные результаты — `tmp/code_audit_2026-12-19/logs/perf_report.md` и
`perf_report.json`. Это ориентир для регрессий, не норматив.

## 5. Рекомендуемый ночной этап CI

1. `python scripts/ci_check.py build --no-clean -j 4` — обязательный быстрый шлюз.
2. `python scripts/coverage_report.py ...` — отчёт покрытия (сборка `build_coverage`, ~2 мин).
3. `python scripts/fuzz_smoke.py --cases 30` — дымовой фаззинг загрузчиков.
4. `python scripts/perf_bench.py --repeats 3` — замеры и сравнение с прошлым прогоном.
5. `python scripts/sanitizer_smoke.py --require` — только на образе с установленными ASan/UBSan.

Внешний CI-конфиг в репозитории отсутствует; шаги выше — готовые команды для
подключения к любому CI. Успешный fuzz-smoke и покрытие не отменяют ручную
GUI-проверку.
