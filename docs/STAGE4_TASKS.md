# Задание на стадию 4: версионирование сейвов, атомарность fog/groups, битые слоты, политика ошибок

> **Выполнено; историческая запись.** Гейт 55/55 на момент задания; сейчас
> 74/74 (см. [`BETA_STATUS.md`](BETA_STATUS.md)).

Статус: запланировано.

База: стадия 3 закрыта (`savegame` на `tl::expected`, точные `field`,
атомарность `state/content`), `ctest` 55/55, `ci_check.py` exit 0,
теги `savegame-typed`, `fields-precise`, `stage3-complete`.

## 1. Цель и границы

1. Формат сейва `blackraven.save/2`: writer пишет v2, loader читает v1
   и v2 с хуком миграции.
2. Атомарность `fog`/`groups` при ошибке `loadGame` — наравне с
   `state`/`content`.
3. `listSaveSlots` помечает битые слоты (`broken`, `error`), UI их
   показывает/дизейблит.
4. Решения по открытым вопросам `docs/ERRORS.md`: `detail`,
   локализация, агрегация предупреждений, `Unsupported` для схем;
   политика `field` документируется.
5. Тесты, docs, CI, теги.

**Вне scope:** изменение структуры payload (кроме версии), миграция
данных старше v1, переписывание UI меню сейвов.

## 2. Исходное состояние (факты)

| Что | Где |
|---|---|
| writer пишет `"blackraven.save/1"` в root и payload | `savegame.cpp:53`, `:335` |
| loader принимает только `/1`, иначе `Unsupported` | `savegame.cpp:376-381` |
| `fillSlotSummary` при ошибке парсинга ставит `title = path`, без флага | `savegame.cpp` |
| `SaveSlotInfo` | `savegame.h`: path,title,exists,isQuick,isLatestQuick,tick,levelName,campaign,levelNumber,playerSide,savedAt,screenshot |
| `fog`/`groups` в `loadGame` обновляются до финального коммита | блоки `if (fog)` и `if (groups)` |
| схемы: `level_file` → `InvalidData`, `map`/`savegame` → `Unsupported` | `level_file.cpp:74`, `map.cpp` |
| `Content::warnings` | `std::vector<std::string>` |
| открытые вопросы | `docs/ERRORS.md` §8 |

## 3. Фаза A — формат `blackraven.save/2` (2–3 ч)

### A1. Константы и общий валидатор конверта
- В `savegame.h` (или `savegame_codec.h`):
  ```cpp
  inline constexpr const char* kSaveFormatV1 = "blackraven.save/1";
  inline constexpr const char* kSaveFormatV2 = "blackraven.save/2";
  ```
- Вынести из `loadGame` проверку конверта в
  `expected<void, LoadError> validateSaveEnvelope(const json::Value& root,
  const std::string& path)`:
  - `format` отсутствует/чужой → `Unsupported`, `field = "format"`;
  - `payload` отсутствует → `ParseError`, `field = "payload"`;
  - CRC не совпал → `InvalidData`, `field = "crc"`.
- Использовать в `loadGame` и (позже) в `listSaveSlots`.

### A2. Writer v2 + reader v1/v2
- `saveGame` пишет `kSaveFormatV2` в root и payload.
- `loadGame`:
  - принимает `kSaveFormatV1` и `kSaveFormatV2`;
  - CRC проверяется по **сохранённому** payload до миграции;
  - `migrateSavePayload(json::Value& payload, int fromVersion)` — пока
    no-op хук с комментарием, куда добавлять поля v2; вызывать только
    для v1.
- `format` в payload тоже обновить; при чтении v1 не требовать
  совпадения payload-формата.

### A3. Тесты
- v2 round-trip (существующий `--save-test`).
- **v1-совместимость:** сгенерировать v2-сейв, заменить все
  `"blackraven.save/2"` на `/1`, загрузить — успех, `dumpSim` совпадает.
- `/99` → `Unsupported`.
- CRC mismatch → `InvalidData` (уже есть).
- Отсутствие `payload` → `ParseError`.

**Коммиты:** `savegame: extract envelope validator`,
`savegame: format v2 with v1 migration hook`,
`tests: save v1 compatibility`.

## 4. Фаза B — атомарность `fog`/`groups` (2–3 ч)

### B1. Стадирование
- В `loadGame` вместо прямой записи в `fog`/`groups`:
  - `FogState stagedFog; bool hasFog = false;` — `initFog(stagedFog,
    content.map.width, height)`, `updateFog(...)`, восстановление `seen`;
  - `std::vector<int> stagedGroups[10];` — заполнять по
    `state.findUnit`, как сейчас.
- Ошибка `initFog` → `LoadError{InvalidData, path, "fog", "..."}`
  **до** коммита.
- В конце: `state/content` → затем `if (fog) *fog = std::move(stagedFog);`
  и копирование групп.
- Контракт в `savegame.h`: «при ошибке state, content, fog, groups не
  меняются».

### B2. Тесты
- Существующий CRC-тест уже проверяет `state/content`.
- Добавить «поздний» отказ: взять валидный сейв, испортить поле,
  валидируемое после блока fog/groups (например, `effects`,
  **пересчитать CRC**), проверить, что `fog.seen`/`groups` не изменились.
- Успешный путь: fog/groups восстанавливаются как раньше
  (`--save-test` уже покрывает).

**Коммиты:** `savegame: stage fog/groups until commit`,
`tests: late-failure atomicity`.

## 5. Фаза C — `listSaveSlots` и битые слоты (2 ч)

### C1. Модель
- В `SaveSlotInfo` добавить:
  ```cpp
  bool broken = false;
  std::string error;   // formatError(...)
  ```
- `fillSlotSummary`:
  - файл есть, но `validateSaveEnvelope` не прошёл → `broken=true`,
    `error=formatError(...)`, `title = prefix + ": повреждён"`;
  - отсутствие файла — как сейчас (`exists=false`).
- Проверять формат и CRC (10 файлов — недорого).

### C2. UI
- `main.cpp:708` и `session_commands.cpp:360/391`: битые слоты
  показывать с пометкой «повреждён» и `enabled=false` в `MenuItem`
  (если структура поддерживает), либо не включать в список с отдельным
  сообщением.
- `listSaveSlots` остаётся `vector<SaveSlotInfo>`, ошибки — в
  `SaveSlotInfo`.

### C3. Тесты
- Создать `quicksave_1.json` с чужим `format` и с битым CRC →
  `listSaveSlots()` возвращает слот с `broken=true`, `error` непуст,
  title содержит «повреждён».
- Валидный слот — `broken=false`.

**Коммиты:** `savegame: mark broken slots`,
`ui: disable broken save slots`, `tests: broken slot listing`.

## 6. Фаза D — открытые вопросы `docs/ERRORS.md` (3–4 ч)

### D1. Политика `field` (документ + проверки)
- Зафиксировать таблицу: `field` = имя ключа (`root`, `paths`, `mods`),
  id (`units`, `mission.zones[id]`), индекс (`rects[i]`), либо пусто для
  бинарных/конвертов.
- Правило: `message` без пути и без значения `field`; `path` всегда
  файл; `category` только агрегатор.
- Добавить в `docs/ERRORS.md` раздел «Политика field» и чеклист для
  новых загрузчиков.

### D2. Локализация
- Сообщения остаются русскими (UI/логи).
- Добавить `const char* errorCodeName(LoadError::Code)` (ASCII:
  `not_found`, `io_error`, `parse_error`, `invalid_data`, `unsupported`)
  в `core/error.h`.
- UI/тесты используют `code`, а не текст; код — стабильный контракт,
  текст — нет.

### D3. Агрегация предупреждений
- Решение: `Content::warnings` → `std::vector<LoadError>` (или
  `std::vector<LoadWarning>` с `code/field/message`), чтобы UI мог
  показывать структурировано.
- Обновить: `content.cpp` (моды, лимиты), `main.cpp` (печать), тесты
  (`warnings.size()`).
- Если объём велик — вынести в отдельный коммит и оставить строки до
  следующей стадии, но решение зафиксировать.

### D4. `Unsupported` для схем
- `level_file` schema mismatch → `Unsupported` (сейчас `InvalidData`
  через `bad`); `field = "schema"`.
- Проверить `level_json` (идёт через `level_file`), `map` (уже),
  `savegame` (уже).
- Golden-тест: `loadLevelFileFromJson` с
  `"schema":"black-raven.level/99"` → `Unsupported`, `field="schema"`.

### D5. `detail`
- Решение: **не добавлять**; `field` + `category` + `code` достаточно.
  Зафиксировать в docs, чтобы не возвращаться.

**Коммиты:** `core: errorCodeName + schema Unsupported`,
`docs: field policy and decisions`,
`content: warning errors (optional)`.

## 7. Тестовая матрица

| Проверка | Ожидание |
|---|---|
| v2 save → load | `dumpSim` совпадает |
| v1 (подменой строки) → load | успех, данные совпадают |
| `/99` | `Unsupported`, `field="format"` |
| CRC mismatch | `InvalidData`, state/content/fog/groups не изменились |
| поздний отказ (effects) с пересчитанным CRC | fog/groups не изменились |
| битый слот в `listSaveSlots` | `broken=true`, `error` непуст, title «повреждён» |
| `level schema /99` | `Unsupported`, `field="schema"` |
| `errorCodeName` | все 5 кодов непусты и стабильны |
| `--save-test`, `--core-test`, `--missions-test`, smoke save/load | exit 0 |

## 8. Порядок коммитов

1. `savegame: extract envelope validator (format/crc/payload)`
2. `savegame: format v2 writer + v1 reader/migration hook`
3. `tests: savegame v1 compatibility + format errors`
4. `savegame: stage fog/groups until commit`
5. `tests: late-failure atomicity for fog/groups`
6. `savegame: SaveSlotInfo.broken/error, validate slots`
7. `ui: show/disable broken save slots`
8. `tests: broken slot listing`
9. `core: errorCodeName + Unsupported for level schema`
10. `docs: field policy, localization, detail decision`
11. `content: warnings as LoadError` (если решено)
12. `docs/ci/tags` — маркеры новых тестов, теги `save-format-v2`,
    `atomic-fog-groups`, `slot-warnings`, `errors-policy`.

Каждый коммит — зелёный `ci_check.py`.

## 9. Риски и stop-условия

- **CRC и миграция:** проверять CRC по исходному payload до любых
  изменений; иначе v1-сейвы начнут «повреждаться».
- **Старые читатели:** после v2 старый exe не прочитает новые сейвы —
  ожидаемо; документировать.
- **`fog` staged copy:** `FogState` с векторами — копия небольшая; для
  256×256 приемлемо.
- **`listSaveSlots` + CRC:** 10 файлов на открытие меню; если заметно —
  кэшировать или проверять только формат.
- **`Content::warnings`:** смена типа затронет UI/тесты; если
  разрастается — вынести в отдельную стадию, но решение зафиксировать.
- **Не менять payload v2 без необходимости:** версия ради
  инфраструктуры, а не «на всякий случай».

## 10. Definition of Done

- [ ] writer пишет v2; loader читает v1 и v2; миграционный хук на месте.
- [ ] `loadGame` при любой ошибке не меняет `state/content/fog/groups`.
- [ ] `SaveSlotInfo.broken/error` заполняются; UI показывает/дизейблит
      битые слоты.
- [ ] `level_file` schema mismatch → `Unsupported`; `errorCodeName` есть.
- [ ] Политика `field`, локализация, агрегация и `detail` зафиксированы
      в `docs/ERRORS.md`.
- [ ] Тесты из матрицы зелёные; `ctest` ≥55; `ci_check.py` exit 0;
      smoke save/load.
- [ ] Теги `save-format-v2`, `atomic-fog-groups`, `slot-warnings`,
      `errors-policy`.

## 11. Первый шаг

Фаза A1: вынести `validateSaveEnvelope`, добавить константы формата и
использовать валидатор в `loadGame` (поведение не меняется), затем A2 —
writer v2 + чтение v1 с no-op миграцией и тест на подмену версии.

Статус: выполнено. Теги `save-format-v2`, `atomic-fog-groups`,
`slot-warnings`, `errors-policy`.
