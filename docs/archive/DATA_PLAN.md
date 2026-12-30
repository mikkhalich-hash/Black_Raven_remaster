# Вынос настроек во внешние файлы — план

> **Историческое (2026-12-30).** План относится к раннему этапу проекта.
> Сверено с кодом 2026-12-30: основные шаги выполнены (внешние JSON,
> `--validate-data`, миссии, UI), часть пунктов «ещё зашито в код»
> устарела (в частности, нет `isBarracksKey`, шрифт — `assets/data/wfont.png`,
> каталога `_мусор` нет). Актуальное состояние —
> [BETA_STATUS.md](../status/BETA_STATUS.md).

Цель: **ядро игры не содержит настроек** — карта клавиш, дерево построек и
исследований, ресурсы, описания миссий и настройки интерфейса читаются из
`assets/data/*.json` (и подменяются модом через `mods/<id>/`). Код знает только
схему и семантику, но не числа, имена и координаты.

Принципы:

1. **Один источник истины.** Каждое число живёт в одном файле; код берёт его
   через структуру, а не литералом.
2. **Обратная совместимость.** Все поля новые — опциональные: старый файл без
   поля работает на значении по умолчанию, как сейчас.
3. **Валидация при загрузке.** Кривой файл даёт понятную ошибку, а не тихий
   дефолт.
4. **Моды через манифест.** Уже есть `manifest.json` + `mods/<id>/`; новые
   файлы добавляются туда же.

---

## Текущее состояние

### Уже во внешних файлах

| Файл | Что содержит |
|---|---|
| `manifest.json` | пути ко всем ассетам, список модов |
| `keys.json` | камера, стоп, добыча, зум, музыка, постройка, исследование |
| `buildings.json` | 19 зданий: тайл, размер, здоровье, цена, `build_ticks`, `produces` |
| `units.json` | 28 типов: сила, здоровье, скорость шага, `hire_cost`, `hire_ticks` |
| `tech.json` | 7 веток исследований: здание (`building_type`), уровни, цена, время |
| `resources.json` | 2 вида ресурсов (`digits`, `max`, `start`), блок `harvest` |
| `terrain.json`, `tiles_semantics.json` | типы местности и цвета тайлов |
| `tracks.json`, `sounds.json`, `effects.json`, `corpses.json` | музыка, звуки, эффекты, трупы |
| `tasks/tasks.json` | 33 текста заданий/брифингов |
| `_мусор/data_snapshots/endings.json` | концовки (перенесены, не читаются) |
| `maps/*.brmap` | карта + секции MISSION, TRIGGERS, ZONES |

### Ещё зашито в код

| Где | Что зашито |
|---|---|
| `game/session.cpp` | цифры 1..9 = группы; `isBarracksKey` (main/fort/main_kungi/fort_kungi); кнопки мыши |
| `ui/hud.cpp` | связка «ключ здания → кнопки исследований» (sawmill→archer, smith→blade/shield…); геометрия панели (62×192, клетки 8/32 · 81/105/129, 21×21, портрет, полосы, 150 px) |
| `game/camera.h` | `kWidth = 1280`, `kHeight = 720` |
| `game/main.cpp` | заголовок окна, путь шрифта `assets/data/wfont.fnt` |
| `core/resources.cpp` | индекс ресурса `0` = деньги, `1` = лес; `max = 999999`; `format(..., width = 6)` |
| `core/sim.cpp` | тайлы леса 61..63 и шахты 78 (`isForestTile`/`isMineTile`) |
| `core/sim.cpp` | команды действий (`UnitAction`) — enum, но их имена/подписи для UI зашиты |

---

## Архитектура загрузки (без изменений по сути, но расширяем)

```
assets/manifest.json
      │  (пути + моды)
      ▼
br::loadContent()  ──►  br::Content { map, rules, resources, terrain, catalog,
                                     tech, sounds, tracks, ... }
      │
      ▼
ядро (sim/render/ui) читает только Content — без литералов
```

Загрузка остаётся одна (`core/content.cpp`), в неё добавляются новые файлы.
Для модов достаточно положить файл в `mods/<id>/data/…` и включить мод в
`manifest.json` — перезаписи по относительному пути уже работают.

---

## Шаг 1. Карта клавиш — полностью в `keys.json`

### Что вынести

1. Цифры групп (`1..9` и `KP_1..KP_9`) — сейчас зашиты в `session.cpp`.
2. Модификатор группы (`Ctrl`) — сейчас `SDL_KMOD_CTRL` литералом.
3. Кнопки мыши: ЛКМ — выбор/нажатие, ПКМ — приказ; сейчас неявно.
4. Подписи клавиш для интерфейса (чтобы панель и подсказки брали из данных).

### Формат

```json
{
  "version": 2,
  "bindings": {
    "camera_up": ["UP", "W"], "camera_down": ["DOWN", "S"],
    "camera_left": ["LEFT", "A"], "camera_right": ["RIGHT", "D"],
    "quit": ["ESCAPE"], "stop": ["X"],
    "harvest_wood": ["H"], "harvest_mine": ["G"],
    "zoom_in": ["=", "Keypad +"], "zoom_out": ["-", "Keypad -"],
    "next_track": ["M"], "music_stop": ["N"],
    "build": ["B"], "research": ["R"],
    "group_slots": ["1","2","3","4","5","6","7","8","9"],
    "group_modifier": "CTRL",
    "mouse_select": "LEFT", "mouse_order": "RIGHT"
  }
}
```

### Код

- `game/keys.h`: `KeyConfig` получает `groupSlots` (массив `KeyBinding`),
  `groupModifier` (`SDL_Keymod`), `mouseSelect`/`mouseOrder` (`Uint8`).
- `game/keys.cpp`: разбор новых полей + значения по умолчанию.
- `game/session.cpp`: `handleKeyDown` определяет группу по `keyCfg_.groupSlots`;
  `handleMouseDown/Up` сравнивают кнопку с `keyCfg_.mouseSelect/Order`.

### Готово, когда

- `--keys-test` печатает группы и мышь из файла;
- смена `group_modifier` на `ALT` в `keys.json` меняет поведение без пересборки;
- старый `keys.json` без новых полей работает (дефолты).

---

## Шаг 2. Дерево построек и исследований — всё в `buildings.json` и `tech.json`

### Что вынести

1. **Меню здания**: какие кнопки показывает здание. Сейчас это `if/else` в
   `ui/hud.cpp buildCommands` (sawmill→Лучники, smith→Клинок/Щиты, stable→Кони,
   church→Заклинания, tower→Магия) и `isBarracksKey` в `session.cpp`.
2. **Признак «казарма»** — не список ключей, а флаг в данных.
3. **Связь здания с ветками исследований** — сейчас дублируется: и в
   `tech.json` (`building_type`), и в `buildCommands` по `key`.

### Формат

`buildings.json` (по зданию):

```json
{
  "id": 4, "key": "smith", "menu": {
    "kind": "research",
    "branches": ["blade", "shield"],
    "cancel": false
  }
}
```

```json
{
  "id": 0, "key": "main", "menu": {
    "kind": "hire", "cancel": true,
    "produces": [0, 3, 4]
  }
}
```

- `menu.kind`: `none` | `hire` | `research` (дворец и хата — `none`).
- `menu.branches`: id веток `tech.json` (для `research`).
- `menu.produces`: id юнитов (для `hire`) — заменяет текущий `produces`.
- `menu.cancel`: показывать кнопку «Отмена».

`tech.json`: у ветки остаётся `building` (id здания) — для проверки «где
исследовать», но `buildCommands` больше не читает `building_type` напрямую.

### Код

- `core/rules.h`: `BuildingInfo` получает `MenuInfo { kind, branches, produces,
  cancel }`.
- `core/rules.cpp`: разбор `menu` (старый `produces` поддерживается как
  сокращение `menu.kind = hire`).
- `ui/hud.cpp buildCommands`: вместо `if/else` — по `bi->menu`; иконки
  исследований берутся из `tech.json` (добавить поле `icon` в ветку).
- `game/session.cpp`: `isBarracksKey` → `bi->menu.kind == Hire`.

### Готово, когда

- новый тип здания с `menu.kind = research` показывает кнопки без правки кода;
- `--build-test`/`--hire-test` проходят;
- на панели у кунгов свои юниты (уже из `produces`).

---

## Шаг 3. Ресурсы игры — символьные id вместо индексов

### Что вынести

1. **Индексы 0/1** (деньги/лес) — заменить на символьные id (`money`, `wood`)
   либо на константы, полученные из `resources.json` при загрузке.
2. **`width = 6`** для подписи — из `resources.json` (`digits` уже есть).
3. **`max = 999999`** — из данных (уже `max`, но дефолт в коде).

### Формат

`resources.json` уже содержит `digits`, `resources[].id/name/max/start`,
блок `harvest`. Добавить:

```json
{
  "digits": 6,
  "resources": [
    { "id": "money", "name": "золото", "max": 999999, "start": 0, "role": "money" },
    { "id": "wood",  "name": "лес",    "max": 999999, "start": 150, "role": "wood" }
  ],
  "harvest": { "wood_per_trip": 100, "chop_ticks": 60,
               "money_per_trip": 100, "mine_ticks": 15, "mine_stock_trips": 100 }
}
```

- `role`: `money` | `wood` — чтобы код находил «деньги» и «лес» по роли, а не по
  индексу.

### Код

- `core/resources.h`: `ResourceData` получает `int indexOfRole(const char*)`
  или заранее вычисленные `moneyIndex`/`woodIndex`.
- `core/sim.cpp`, `core/sim.h`, `ui/hud.cpp`: вместо `amount(side, 0)` —
  `amount(side, content.resources.moneyIndex)`.
- `core/resources.cpp`: `format` берёт ширину из данных; `max` — из ресурса.

### Готово, когда

- добавление третьего ресурса в `resources.json` не ломает загрузку;
- `--resources-test`/`--economy-test` проходят;
- в коде не остаётся `amount(…, 0)`/`amount(…, 1)` (кроме тестов с явной ролью).

---

## Шаг 4. Описания миссий — отдельные файлы миссий

### Что есть

Миссия сейчас живёт **внутри `.brmap`**: секции `MISSION` (имя, стороны,
брифинг, стартовые ресурсы), `TRIGGERS`, `ZONES`; тексты — в
`tasks/tasks.json`, концовки — в `_мусор/data_snapshots/endings.json`.

### Что сделать

1. Вынести секции `MISSION/TRIGGERS/ZONES` из `.brmap` в **`missions/<id>.json`**
   (карта остаётся только тайлами).
2. Связать миссию с картой и текстом задания:

```json
{
  "id": "w101_s4",
  "map": "data/maps/w101_s4.brmap",
  "name": "Чёрный Ворон",
  "human": 0,
  "start": { "money": 0, "wood": 150 },
  "briefing": "W000",
  "triggers": [
    { "id": 1, "zone": "start", "when": { "type": "enter", "unit": 0 },
      "then": { "type": "win" } }
  ],
  "zones": [
    { "name": "start", "x": 10, "y": 10, "w": 4, "h": 4 }
  ],
  "endings": ["victory_humans", "victory_kungi", "conflict"]
}
```

3. Кампания/список миссий — `missions/campaign.json` (порядок, сторона).

### Код

- `core/map.h`: `MapData` перестаёт парсить `MISSION/TRIGGERS/ZONES` из
  `.brmap` (или продолжает, если секций нет — обратная совместимость).
- Новый `core/mission.h/.cpp`: `loadMission(path, Mission&)`.
- `core/content.cpp`: грузит миссию по `map_default`/`--map` и подставляет
  стороны, стартовые ресурсы, триггеры.
- `game/main.cpp`: `--mission <id>`; `--map` остаётся для карты.

### Готово, когда

- миссию можно поменять (триггер, стартовые ресурсы) правкой JSON без пересборки;
- `--triggers-test` проходит на миссии из файла;
- карта без секций MISSION работает с миссией по умолчанию.

---

## Шаг 5. Настройки интерфейса — `ui.json`

### Что вынести

1. Размер окна (`kWidth`, `kHeight`) и заголовок.
2. Путь шрифта и размеры текста.
3. Геометрия панели: спрайт `panel.png` (62×192), клетки кнопок
   (8/32 · 81/105/129, 21×21), портрет, полосы, ширина колонки, отступы.
4. Цвета (золото/лес, полосы здоровья/маны, рамка выделения, баннер).
5. Координаты нижней полосы отряда и панели здания.

### Формат

```json
{
  "version": 1,
  "window": { "width": 1280, "height": 720, "title": "Чёрный Ворон — blackraven" },
  "font": { "path": "data/wfont.fnt", "scale": 1 },
  "panel": {
    "sprite": "sprites/ui/panel.png", "sprite_width": 62, "sprite_height": 192,
    "column_width": 150,
    "buttons": { "x": [8, 32], "y": [81, 105, 129], "size": 21, "gap": 0 },
    "portrait": { "x": 6, "y": 62, "w": 37, "h": 46 },
    "health_bar": { "x": 35, "y": 41, "w": 4, "h": 18 },
    "mana_bar": { "x": 40, "y": 41, "w": 4, "h": 18 },
    "gold_text": { "x": 34, "y": 15 }, "wood_text": { "x": 34, "y": 31 }
  },
  "colors": {
    "gold": [255, 220, 60], "wood": [90, 230, 90],
    "health": [90, 230, 90], "mana": [90, 200, 240],
    "selection": [255, 230, 60], "band": [0, 0, 0, 180]
  }
}
```

### Код

- Новый `ui/ui_config.h/.cpp` (или `core/ui_data.h`): `UiConfig` + разбор.
- `game/camera.h`: `kWidth/kHeight` → runtime-значения из `UiConfig` (передаются
  в камеру/рендер параметром, а не константой).
- `game/main.cpp`: `sdl.init(ui.title, ui.window.width, ui.window.height)`;
  путь шрифта из данных.
- `ui/hud.cpp`: геометрия и цвета из `UiConfig`.

### Готово, когда

- смена размера окна/положения полос в `ui.json` видна без пересборки;
- `--shot` даёт кадр с новой геометрией;
- старый запуск без `ui.json` работает на встроенных значениях.

---

## Шаг 6. Данные карты: тайлы леса/шахты (мелкий шаг)

### Что вынести

`isForestTile`/`isMineTile` в `core/sim.cpp` знают тайлы 61..63 и 78.

### Формат

`tiles_semantics.json` (уже есть) дополнить:

```json
{
  "roles": {
    "forest": [61, 62, 63],
    "mine_center": [78]
  }
}
```

### Код

- `core/content.cpp`: читает `roles`; `SimState`/`Content` хранит наборы.
- `core/sim.cpp`: `isForestTile`/`isMineTile` принимают `const Content&` или
  наборы из него.

### Готово, когда

- правый клик по лесу/шахте работает на наборе, где индексы другие.

---

## Шаг 7. Валидация и инструменты

1. **`--validate-data`**: грузит все файлы и печатает ошибки схемы
   (обязательные поля, диапазоны, ссылки: `produces` → существующий юнит,
   `branches` → существующая ветка, `map` → существующий файл).
2. **`doc_audit.py`**: добавить проверку, что каждый ключ `manifest.paths`
   существует, и что в коде нет «магических» чисел (по списку известных).
3. **Схемы** (JSON Schema или ручные проверки в `loadX`): по одному
   валидатору на файл, с понятным сообщением `файл: строка/поле`.
4. **Обратная совместимость**: тест «старые файлы (v1) грузятся».

### Готово, когда

- битый файл даёт `assets/data/ui.json: panel.buttons.x: ожидался массив`;
- `--validate-data` в CI/ручном прогоне — зелёный на текущих ассетах.

---

## Порядок и зависимости

```
Шаг 1 (клавиши)      — независим
Шаг 2 (меню зданий)  — зависит от Шага 1? нет; но использует produces из Шага 2
Шаг 3 (ресурсы)      — независим, но затрагивает sim/hud
Шаг 4 (миссии)       — независим (карта/миссия)
Шаг 5 (UI)           — зависит от Шага 2 (панель уже читает menu)
Шаг 6 (тайлы)        — мелкий, после Шага 3
Шаг 7 (валидация)    — после всех
```

Рекомендуемый порядок: **1 → 2 → 3 → 5 → 4 → 6 → 7** (сначала то, что чаще
меняется и меньше ломает: клавиши, меню, ресурсы, UI; миссии — отдельно;
валидация — в конце).

## Критерии готовности всего плана

- В `src/**` не остаётся литералов из списка: индексы ресурсов, ключи зданий в
  `if/else`, координаты UI, размеры окна, тайлы леса/шахты.
- Любой из пяти наборов (клавиши, постройки/исследования, ресурсы, миссии, UI)
  меняется **только правкой JSON**, без пересборки.
- Все данные проходят `--validate-data`.
- Тесты без окна (21) и `doc_audit` — зелёные.
