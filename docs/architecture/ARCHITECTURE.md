# Архитектура «Чёрного Ворона»

Документ фиксирует границы слоёв и правила, по которым развивается проект.
Он опирается на `docs/architecture/rts_architecture_rules.md` и `../DEVELOPMENT_SPEC-v4.md`.

## 1. Слои и зависимости

```
        +-------------------+
        |    src/game/      |  сессия, ввод, CLI, тесты
        +---------+---------+
                  |
   +--------------+---------------+
   |              |               |
+--v------+  +----v-----+  +------v------+
| src/ui/ |  | src/render| | src/data/   |
+--+------+  +----+-----+ +------+------+
   |              |              |
   +--------------+--------------+
                  |
           +------v------+
           |  src/core/  |  без SDL, чистый C++20
           +-------------+
```

* `core` не знает про SDL, окно, звук и файловую систему игры. Единственное
  чтение файлов — данные правил/ассетов через `core/*`-загрузчики.
* `data` знает `core` и файловые форматы (JSON-уровни, сейвы).
* `render` знает `core`, SDL3 и рисует по `const`-ссылкам; состояние мира не
  меняет.
* `ui` знает `core`, `render`, `data`; кнопки формируют приказы, а не меняют
  ресурсы напрямую.
* `game` связывает всё: ввод → приказы → `stepSim` → отрисовка.
* `editor` использует `core` + `render`, но не игровую сессию. Состояние
  документа и история — `editor/document`; допустимость и безопасные
  операции — `editor/operations`; запись карты/миссии — `editor/persistence`;
  черновики — `editor/autosave`; геометрия UI — `editor/layout`; справка
  F1 — `editor/help_overlay`; диалоги — `editor/files`. Общее
  инструментальное состояние — `editor/editor_state`/`state`, отрисовка
  кадра — `editor/view`, ввод — `editor/input` с `input_key`/`input_mouse`,
  общие помощники UI/метаданных — `editor/ui_helpers`; модель режимов —
  `editor/ui_model`, цвета оболочки — `editor/ui_theme`, верхняя полоса —
  `editor/ui_shell`. `main.cpp` —
  точка входа, CLI, запуск и главный цикл (756 строк, ниже проектного
  потолка 800).
  Доменный self-test — `braeditor --editor-test` (ctest
  `editor_core_selftest`), файловые сценарии — `editor_new_map` и
  `editor_cycle_tileset`.

### 1.1. Оболочка редактора на ImGui
`editor/imgui_shell` — новая компактная оболочка `braeditor`: меню, тулбар, левая панель инструментов, правый док `Свойства/Слои/Палитра/Проблемы` и статус-бар на Dear ImGui (SDL3 + SDLRenderer3 backend, исходники в `third_party/imgui`). `view.cpp` рисует карту в отдельном viewport (`EditorState::viewX/Y/W/H`); `ui_shell`/`layout`/`ui_theme` остаются для диспетчера действий, hit-test и fallback-интерфейса, `input.cpp` передаёт события ImGui и при захвате не пропускает их в старый обработчик карты. Шрифты UI — `assets/fonts/PTSans-*.ttf` (OFL).

`editor/minimap` — кэшированная миниатюра карты (render target из тайлов атласа) и нормализованная навигация камерой по клику/перетаскиванию. `imgui_shell` рисует её в нижней части правого дока под вкладками; `view.cpp` отдаёт карте весь viewport после сброса ошибочно заданного абсолютного clip-прямоугольника.

`editor/imgui_inspector` — контекстный инспектор правого дока (зона, триггер, свойства слоя); `editor/imgui_dialogs` и `editor/help_content` — модальные окна F1/F2/ввода/подтверждения на общем шрифте PT Sans. В ImGui-режиме SDL-модали старого `help_overlay` не рисуются и оставлены только для fallback.

### 1.2. Отдельный редактор ресурсов

`braresedit` — самостоятельная цель `src/resedit/`, а не режим `braeditor`.
Используются те же `brcore`, `imgui`, шрифты PT Sans и параметры стиля:
- `resedit/tile_document` хранит `tile_rects.json`, RGBA-атласы, прямоугольники
  тайлов, dirty-флаги и Undo/Redo; `save()` атомарно пишет только изменённые
  файлы и делает резервные копии в `saves/resedit_backups/`;
- `resedit/palette` читает и пишет пользовательские JSON/GPL-палитры,
  вычисляет ближайший цвет и применяет перекраску с сохранением альфы;
- `resedit/unit_sprite_document` хранит `units_sprites.json`, PNG-полосы
  спрайтов юнитов, кадры, метаданные и собственную историю изменений;
- `resedit/unit_rules_document` ведёт `units.json`: поля юнита, снимки для
  Undo/Redo, проверку диапазонов и запись через штатный `loadRulesFiles`;
- `resedit/spellbook_document` ведёт `spells.json`: книга, мана, поля
  заклинаний, копирование и удаление с проверкой `unit_menu`, запись через
  штатный `loadSpells`;
- `resedit/effects_document` ведёт `effects.json` и PNG-полосы: спрайты
  эффектов/снарядов, пиксельная правка, копирование/удаление, запись с
  бэкапами и проверкой `loadEffects`;
- `resedit/json_text_document` редактирует оставшиеся JSON-ресурсы полным
  текстом, проверяет синтаксис парсером и сохраняет с бэкапом;
- `resedit/corpse_images_document` редактирует PNG трупов из
  `corpses.json`, сохраняя их с бэкапами;
- `core/tile_animations` читает `tile_animations.json`, а
  `resedit/tile_metadata_document` ведёт точечные `terrain.json overrides`
  и анимации; `TileAtlas::animatedTile` выбирает кадр по миллисекундам;
- палитра `braeditor` использует установленный Content: override
  `palette`/`palette_group` и автоматическое скрытие кадров анимаций;
- `resedit/main` — окно SDL3 + ImGui, редактор тайлов, вкладка палитр и
  проверка; `--resedit-test` запускает доменный self-test.

Редакторы тайлов, спрайтов и характеристик `units.json` подключены.

`editor/selection` — выбор юнита/здания/зоны/триггера и единое удаление выбранного (кнопка «Удалить», Del), с проверкой блокировок слоёв. `isTerrainPaintableTile` в `editor/operations` отделяет местностные тайлы от служебных тайлов зданий и кадров анимации.

## 2. Симуляция

### 2.1 Время и координаты

* 1 тик = 20 мс (50 Гц). `GameSession` копит реальное время и вызывает
  `stepSim` фиксированное число раз.
* Координаты — целые в 1/256 пикселя; клетка 16 px = 4096 единиц.
* Дистанция — Чебышёв (`max(|dx|,|dy|)`), у зданий 3×3 — с поправкой.

### 2.2 Главный цикл `stepSim` (`core/sim.cpp`)

Порядок вызовов фиксирован и является частью детерминизма:

1. очистка `events`/`soundEvents`;
2. таймеры действий;
3. `updateIdleLook` — оглядывание;
4. `updateMovement` — маршруты и шаги;
5. `updateRaise` — оживление трупов магом;
6. `updateCombat` — охрана, ответный удар, фазы атаки;
7. `updateSpells` — площадные поля, ауры, TTL призывов, регенерация маны;
8. `updateHarvest` → `updateBuild` → `updateProduce` → `updateResearch`;
9. `updateCorpses` → `updateEffects`;
10. `updateAI` (только кампания);
11. `checkTriggers` → `checkLevelEnd`;
12. `++tick`, `nextRandom`.

Любая перестановка меняет последовательность потребления ГПСЧ и ломает
эталонные прогоны.

### 2.3 Модули

| Файл | Ответственность |
|---|---|
| `sim.cpp` | `initSim`, RNG, `orderStop`, `stepSim`, `dumpSim` |
| `sim_move.cpp` | маршрут, шаг, оглядывание, блокировки |
| `sim_combat.cpp` | урон, смерть, трупы, ответ, снаряды |
| `sim_magic.cpp` | 12 заклинаний, поля, ауры, TTL |
| `sim_economy.cpp` | лес, золото, приёмники, склад |
| `building_access.cpp` | общий поиск клетки периметра здания (рудник, склад, ремонт, стройка) |
| `sim_build.cpp` | стройка, ремонт, размещение зданий |
| `sim_produce.cpp` | найм и очередь производства |
| `sim_triggers.cpp` | триггеры и условия конца |
| `sim_ai.cpp` | экономика/найм/волны ИИ |

Целевой размер: файл 500–700 строк, функция до 80–100 строк. `sim.cpp` —
637 строк (цикл, RNG, `dumpSim`); ввод сессии разделён на
`session_commands.cpp` (417), `session_keyboard.cpp` (594) и
`session_mouse.cpp` (867); `session.cpp` (765) отвечает за жизненный цикл,
шаг и отрисовку.

### 2.4 Перезапуск миссии и мутации Content

`core/sim_world.cpp` по событиям симуляции напрямую меняет загруженный
`Content`: `applyFelledTrees`/`applyBuiltTiles`/`applyRazedWalls` пишут тайлы
в `content.map.tiles`, `applyNewBuildings`/`applyDestroyedBuildings` — тайлы
зданий и пересобирают `content.buildings` + `content.buildingMask`.

Поэтому «Начать с начала» обязано:

1. заново прочитать `Content` с диска (`data::loadGameContent`) по
   `content.mapPath`; `levelFile.path` — только запасной вариант. После
   загрузки сейва `loadGame` синхронизирует `levelFile.path` с
   `meta.mapPath`, иначе рестарт возьмёт путь прежней карты;
2. создать `SimState` через `initSim(content)`;
3. заново инициализировать туман (`initFog` + `updateFog`);
4. очистить группы/выделение/очередь UI (`AppState`, `BuildPreview`) и кэш
   миникарты (`invalidateMinimapCache`).

Только `initSim(content)` недостаточно: карта останется с пнями, дорогами и
руинами прошлой попытки. Путь исходной карты сохраняется в сейв
(`meta.mapPath`), иначе рестарт после загрузки `.brmap`-сейва откроет не ту
карту. Старые сейвы без этого поля восстанавливают путь для JSON-уровней по
`campaign/number`; для произвольной `.brmap` без сохранённого пути остаётся
текущий `content.mapPath`.

## 3. Приказы (Command Pattern)

Публичный API в `core/sim.h`:

```cpp
orderMove, orderAttack, orderHarvest, orderHarvestAt, orderBuild,
orderProduce, cancelProduceOrder, requestResearch, orderRaise,
orderSpell, orderStop, canPlaceBuilding
```

UI, ИИ, CLI-тесты и горячие клавиши вызывают одни и те же функции. Проверки
ресурсов, слотов, еды и технологий живут в ядре, а не в кнопках.

## 4. Данные

* `assets/data/units.json`, `buildings.json`, `tech.json`, `spells.json`,
  `resources.json`, `ui.json`, `keys.json`, `sounds.json`, `tracks.json` —
  баланс и настройки.
* `assets/levels/level_<campaign>_<NN>.json` — карта, стартовые юниты, лимиты,
  задание. `data/level_json.cpp` превращает уровень в `MapData` + `LevelFile`.
* `assets/data/maps/*.brmap` — старые карты и редактор.
* `assets/manifest.json` — именованные пути, моды могут подменять файлы.

## 5. Рендер и UI

* Атласы (`render/atlas.*`, `units.*`) собираются один раз при загрузке.
* Сцена рисуется по слоям: фон → объекты по нижней границе → снаряды →
  туман → выделение/бейджи.
* Миникарта — отдельный модуль `ui/hud_minimap.*`, раскладка в
  `MinimapLayoutConfig` (`ui.json`), без хардкода координат.
* Камера — `game/camera.*`: WASD/стрелки, edge-scroll, MMB-панорамирование,
  зум колесом с якорем под курсором, clamp по границам карты.

## 6. Детерминизм и тесты

* Все решения — целочисленные; ГПСЧ xorshift32 с зерном от имени миссии.
* `--sim-test` сравнивает два прогона; `--headless ... --dump` даёт снапшот.
* После разрезания `sim.cpp` эталонные дампы совпали побайтово (сиды 1, 42,
  0, 7, 123, 999, 2024, 31337).
* Каждая подсистема имеет `--*-test`; всего 84 сценариев `ctest`
  (включая ИИ, кампанию, воду, ввод, очередь, магию, сейвы и PNG-ассеты).
* Core-тесты не меняют общий `Content`: economy и тесты руин работают с
  локальными копиями. Временные файлы тестов создаются в
  `build/ctest_tmp/<pid>_<stamp>/` (`src/game/test_temp.h`).
* Крупные тестовые файлы разнесены по темам: `core_tests_combat` /
  `core_tests_squad`, `core_tests_economy` / `core_tests_production`,
  `core_tests` / `core_tests_parity`, `cli_tests` / `cli_tests_ui` /
  `cli_tests_debug`.
* Отдельные core-шарды и сценарии строя удалены 2026-12-16 вместе с
  формацией: весь аудит идёт в ctest `core`, а групповые приказы
  проверяет `squad_corridor_attack`.

## 7. Правила добавления кода

1. Новая механика — новый тематический файл, а не хвост `sim.cpp`.
2. Новая настройка — поле в JSON + значение по умолчанию + чтение.
3. Новая роль/тип — свойство в данных (`role`, `key`, флаг), не числовой ID
   в условии.
4. Поиск сущности — по `id` с проверкой, не по индексу вектора.
5. Ресурсы SDL — только RAII-обёртки; события — `continue`, не `break`.
6. Сторона игрока — из `playerSide`, не `owner == 0`.
