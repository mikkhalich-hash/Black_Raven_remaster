# Задание: стадия 2 — завершение load* и качество ошибок

> **Выполнено; историческая запись.** Гейт 55/55 на момент задания; сейчас
> 76/76 (см. [`BETA_STATUS.md`](BETA_STATUS.md)).

Статус: **выполнено**. Теги `loaders-complete`, `werror-strict`.
Итог: `loadLevelLimits`, `level_file`, `loadUnitSheets` (удалён),
`data::loadLevelJson` (LevelDocument) типизированы; golden-тесты
`--golden-loaders`; `-Wunused-parameter` включён; CI проверяет
маркеры ключевых тестов; `ctest` 55/55.

## Цель

1. Типизировать оставшиеся core-загрузчики: `loadLevelLimits`,
   `level_file`, `loadUnitSheets` (решить: удалить или типизировать).
2. `data::loadLevelJson` → `expected<LevelDocument, LoadError>`.
3. Golden-тесты вместо тавтологичных паритетов; заполнить `field`/`code`.
4. Убрать глобальный `-Wno-unused-parameter`.
5. docs/CI/теги.

## Порядок

A1. loadLevelLimits → expected.
A2. loadLevelFileFromJson / loadLevelFile → expected.
A3. loadUnitSheets: удалить (0 вызовов) или типизировать + тест.
B1. data::loadLevelJson → expected<LevelDocument, LoadError>.
C2. Golden-тесты (данные при успехе, code/field при провале).
C1. field/code для mechanical-модулей.
D. Убрать -Wno-unused-parameter, починить предупреждения.
E. docs/ERRORS.md, ci_check (все parity-маркеры), теги
   loaders-complete, werror-strict.

## DoD

- `grep '^std::string load' src/core` — только осознанные исключения.
- Ни одного тавтологичного паритета.
- `-Wno-unused-parameter` отсутствует; `-Werror` зелёный.
- ctest ≥54, ci_check exit 0, smoke.
