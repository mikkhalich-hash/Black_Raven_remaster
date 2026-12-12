# Задание: раскатка primitive-загрузчиков

> **Выполнено; историческая запись.** Гейт 54/54 на момент задания; сейчас
> 74/74 (см. [`BETA_STATUS.md`](BETA_STATUS.md)).

Статус: **выполнено**. Теги: `pre-primitives`, `primitives-migrated`,
`wrappers-removed`, `werror-all`. Итог: 13 primitive-загрузчиков на
`tl::expected`, старые обёртки удалены, `-Werror` на всех целях,
`ctest` 54/54, `ci_check.py` exit 0.

## Цель

13 primitive-загрузчиков → `tl::expected<T, LoadError>`; старые строковые
обёртки удалить; `-Werror` на всех целях; поведение на реальных ассетах
не меняется.

## Очередь

1. tasks
2. terrain
3. resources
4. tech
5. spells
6. units (loadUnitCatalog)
7. tileRoles (внутри content.cpp)
8. mission
9. tileRects
10. buildingFrames
11. rules
12. tileset (бинарь)
13. map (бинарь)

## Шаблон модуля

1. Прочитать `.h`/`.cpp`; выписать все `return` и их условия.
2. `[[nodiscard]] tl::expected<T, LoadError> loadX(...)` + старая обёртка.
3. JSON → `loadJsonFile`; бинарь → `NotFound`/`IoError`/`ParseError`/`Unsupported`.
4. Ошибки: `LoadError{code, path, field, message}`; путь не в `message`.
5. `content.cpp`: `fromStr` → `fromErr` (3 строки).
6. Внешние вызывающие (`savegame`, `main`, `missions`, тесты) — в том же модуле.
7. Фикстуры `tests/data/<module>/` + паритет `--<module>-parity`.
8. `docs/ERRORS.md` — короткая секция.
9. Гейт: `ci_check.py`, `ctest`, `--validate-data`, `--level 1 --shot`.
10. Два коммита: код; тесты+docs.

## Фазы

- Фаза 0: baseline, тег `pre-primitives`.
- Фаза 1: 13 модулей.
- Фаза 2: удалить 20 обёрток, `fromStr`, обновить `loadContent`-вызовы и
  паритеты (golden typed), тег `wrappers-removed`.
- Фаза 3: починить 30 предупреждений в `src/data/level_json.cpp`;
  `-Werror` для `brdata`, `brrender`, `blackraven`, `braeditor`; тег `werror-all`.
- Фаза 4: docs/CI (проверка наличия parity-тестов в `ctest -V`).

## Инварианты

- Только `edit`/`write` для кириллицы; проверять UTF-8.
- Не менять `loadLevelLimits` и `data::loadLevelJson` в этой задаче.
- После восстановления файла из бэкапа удалять `.obj` (mtime-ловушка).
- Не подгонять ожидания тестов под расхождения — разбираться.
