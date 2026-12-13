# Конвенция ошибок загрузчиков (черновик)

Статус: **документ, кода ещё нет**. Решение фиксируется здесь до пилота,
чтобы не переписывать все `load*` дважды.

## 1. Проблема

Сейчас загрузчики возвращают `std::string` (пустая строка — успех) либо
`bool` + `std::string& err`. Это даёт:

* отсутствие машинно-различимого кода ошибки (нельзя отличить «файла нет»
  от «битые данные», не разбирая текст);
* разное поведение: часть загрузчиков печатает сама, часть — нет;
* ошибки теряют контекст (какой файл/поле), если вызывающий не добавил путь.

Цель: единый тип ошибки, единая точка печати, явное различие
«ожидаемо отсутствует» и «повреждено».

## 2. Тип `LoadError`

```cpp
enum class ErrorCode {
    NotFound,     // файла/каталога нет — для опциональных ассетов норма
    IoError,      // файл есть, но не читается (права, обрыв)
    ParseError,   // синтаксис JSON/бинарного формата
    InvalidData,  // синтаксис верный, значения вне контракта
    Unsupported,  // схема/версия новее, чем понимает сборка
};

struct LoadError {
    ErrorCode code = ErrorCode::InvalidData;
    std::string path;     // файл, к которому относится ошибка (может быть пуст)
    std::string field;    // «params.MASTER», «roles.forest», «tiles[3][7]»
    std::string message;  // человекочитаемый текст без префикса пути
};
```

Правила:

* `path` — всегда путь к файлу, а не к каталогу; заполняется загрузчиком.
* `field` — точечный путь внутри документа; пуст, если ошибка не про поле.
* `message` — без `path`: его добавит форматирование.
* Ошибки не бросаются исключениями: сигнатура `tl::expected<T, LoadError>`.

Форматирование для пользователя — одна функция:

```cpp
std::string formatError(const LoadError& e);
// "assets/data/units.json: roles.forest: ожидалось число"
```

## 3. Кто печатает

* **Загрузчик не печатает.** Он только возвращает `LoadError`.
* **Вызывающий** решает: фатально (игра) или предупреждение (мод).
* **main** печатает один раз на верхнем уровне и завершает игру.
* Тесты проверяют `code` и `field`, а не текст целиком.

Это убирает текущую ситуацию, когда `loadContent` печатает
«контент: предупреждение: …», а тест дополнительно проверяет stdout.

## 4. «Нет файла» vs «битые данные»

| Ситуация | Код | Поведение |
|---|---|---|
| Опциональный ассет (звук мода, скин) | `NotFound` | предупреждение, игра продолжается |
| Обязательный ассет из `kRequired` | `NotFound` | фатально для `strict`, иначе предупреждение |
| Файл есть, JSON битый | `ParseError` | фатально всегда |
| Поле вне диапазона | `InvalidData` | фатально для `strict` (см. `content_validate`) |
| Схема новее | `Unsupported` | фатально, с версией в `message` |

Политику «фатально/нет» задаёт вызывающий, а не загрузчик: один и тот же
`NotFound` для `units_sprites` фатален, для `sound` — нет.

## 5. API

Выбран `tl::expected<T, LoadError>` (single-header, C++20):

* в отличие от `std::optional<T> + LoadError&`, не требует out-параметра и
  не теряет ошибку при `return {}`;
* компилируется на GCC/Clang/MSVC без C++23;
* заголовок кладём в `third_party/tl/expected.hpp` (вендоринг, без сети в CI).

`std::expected` не берём: проект на C++20, а не C++23.

Сигнатуры после перехода:

```cpp
tl::expected<AssetManifest, LoadError> loadManifest(const std::string& path);
tl::expected<Content, LoadError> loadContent(...);  // позже, последним
```

## 6. Пилот: `loadManifest`

Первый и единственный файл в пилоте:

* все `return std::string` → `tl::unexpected(LoadError{...})`;
* все вызывающие (`loadContent`, `--validate-data`, тесты) обновляются;
* тест паритета: старый и новый загрузчик на всех `assets/**/manifest.json`
  дают одинаковый статус (успех/ошибка), текст может отличаться;
* `loadManifest` перестаёт печатать: предупреждения о модах возвращаются
  в `Content::warnings` (как сейчас), а не в stdout.

Критерий готовности пилота:

1. `--validate-data` и `--missions-test` зелёные;
2. тест паритета проходит на реальных манифестах;
3. ни один вызывающий не разбирает текст ошибки.

## 7. Раскатка

Порядок — от простого к сложному, по одному модулю на коммит:

1. `loadManifest` (пилот);
2. `building_menu`, `unit_menu` — маленькие, один файл;
3. `effects`, `corpses`, `sounds` — опциональные ассеты, хорошо ложится
   `NotFound`;
4. `level_json` / `loadLevelFileFromJson`;
5. `loadContent` — последним: 20+ вызовов и агрегация предупреждений.

После каждого шага — `scripts/ci_check.py` и отсутствие новых
предупреждений при `-Werror` на `core/`.

## 8. Открытые вопросы

* Нужен ли `detail` (произвольный JSON-контекст) или хватает `field`?
* Локализация `message`: сейчас русский; код ошибки должен быть
  достаточен для UI без разбора текста.
* Агрегация: `loadContent` собирает несколько предупреждений — возвращать
  `Content` с `std::vector<LoadError> warnings` (уже есть `warnings`
  строками; заменить на структуры).
* Совместимость: старые `std::string`-обёртки оставить на один релиз или
  удалить сразу? Решение — удалить сразу, чтобы не тащить два стиля.

## 9. Не входит

* `-Werror` для `brdata`/`brrender`/UI — отдельно, после конвенции.
* Переписывание `savegame` на `LoadError` — отдельная задача (там свой
  формат и версии).

## Пилот: loadManifest — результаты

Переведён на `tl::expected<AssetManifest, LoadError>` (старая обёртка
`std::string loadManifest(path, out&)` сохранена). Наблюдения:

* **`json::parseFile` не различает NotFound и IoError.** В пилоте
  сначала зовётся `fileExistsUtf8`, потом `parseFile`. Файл, который
  существует, но не открывается (права), попадёт в `ParseError` —
  неточно, но статус правильный. Уточним, когда `json` перейдёт на
  `LoadError`.
* **`fieldStr` в `assets.cpp` молча падает на неверный тип.**
  `"root": 5` трактуется как «поля нет» → default `"assets"`. Это
  старое поведение, сохранено ради паритета. В следующем модуле
  надо решить: `InvalidData` или default. Пока — default.
* **`IoError` пока не возвращается.** Добавим, когда появится первый
  реальный случай (или когда `json`/`file_io` начнут возвращать
  typed errors).
* **`Unsupported` пока не возвращается.** Схема `manifest.json`
  версий не имеет; поле появится, когда понадобится.
* **Паритет проверяется отдельным тестом** `--manifest-parity`
  (ctest: `manifest-parity`): реальный манифест, `mods: null`,
  отсутствующий файл, битый JSON, `mods: "x"`, повтор имени пути,
  небезопасный путь. Сравниваются статус и все поля; текст ошибки
  намеренно не сравнивается.

### Порядок для следующих модулей (подтверждён)

1. `building_menu` / `unit_menu` — маленькие, без зависимостей.
2. `effects` / `corpses` / `sounds` — средние, с `resolveRelativePath`.
3. `level_json` — большой, но изолированный.
4. `loadContent` — последним, оборачивает все остальные.

### Шаблон коммита для модуля

1. `core: add error.h (LoadError) and expected.h` — один раз (сделано).
2. `<module>: declare typed <loadX> (expected<T, LoadError>)`.
3. `<module>: implement <loadX> on expected (wrapper for old callers)`.
4. `tests: parity for <loadX> old vs new`.
5. `docs: update ERRORS.md after <module> pilot`.

## Модуль 2: building_menu

Переведён на `tl::expected<BuildingMenus, LoadError>`; старая
строковая обёртка сохранена.

* **`parseMenuActions` остаётся строковым.** Он общий с `unit_menu`;
  типизация — в вызывающем (`LoadError{InvalidData, path, key, err}`).
* **Формат сообщения изменился.** Было `<path>: <key>: <msg>`, стало
  `<path>: <msg> (<key>)`. Паритет статуса сохранён, текст намеренно
  не сравнивается.
* **Hotfix пилота.** `loadManifest` дублировал путь в `ParseError`
  (`parseFile` уже добавляет `<path>: `). Исправлено в
  `assets: strip path prefix from ParseError`; тот же приём применён в
  `building_menu` и должен копироваться в каждый следующий `load*`.
* **Паритет:** `--building-menu-parity` (ctest `building-menu-parity`),
  фикстуры в `tests/data/building_menu/`.

### Шаблон для следующего модуля (unit_menu)

1. `<module>: declare typed <loadX> (expected<T, LoadError>)`.
2. `<module>: implement <loadX> on expected (wrapper for old callers)`.
3. `tests: data fixtures for <module> parity`.
4. `tests: parity for <loadX> old vs new`.
5. `docs: record <module> migration in ERRORS.md`.

## Модуль 3: unit_menu

Переведён на `tl::expected<UnitMenu, LoadError>`; старая обёртка
сохранена.

* **`parseMenuActions` — общая точка с `building_menu`,** обе вызывают
  его без изменений. Переводить на typed errors — отдельная задача
  после обоих модулей.
* **`field` для ошибок типа/страницы — ключ типа** (`"types"` только
  для отсутствующего/пустого объекта types). В `message` остаются
  прежние подробности («тип 99 вне 0..63», «страница 0 вне 1..»).
* **Паритет:** `--unit-menu-parity` (ctest `unit-menu-parity`),
  фикстуры в `tests/data/unit_menu/`. Проверяются `byType`, `main` и
  `pages` по размерам и ключам, а также непустые `path`/`message` при
  провале.

### Итог по модулям 2–3

Старые обёртки `loadBuildingMenus(path, out)` и `loadUnitMenu(path, out)`
живут: `loadContent` вызывает их, пока не переписан. Следующий шаг —
`effects`/`corpses`/`sounds`, где пора вынести общий
`loadJsonFile(path) -> expected<json::Value, LoadError>` (три
одинаковых блока `fileExistsUtf8 + parseFile + strip prefix` уже
появились в трёх модулях).

## Модуль 4: effects

Переведён на `tl::expected<EffectsData, LoadError>`; старая обёртка
сохранена.

* **`resolve()` не менялся.** Лямбда по-прежнему возвращает `""` и для
  «путь небезопасен», и для «файла нет»; оба случая дают
  `InvalidData{field = id спрайта, "не найден файл ..."}`. Разделение
  на `NotFound`/`InvalidData` — после перевода всех `load*`.
* **Нормализация вместо ошибки сохранена:** `frames <= 0 → 1`,
  `directions` клампится в `1..16`. Паритет требует того же поведения.
* **`p.type <= 0` — ошибка** (тип 0 зарезервирован), как и раньше.
* **Паритет:** `--effects-parity` (ctest `effects-parity`), фикстуры в
  `tests/data/effects/`; сравниваются статус, число спрайтов/снарядов
  и `spriteIndex` каждого id.

## Модуль 5: corpses

Переведён на `tl::expected<CorpseTable, LoadError>`; старая обёртка
сохранена.

* **`resolvePath` не менялся:** пустой результат и для небезопасного
  пути, и для отсутствующего файла. Ошибка — `InvalidData` с пустым
  `field` (источник спрайтов не привязан к ключу).
* **Блок `big` опционален** — отсутствие не ошибка, как и раньше.
* **`type_to_view.size() < 27` — пока `InvalidData`,** хотя по смыслу
  это `Unsupported`. Пересмотр — при появлении версионирования схемы.
* **`bigFrameBytes` по умолчанию** вычисляется из геометрии — это
  нормализация, а не ошибка.
* **Паритет:** `--corpses-parity` (ctest `corpses-parity`), фикстуры в
  `tests/data/corpses/`; сравниваются все поля таблицы и фазы.

## Модуль 6: sounds

Переведён на `tl::expected<SoundData, LoadError>`; старая обёртка
сохранена.

* **Пути к WAV не резолвятся** и не проверяются на существование —
  `wav` остаётся строкой из JSON, как и раньше. Поэтому здесь нет
  `resolveRelativePath` и `NotFound` для ассетов: только JSON-уровень.
* **`id` звука ограничен `0..kMaxUnitTypeId`** — это существующая
  странность (id звука не тип юнита), сохранена ради паритета.
* **`impact_by_unit_type` сортируется по порядку в файле,** массив
  `impactByUnit` инициализируется `kMaxUnitTypes` значениями `-1`.
* **Паритет:** `--sounds-parity` (ctest `sounds-parity`), фикстуры в
  `tests/data/sounds/`; сравниваются ids эффектов и весь `impactByUnit`.

## Модуль: loadContent (hybrid)

`loadContent` переведён на `expected<Content, LoadError>` **до** того,
как все внутренние `load*` мигрированы. Внутри:

* Для migrated-загрузчиков (`loadManifest`, `loadBuildingMenus`,
  `loadUnitMenu`, `loadEffects`, `loadCorpses`, `loadSounds`) —
  `expected` пробрасывается через `fromErr` с `category = "<подсистема>"`.
* Для оставшихся primitive loads (`loadTerrain`, `loadRules`,
  `loadTileRoles`, `loadResources`, `loadMap`, `loadTasks`,
  `loadMission`, `loadTileRects`, `loadBuildingFrames`,
  `loadTech`, `loadSpells`, `loadUnitCatalog`) — строковая ошибка
  оборачивается через `fromStr` в `LoadError{InvalidData, path, {},
  msg, category}`.

### Следствие

Удаление старых обёрток **невозможно**, пока все primitives не
переведены. `loadContent` после hybrid всё ещё вызывает их старые формы.

### Поле `category` в `LoadError`

Добавлено для агрегатора. Пусто у одиночных загрузчиков
(`loadManifest` и т.п.), заполняется `loadContent` для подсистем
(`"манифест"`, `"местность"`, ...). Старая обёртка `loadContent`
печатает `<category>: <path>: <msg>` — эквивалент старого формата.
Конструктор `LoadError` добавлен, чтобы brace-init с четырьмя полями
не давал `-Wmissing-field-initializers` под `-Werror`.

### Что дальше (primitives)

Мигрировать по одному модулю, тот же шаблон:
`<module>: declare typed <loadX>` → `<module>: implement` →
`tests: parity` → `docs: record`.

При миграции primitive в `content.cpp` меняются три строки:
`std::string e = loadX(p, out); if (!e.empty()) return fromStr(...)`
→ `auto r = loadX(p); if (!r) return fromErr(r.error(), cat); out.X = std::move(*r);`

Порядок:

1. `terrain`, `tile_rects` — графика.
2. `rules`, `resources`, `tech`, `spells` — данные правил.
3. `tasks`, `mission`, `level_file`, `level` — миссии.
4. `units` (loadUnitCatalog), `map` — объекты.
5. `level_json` — сборщик карты.
6. Удаление обёрток → `-Werror` для game/ui/render.

## Модуль 7: tasks (primitive)

Переведён на `tl::expected<TaskTexts, LoadError>`; старая обёртка
сохранена. `loadJsonFile` даёт `NotFound`/`ParseError`; единственная
доменная ошибка — корень не массив (`InvalidData`, field `tasks`).
Записи без `id` по-прежнему молча пропускаются. Паритет:
`--tasks-parity` (ctest `tasks-parity`).

## Модуль 8: terrain (primitive)

Переведён на `tl::expected<TerrainData, LoadError>`; обёртка сохранена.
`loadJsonFile` → `NotFound`/`ParseError`; доменные ошибки — `InvalidData`,
field `ranges` (нет массива, элемент не объект, границы, пересечение,
пустой список). Паритет: `--terrain-parity`.

## Модуль 9: resources (primitive)

Переведён на `tl::expected<ResourceData, LoadError>`; обёртка сохранена.
`loadJsonFile` → `NotFound`/`ParseError`; field: `resources`, `digits`,
`harvest` или id ресурса. Паритет — `--primitives-parity` (секция resources).

## Модуль 10: tech (primitive)

Переведён на `tl::expected<TechTree, LoadError>`; обёртка сохранена.
`loadJsonFile` → `NotFound`/`ParseError`; field: `research` (нет раздела,
порядок/число веток) или id ветки (уровни/цена). Паритет — секция tech в
`--primitives-parity`.

## Модуль 11: spells (primitive)

Переведён на `tl::expected<SpellBook, LoadError>`; обёртка сохранена.
field: `spells` (нет массива/элемент не объект) или id заклинания
(неизвестный effect, плохие id/mana). Паритет — секция spells в
`--primitives-parity`.

## Модуль 12: units (primitive)

`loadUnitCatalog` переведён на `tl::expected<UnitCatalog, LoadError>`;
обёртка сохранена, `loadContent` переключён. `loadJsonFile` даёт
`NotFound`/`ParseError`; остальные ошибки — `InvalidData` (field пуст,
текст сохранён прежним). Паритет — секция units в `--primitives-parity`.

## Модуль 13: tileRoles (primitive)

Внутренняя `loadTileRoles` в `content.cpp` переведена на
`tl::expected<TileRoles, LoadError>`; публичного API нет, поэтому
отдельного флага паритета не появилось — ошибки проверяет существующий
тест T8 (`roles.forest`: «ожидалось число»), успех — `--content-parity`.
Отсутствие `roles` по-прежнему не ошибка (пустые роли).

## Модуль 14: mission (primitive)

`loadMission` переведён на `tl::expected<Mission, LoadError>`; обёртка
сохранена. `loadJsonFile` → `NotFound`/`ParseError`; доменные ошибки —
`InvalidData` (field пуст, текст прежний: зоны/триггеры). Вызывающие
обновлены: `ui/missions.cpp` (пропуск битой миссии) и `core_tests_data.cpp`.
Паритет — секция mission в `--primitives-parity`.

## Модуль 15: tileRects (primitive)

`loadTileRects(path, tilesetId)` → `tl::expected<TileRects, LoadError>`;
обёртка сохранена, `loadContent` переключён. Отсутствие набора —
успех с пустой таблицей (как раньше). field пуст, тексты прежние.
Паритет — секция tile_rects в `--primitives-parity`.

## Модуль 16: buildingFrames (primitive)

`loadBuildingFrames(path, tilesetId)` → `tl::expected<BuildingFrames, LoadError>`;
обёртка сохранена, `loadContent` переключён. Отсутствие набора — успех
с пустыми рамками. field пуст, тексты прежние. Паритет — секция
building_frames в `--primitives-parity`.

## Модуль 17: rules (primitive)

Оба overload'а (`dir` и `AssetManifest`) переведены на
`tl::expected<Rules, LoadError>`; старые обёртки сохранены,
`loadContent` переключён. Внутренний `loadRulesFiles` возвращает
`expected`; `path` указывает на units.json или buildings.json.
Паритет — секция rules (dir-вызовы) в `--primitives-parity`.

## Модуль 18: tileset (primitive, binary) — историческое

`loadTileset` → `tl::expected<Tileset, LoadError>`; обёртка сохранена,
`loadContent` переключён. Коды: `NotFound` (нет файла), `IoError`
(не открылся), `ParseError` (пусто / размер не кратен 32). Это первый
реальный возврат `IoError`. Паритет — секция tileset (фикстуры
генерируются в `build/`), реальный ассет `assets/data/w1spr.dat`.

> **Удалено 2026-12-13:** модуль и `w?spr.dat` больше не существуют;
> тайлы читаются только из PNG (`TileAtlas::build`), проверка — ctest
> `png_assets`. Описание оставлено как историческое.

## Модуль 19: map (primitive, binary)

`loadMap` → `tl::expected<MapData, LoadError>`; обёртка сохранена,
`loadContent` переключён. Коды: `NotFound`, `IoError`, `ParseError`
(заголовок/секции), `Unsupported` (версия вне 2..4), `InvalidData`
(размеры, TILES). Фикстуры генерируются в `build/`, реальный ассет —
`assets/data/maps/w101_s4.brmap`. На этом все 13 primitive-загрузчиков
переведены; тег `primitives-migrated`.

## Обёртки удалены (фаза 2)

Все старые строковые обёртки файловых загрузчиков удалены: 13
primitive-модулей, 6 migrated-модулей и `loadContent`. Остались только
функции, не являющиеся файловыми загрузчиками: `loadLevelLimits`
(разбор строки), `loadLevelFileFromJson`/`loadLevelFile` (level_file),
`loadUnitSheets` (отдельная задача). Паритет-тесты переведены на
typed-only: сравнивают результат с ожидаемым статусом, а не две
сигнатуры. Тег `wrappers-removed`.

## Фаза 3: `-Werror` на всех целях

Все предупреждения (30 в `src/data/level_json.cpp`) устранены добавлением
конструктора `json::Value(Type)`: раньше `json::Value v(Type::Object)`
было parenthesized aggregate initialization с неинициализированными
полями. После этого `brdata`, `brrender`, `blackraven`, `braeditor`
собираются с `-Wall -Wextra -Werror` (MSVC: `/W4 /WX`), `brcore` — с
прошлого этапа. Тег `werror-all`.

Итог раскатки: 13 primitive-загрузчиков и 6 ранее мигрированных
возвращают `tl::expected`, старые обёртки удалены, паритеты переведены
на typed-only, `scripts/ci_check.py` зелёный.

## Стадия 2, A1: loadLevelLimits

`loadLevelLimits` переведён на `tl::expected<LevelLimits, LoadError>`.
Это не файл: `path` пуст, `ParseError` для пустой/битой секции,
`InvalidData` для структуры и диапазонов. Контракт «при ошибке
`valid = false`» заменён на «при ошибке значения нет»; вызывающие
(`content`, `savegame`, тесты) обновлены.

## Стадия 2, A2: level_file

`loadLevelFileFromJson`/`loadLevelFile` переведены на
`tl::expected<LevelFile, LoadError>`; `loadLevelFile` использует
`loadJsonFile`. `data::loadLevelJson` и тесты обновлены. Контракт
«out.valid=false при ошибке» заменён возвратом значения.

## Стадия 2, A3: loadUnitSheets удалён

Оба overload'а `loadUnitSheets` не имели ни одного вызова в репозитории
(`grep` по `src/`), а `Content::sheets` нигде не заполнялся. Удалены
как мёртвый код; тип `UnitSheets` и `sheetByName`/`unitPixel` оставлены.

## Стадия 2, B1: loadLevelJson → LevelDocument

`data::loadLevelJson(path, MapData&, LevelFile&)` заменён на
`expected<LevelDocument, LoadError>`, где `LevelDocument { MapData map;
LevelFile meta; }`. Вызывающие (`game_content`, `level_tests`,
`core_tests`, `core_tests_data`, `scanLevels`) обновлены; `scanLevels`
остался строковым (агрегирует несколько каталогов).

## Стадия 2, D: `-Wunused-parameter` включён

Глобальный `-Wno-unused-parameter` удалён из `CMakeLists.txt`. После
этого нашлось всего два неиспользуемых параметра: `content` в
`cancelProduceOrder` (`sim_produce.cpp`) и `catalog` в `drawUi`
(`ui/hud.cpp`) — оба помечены `(void)`. Сборка всех целей с
`-Wall -Wextra -Werror` без исключений.

## Стадия 2, C2: golden-проверки

Добавлен `--golden-loaders` (ctest `golden-loaders`): на реальных
ассетах проверяются конкретные значения (7 веток tech, 64x64 map,
rules units/buildings, manifest paths и т.п.), а на синтетике —
ожидаемые `code`/`field` (`InvalidData/ranges`, `digits`, `tasks`,
`Unsupported` для версии карты, `ParseError` для обрезанной карты и
пустого tileset (историческое: формат удалён 2026-12-13), `NotFound` для
отсутствующего terrain).
Паритет-тесты после удаления обёрток стали status-only; golden —
основная проверка данных. Попутно `loadMap` размечен по кодам:
формат/обрезка — `ParseError`, размеры — `InvalidData`.

## Стадия 2, E: CI и итог

`scripts/ci_check.py` теперь проверяет не только `roles.forest`, но и
маркеры `паритет primitives пройден`, `golden-проверки пройдены`,
`паритет loadContent пройден` в выводе `ctest -V`. Все загрузчики
(кроме `savegame` и агрегатора `scanLevels`) возвращают
`tl::expected`; строковых файловых загрузчиков в `src/core` больше нет.
Теги: `loaders-complete`, `werror-strict`.

## Стадия 2, C1: field для mechanical-модулей

`units`, `mission`, `tile_rects`, `building_frames`, `rules` теперь
заполняют `LoadError.field` хотя бы на уровне подсистемы (`units`,
`mission`, ...); `map` размечен по кодам (`ParseError` для формата,
`InvalidData` для размеров, `Unsupported` для версии). Более точные
`field` (id юнита, `rects[i]`, ключ центра) — возможное уточнение.

## Стадия 3: savegame на tl::expected

`saveGame`/`loadGame`/`quickSaveRotate`/`quickLoadLatest` возвращают
`tl::expected` (`void` или путь слота), `[[nodiscard]]`. Коды:
`NotFound` (нет файла), `IoError` (запись/открытие), `ParseError`
(JSON), `InvalidData` (CRC/поля/размеры), `Unsupported` (чужой
`format`). Формат `blackraven.save/1` не менялся.

Загрузка атомарна для `state`/`content`: разбор идёт в локальные копии,
запись в выходные параметры — только после успеха. `fog`/`groups`
по-прежнему могут обновляться до финального коммита (ограничение
задокументировано). Все вызывающие (`main`, `session_commands`,
`headless_runner`, тесты) переведены на `expected`; добавлен
`formatError(const LoadError&)`.

### Точные field

`units` — id юнита или `units`; `mission` — `zones[<id>]`/`triggers[<id>]`;
`tile_rects` — `rects[<i>]`/`sets`; `building_frames` — `frames[<center>]`;
`rules` — `units`/`buildings`; `map` — `version`/`header`/`TITLE`/`UNITS`/
`sections`/`size`. Golden-тесты проверяют representative-кейсы.

## Стадия 4: формат v2, атомарность, слоты, политика

**Формат.** `kSaveFormatV1`/`kSaveFormatV2`; writer пишет v2, loader
принимает v1 и v2. Конверт (format/payload/CRC) вынесен в
`validateSaveEnvelope`; CRC проверяется по сохранённому payload, затем
v1 проходит через `migrateSavePayload` (пока no-op). Неизвестная
версия — `Unsupported`, `field="format"`. Старый exe новые сейвы не
прочитает — ожидаемо.

**Атомарность.** `fog` и `groups` готовятся в локальных `stagedFog`/
`stagedGroups`, коммит — вместе с `state`/`content` после успеха.
Контракт: при ошибке не меняется ни одна из четырёх частей.

**Слоты.** `SaveSlotInfo.broken/error`; `fillSlotSummary` проверяет
конверт и CRC, битый слот получает подпись «повреждён», меню загрузки
показывает его disabled.

**Политика ошибок.**
* `field` — имя ключа (`root`, `paths`, `mods`), id (`0`, `zones[1]`)
  или индекс (`rects[0]`); `message` без пути и без field; `path` —
  всегда файл; `category` — только агрегатор.
* `errorCodeName()` — стабильные ASCII-имена кодов; UI/тесты
  используют `code`, текст не контракт.
* `Content::warnings` — `std::vector<LoadError>` (моды, лимиты).
* схемы: `level_file` mismatch → `Unsupported`, `field="schema"`
  (как map/savegame).
* `detail` — **не добавляем**: `code`+`path`+`field`+`category`
  достаточно.

## Вне scope: инфраструктурные загрузчики

Конвенция покрывает данные и ассеты (`core/`, `data/`). Четыре загрузчика
инфраструктуры (`game/`, `ui/`) остаются со строковым статусом —
сознательно, а не по забывчивости:

| Функция | Файл | Контракт |
|---|---|---|
| `loadKeys` | `game/keys.h`, `game/keys.cpp` | пусто — успех; непусто — файл не прочитан или нет `bindings`. Неизвестное имя клавиши идёт в `warnings`, загрузка продолжается |
| `loadSettings` | `ui/settings.h`, `ui/settings.cpp` | **всегда** пусто: нет файла или он битый — молча значения по умолчанию, «без шума» |
| `loadUi` | `ui/ui_config.h`, `ui/ui_config.cpp` | непусто — текст ошибки; вызывающий печатает «ui: … (значения по умолчанию)» и продолжает |
| `loadButtons` | `ui/ui_config.h`, `ui/ui_config.cpp` | единственный вызов — из `loadUi`; результат игнорируется, ошибка ни на что не влияет |

Почему не переводим:

* Это UI и ввод, а не данные: агрегатора над ними нет, вызывающих единицы
  (`main`, `headless_runner`, `session`, тесты), текст ошибки никто не
  разбирает.
* `loadSettings` по замыслу не сообщает об ошибке — иначе повреждённый
  `settings.json` ронял бы игру; `expected` дал бы только `success` и не
  изменил бы ни одного решения вызывающего. Следствие: ветка
  `if (!sErr.empty())` в `main.cpp` недостижима; строковый возврат здесь —
  рудимент, а не контракт.
* Цена — 4 заголовка, 4 реализации и все их вызовы; выгода сегодня нулевая.

Инварианты, пока не переведены (не ломать):

* пустая строка = успех; загрузчик сам ничего не печатает;
* при ошибке `out` не меняется — возврат идёт до записи (`loadKeys`
  собирает копию и делает `out = std::move(k)` только в конце);
* никто не сравнивает текст ошибки — только «пусто/непусто».

Когда переводить: появился баг именно в этих файлах; настройки и клавиши
попадут в общий агрегатор; UI понадобится различать `NotFound` и
`ParseError` (например, тост «settings.json повреждён»). Тогда — по одному
модулю на коммит, как в §7, и сразу с удалением строковой обёртки, без двух
параллельных сигнатур.
