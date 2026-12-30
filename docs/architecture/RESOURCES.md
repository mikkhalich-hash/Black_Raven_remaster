# Карта ресурсов «Чёрного Ворона»

Что это за документ: полный справочник по всем ресурсам порта — что лежит в
каждом файле, кто его читает, кто использует и зачем. Нужен, чтобы понять,
«где что менять», не читая код.

---

## 1. Три слоя ресурсов

| Слой | Что это | Примеры |
|---|---|---|
| **Исходные ассеты** | Бинарники, вытащенные из релиза ZX Spectrum; шрифт и тайлы переведены в PNG | `data/wshum.dat`, `data/wmisc.dat`; `wfont.fnt` и `w?spr.dat` — в `tmp/_ARCHIVE_2026-12-13/` |
| **Данные (JSON)** | Смысл и правила, ссылающиеся на ассеты | `units.json`, `buildings.json`, `ui.json`, `missions/*.json` |
| **Производные** | Результаты инструментов (арт, каталоги) | `art/units_bmp/*.json`, `music/catalog.json`, `_мусор/` |

Ядро игры читает **исходные ассеты** и **данные**; производные нужны только
инструментам и мододелам.

---

## 2. Как загружается всё

```
assets/manifest.json            ← пути ко всем ассетам + список модов
        │
        ▼
br::loadContent("assets/manifest.json", mapPath, content, mods)
        │
        ├─ loadManifest         → AssetManifest
        ├─ loadTerrain          → TerrainData      (terrain.json)
        ├─ loadRules            → Rules            (units.json, buildings.json, tech.json)
        ├─ loadTileRoles        → TileRoles        (tiles_semantics.json)
        ├─ loadResources        → ResourceData     (resources.json)
        ├─ loadMap              → MapData          (*.brmap)
        ├─ loadTasks            → TaskTexts        (tasks/tasks.json)
        ├─ loadMission          → Mission          (missions/<id>.json или секции карты)
        ├─ loadTileRects        → TileRects        (tile_rects.json; PNG-лист набора)
        ├─ loadBuildingFrames   → BuildingFrames   (building_frames.json)
        ├─ loadTech             → TechTree         (tech.json)
        ├─ loadCorpses          → CorpseTable      (corpses.json)
        ├─ loadUnitCatalog      → UnitCatalog      (units_sprites.json)
        └─ loadUnitSheets       → UnitSheets       (wshum/wsorc/wscreat*.dat, wgrizold.dat)
        │
        ▼
br::Content  ──►  симуляция, рендер, интерфейс, звук
```

Отдельно, вне `Content`:

| Что | Кто грузит | Почему не в Content |
|---|---|---|
| `ui.json` | `loadUi` в `main.cpp` | нужен до создания окна |
| `keys.json` | `br::loadKeys` в `GameSession::run` | можно менять без пересборки |
| `tracks.json` | `main.cpp` (плейлист музыки) | музыка — не часть симуляции |
| `sounds.json` | `core/sounds` | звук боя |

Путь к каждому файлу берётся из `manifest.paths` через `resolveAsset()`, а
мод может подменить любой файл, положив свой в `mods/<id>/`.

---

## 3. Полная таблица ассетов

### Данные (JSON)

| Файл | Что содержит | Читает | Использует | Зачем |
|---|---|---|---|---|
| `manifest.json` | пути ко всем ассетам, `root`, `mods_dir`, список модов | `core/assets` | всё | один источник путей, точка входа для модов |
| `units.json` | 28 типов юнитов: боевые параметры | `core/rules` | симуляция, панель | здоровье, сила, защита, обзор, скорость удара, цена, найм |
| `units_sprites.json` | 28 типов: где в каком листе лежит спрайт | `core/units` | рендер | лист, смещение, размеры, кадры, направления, скорость анимации |
| `buildings.json` | 19 зданий: прочность, размер, цена, `produces`, `menu` | `core/rules` | симуляция, панель | цена, время стройки, кого производит, какие кнопки в меню |
| `tech.json` | 7 веток исследований + базовые значения + цены построек | `core/rules` и `core/tech` | симуляция, панель | что даёт каждый уровень, сколько стоит, где исследуется |
| `spells.json` | 12 заклинаний, старт/максимум/период маны | `core/spells` | симуляция, HUD | цена, дальность, цель, эффект и его параметры |
| `resources.json` | виды ресурсов (роль, максимум, старт), параметры добычи | `core/resources` | симуляция, HUD | деньги/лес, формат чисел, сколько за ходку |
| `terrain.json` | 35 диапазонов тайлов: тип, проходимость, цвет + точечные `overrides` | `core/terrain` | рендер, сим | какая местность проходима, как рисовать |
| `tiles_semantics.json` | роли тайлов: лес, центр шахты | `core/content` | сим | что считать лесом и рудником |
| `corpses.json` | спрайт трупов, 18 фаз гниения, тип → вид | `core/corpses` | сим, рендер | как труп разлагается и во что превращается |
| `effects.json` | 16 спрайтов эффектов и 14 снарядов | `core/effects`, `render/effects` | рендер | стрелы, огонь, камень, взрывы, магия; PNG в `sprites/projectiles/` |
| `sounds.json` | 9 боевых эффектов, AY-фазы, громкость | `core/sounds` | звук боя | удары, выстрелы, взрывы |
| `tracks.json` | 16 треков: wav/ogg, зацикливание, теги | `main.cpp` | музыка | плейлист |
| `keys.json` | привязки клавиш, группы, мышь | `game/keys` | ввод | управление без пересборки |
| `ui.json` | окно, шрифт, геометрия панели, цвета | `ui/ui_config` | интерфейс | внешний вид без пересборки |
| `unit_menu.json` | меню юнитов: тип → 6 слотов + страницы | `core/unit_menu` | интерфейс | кнопки без пересборки |
| `building_menu.json` | меню зданий: ключ → кнопки | `core/building_menu` | интерфейс | найм, исследования, инфо |
| `tile_rects.json` | тайл → прямоугольник в `sprites/tiles/*.png` | `core/tile_rects` | рендер | ширина 256; высота может расти при новых тайлах |
| `tile_animations.json` | базы, кадры и скорость анимации тайлов | `core/tile_animations` | рендер игры и `braeditor` | вода 56..60 и новые анимации |
| `missions/<id>.json` | миссия: сторона, брифинг, зоны, триггеры | `core/mission` | сим, UI | условия победы/поражения |
| `tasks/tasks.json` | 33 текста заданий (id, строки, текст) | `core/tasks` | брифинг | что читает игрок перед миссией |
| `data/credits.txt` | текст экрана «Титры»: авторы игры и ремастера; разметка в начале строк: `!` — название, `.` — подзаголовок, `#` — раздел, `>` — роль, `@` — имя; строки без маркера — абзацы, склеиваются до пустой строки и переносятся по ширине колонки 800 px | `ui/menu.cpp` (`runCredits`, `layoutCredits`) | главное меню | что читает игрок в титрах |
| `story/endings.json` | три концовки: люди, кунги, конфликт | — | — | текст финала (задел) |
| `tasks/font_table.json` | таблица шрифта для декодера текстов | `tools/tsk_decode.py` | инструмент | разбор TSK-файлов |

### Бинарные ассеты

| Файл | Что внутри | Читает | Использует |
|---|---|---|---|
| `sprites/tiles/w1land.png`…`w4land.png` | PNG-лист набора: ширина 256, высота растёт; тайлы 16×16, координаты — `tile_rects.json` (формат — §5.2) | `render/atlas` | рендер карты, редактор |
| `data/wshum.dat` | лист спрайтов людей | `core/sprites` | юниты стороны 0 |
| `data/wsorc.dat` | лист спрайтов кунгов | `core/sprites` | юниты стороны 1 |
| `data/wscreat1.dat`, `wscreat2.dat` | листы существ (пауки, скелеты, демоны…) | `core/sprites` | монстры |
| `data/wmisc.dat` | трупы (с начала файла), эффекты, снаряды | `core/corpses`, рендер | трупы, снаряды |
| `data/wfont.png` | PNG-шрифт HUD: 640×440 (ячейка 40×40: глиф 32×32 + бордюр), 16 глифов в ряд (формат — §5.1) | `render/font` | все надписи |
| `sprites/ui/panel.png` | правая панель из `WBAR` (62×192) | `ui/hud` | фон панели |
| `sprites/ui/btns_hum.png`, `btns_orc.png` | пиктограммы кнопок | `ui/hud` | иконки команд |
| `sprites/units/custom_knight.png` | внешний спрайт (тип 27) | `ui/hud`/рендер | рыцарь «свой» |
| `music/*.wav`, `*.ogg` | музыка | `audio/music` | плейлист |
| `sounds/fx/*.wav` | 9 звуков боя | `audio` | звук |
| `data/w1spr` и др. `.dat` | см. выше | | |

### Производные (только инструменты)

| Путь | Кто делает | Зачем |
|---|---|---|
| `_мусор/art_units_bmp/*.png` + `*_atlas.json` | `tools/art_export.py` | превью и атласы для мододелов |
| `_мусор/art_units_bmp/index.json` | `tools/art_export.py` | список листов |
| `music/catalog.json` | `tools/music_catalog.py` | анализ треков (громкость, длина) |
| `data/units_all.json`, `units_w101_s4.json` | `tools/map_export.py` | справочные дампы; перенесены в `_мусор/data_snapshots` |

---

## 4. Справочник полей

### 4.1. `units.json` — правила юнитов

| Поле | Смысл | Кто читает |
|---|---|---|
| `id` | номер типа 0..27 | все |
| `name` | подпись | HUD, панель |
| `role` | `worker` / `archer` / `warrior` / `priest` / `wizard` / `siege` / `cavalry` / `creature` / `hero` | панель, ИИ |
| `health`, `mana` | запас здоровья и маны | сим |
| `attack`, `defense` | сила удара и защита | бой |
| `sight`, `scan`, `guard_scan` | обзор, обнаружение, охрана | туман, ИИ |
| `strike_ticks`, `after_strike_ticks` | TimIMP/TimDEL — тайминги удара | бой |
| `attack_type` | `melee` / `bow` / `siege` / `spell` / `none` | бой |
| `attack_projectile` | тип снаряда | рендер |
| `shot_damage` | сила выстрела | бой |
| `attack_range`, `vision` | дальность | бой, туман |
| `cost` | цена (если задана) | найм |
| `hire_cost`, `hire_ticks` | цена и время найма | панель, производство |
| `requires` | требуемые исследования | найм |
| `corpse_view`, `leaves_corpse`, `corpse_rot_ticks` | какой труп и сколько гниёт | сим |
| `carry_wood`, `carry_money` | вместимость рабочего | добыча |
| `sounds` | номера эффектов (`sounds.json`) | звук |

`attack_ticks` в `units.json` удалён: полный цикл вычисляется из
`strike_ticks`/`after_strike_ticks` (`unitAttackCycleTicks`). `attack_reload`
также удалён — он дублировал `after_strike_ticks` и не читался. Поле
`attack_ticks` в `units_sprites.json` — отдельная длительность кадра
анимации. У магов 5/6/14/15 `after_strike_ticks=2` и у рабочих 0–2/9–11
`attack=1` — намеренные отступления порта (см. MECHANICS.md).

### 4.2. `units_sprites.json` — спрайты юнитов

| Поле | Смысл |
|---|---|
| `sheet` | лист: `hum` / `orc` / `creat1` / `creat2` |
| `offset` | смещение блока в листе |
| `cols`, `rows`, `width`, `height`, `frame_bytes` | геометрия |
| `frames`, `directions`, `steps`, `attack_frames` | кадры и направления |
| `step_ticks`, `attack_ticks`, `anim_fps` | скорость анимации |
| `move_speed`, `move_diag`, `move_ticks_per_px`, `move_px_per_sec` | скорость движения |
| `big`, `carry_wood`, `carry_money` | крупный спрайт, что несёт |

Правило кадра: `направление*steps + шаг`; удар — `16 + направление`.
У типа 21 «звезда» `step_ticks=6`, `anim_fps=8.33` — намеренное
ускорение анимации ходьбы (было 8/6.25; ×1.33 ≈×1.4), скорость
движения осталась 1 px/тик.

### 4.3. `buildings.json` — правила зданий

| Поле | Смысл |
|---|---|
| `id`, `name`, `key` | номер, подпись, латинский ключ (`main`, `hut`, `mine`…) |
| `health` | прочность |
| `tile` | номер тайла центра |
| `size` | сторона в клетках (3 или 2) |
| `owner` | 0 люди, 1 кунги, 2 нейтрал |
| `vision` | радиус обзора |
| `cost` | `{money, wood}` |
| `build_ticks` | время стройки |
| `produces` | id юнитов, которых производит |
| `menu` | `{kind: none/hire/research, branches: [...], cancel: bool}` |

### 4.4. `tech.json` — дерево исследований

| Поле | Смысл |
|---|---|
| `research[]` | 7 веток: `id`, `name`, `building`, `building_type`, `effect`, `levels[]` |
| `levels[]` | `level`, `cost`, `time`, `warrior_force`, `horseman_force`, `defense`, `speed`; для `archer` — вложенные `human`/`kung` с полями `shot_damage`, `attack_range`, `scan` |
| `base` | базовые значения без исследований |
| `buildings_cost` | цены построек (`sawmill`, `smithy`, `stable`, `church`, `tower`) |

**Внимание:** порядок веток в файле совпадает с полями `SideResearch`
(`archer, blade, shield, horse, cleric, wizard, development`) — менять порядок нельзя.

### 4.5. `resources.json` — ресурсы

| Поле | Смысл |
|---|---|
| `digits` | разрядов в подписи (6) |
| `resources[]` | `id`, `name`, `role` (`money`/`wood`), `max`, `start` |
| `harvest` | `wood_per_trip`, `chop_ticks`, `money_per_trip`, `mine_ticks`, `mine_stock_trips` |

### 4.6. `terrain.json` — местность

| Поле | Смысл |
|---|---|
| `go_max` | максимальный «вес» проходимости |
| `default_passable` | проходимость по умолчанию |
| `cost` | стоимость шага |
| `ranges[]` | `from`, `to`, `kind`, `name`, `ink`, `paper`, `passable` |

### 4.7. `tiles_semantics.json` — роли тайлов

| Поле | Смысл |
|---|---|
| `ranges[]` | то же, что в `terrain.json` (справочно) |
| `roles.forest` | тайлы леса |
| `roles.mine_center` | тайлы центра рудника |

### 4.8. `corpses.json` — трупы

| Поле | Смысл |
|---|---|
| `sprite` | `file`, `offset`, `width`, `height`, `frame_bytes`, `count` |
| `views[]` | `id`, `ticks`, `next` — цепочки фаз |
| `type_to_view[27]` | тип юнита → вид трупа |
| `special` | особые случаи (катапульта) |

### 4.9. `sounds.json` — звук боя

| Поле | Смысл |
|---|---|
| `tick_hz` | 50 |
| `volume_by_distance` | `radius`, `rule` |
| `effects[]` | `id`, `name`, `sprite`, `picture`, `trigger`, `priority`, `duration_ms`, `wav`, `phases` |
| `impact_by_unit_type[27]` | тип → эффект попадания |
| `chains[]` | цепочки: `types`, `attack`, `shot_effect`, `projectile`, `impact_effect` |

### 4.10. `tracks.json` — музыка

| Поле | Смысл |
|---|---|
| `tracks[]` | `id`, `name`, `wav`, `ogg`, `loop`, `tags` |

### 4.11. `keys.json` — управление

| Поле | Смысл |
|---|---|
| `bindings.camera_*` | стрелки/WASD |
| `bindings.stop`, `harvest_wood`, `harvest_mine` | команды |
| `bindings.zoom_in/out`, `quit`, `build`, `research` | прочее |
| `bindings.next_track`, `music_stop` | музыка |
| `bindings.group_slots` | 9 клавиш групп |
| `bindings.group_modifier` | `CTRL` / `SHIFT` / `ALT` / `NONE` |
| `bindings.mouse_select`, `mouse_order` | кнопки мыши |

### 4.12. `ui.json` — интерфейс

| Поле | Смысл |
|---|---|
| `window` | `width`, `height`, `title` |
| `font.path` | путь к `wfont.png` (формат — §5.1) |
| `panel` | спрайт панели, клетки кнопок, портрет, полосы, координаты подписей |
| `bottom` | высота полосы, ячейки отряда, шаг, полоса HP, отступы |
| `colors` | `gold`, `wood`, `health`, `mana` |

### 4.13. `missions/<id>.json` — миссия

| Поле | Смысл |
|---|---|
| `id`, `name` | идентификатор и название |
| `human` | сторона игрока |
| `briefing` | id текста из `tasks.json` |
| `zones[]` | `id`, `name`, `x`, `y`, `w`, `h`, `side` |
| `triggers[]` | `id`, `name`, `when`, `then`, `zone`, `side`, `count`, `ticks`, `text` |

`when`: `time` / `zone_entered` / `units_in_zone`;
`then`: `win` / `lose` / `message`.

Неизвестные строки `when`/`then` из более новых файлов не исполняются, но
сохраняются в `Trigger::whenRaw/thenRaw`; редактор показывает их только для
чтения и не теряет при сохранении, загрузке и экспорте.

### 4.14. `tasks/tasks.json` — тексты заданий

| Поле | Смысл |
|---|---|
| `id` | `W000`, `W101`… |
| `lines[]` | заранее разбитые строки для экрана |
| `text` | весь текст одной строкой |

### 4.15. `endings.json` — концовки (перенесён в `_мусор`)

`victory_humans`, `victory_kungi`, `conflict` — по объекту с текстом.
Файл не читается игрой; лежит в `_мусор/data_snapshots/endings.json`.

### 4.16. `manifest.json` — манифест

`version`, `note`, `root` (`assets`), `mods_dir` (`mods`), `mods[]`,
`paths{}` — все пути.

---

## 5. Форматы ассетов

Актуальные форматы — PNG. Старые бинарные `wfont.fnt` и `w?spr.dat`
архивированы 2026-12-13 (`tmp/_ARCHIVE_2026-12-13/`) и игрой не читаются;
их описание оставлено ниже как историческое.

| Файл | Формат |
|---|---|
| `w?land.png` | PNG-лист тайлов 256×576 + `tile_rects.json`; детали — §5.2 |
| `wfont.png` | PNG-шрифт HUD 640×440 (4× глиф), 16 глифов в ряд; детали — §5.1 |
| `wshum/wsorc/wscreat*.dat`, `wgrizold.dat` | спрайты: колонки по 8 пикселей, 2 байта на строку (маска, маска^данные) |
| `wmisc.dat` | трупы (вид × 64 байта, кадр 32×16), затем эффекты/снаряды |
| `panel.png` | вырезанная правая часть `WBAR` (62×192) |
| `btns_*.png` | сетка пиктограмм (16×16 и 24×24) |

### 5.1. `wfont.png` — шрифт HUD

PNG-атлас: 640×440 RGBA, сетка 16 глифов в ряд (11 рядов); логический
глиф 8×8, в файле увеличен в 4× (32×32) и окружён бордюром 4 px (ячейка
40×40). Бордюр не даёт LINEAR-сэмплам у края залезать в соседний глиф при
нецелом масштабе. Файл хранит **инвертированный**
растр: чёрные чернила на белом фоне — так шрифт видно в обычном
просмотрщике. Загрузчик строит по яркости маску: чернила становятся
белыми непрозрачными, фон — прозрачным; цвет задаётся при выводе. Номер
глифа — позиция в сетке и одновременно индекс в `kChars[]`
(`src/render/font.cpp:27`). Таблица `tasks/font_table.json` (§3) — про
декодер `.tsk`, не про рендер.

| Параметр | Значение |
|---|---|
| Файл | `assets/data/wfont.png` |
| Размер PNG | 640×440 RGBA: 164 глифа + 12 пустых ячеек |
| Глиф | 32×32 в файле (4× от логических 8×8) + бордюр 4 px; шаг вывода 8 логических px |
| Чернила в файле | чёрные `(0,0,0,255)` на белом `(255,255,255,255)`; альфа 255 |
| Текстура в игре | белые чернила на прозрачном фоне (инверсия по яркости) |
| Загрузка | `FontAtlas::load` (`src/render/font.cpp`): `SDL_LoadPNG` → RGBA32, ширина 640, высота кратна 40, `invertFontSurface` |

Путь: `ui.json` → `font.path` (`UiConfig::fontPath`, значение по умолчанию —
`src/ui/ui_config.h:215`), загрузка — `src/game/main.cpp:381`. Путь
относительный к рабочему каталогу, поэтому игру и редактор запускают из
`dist/BlackRaven` или из корня репозитория рядом с `assets/`. Через
`resolveAsset()` шрифт **не** резолвится: ключ `font` в
`assets/manifest.json` справочный.

Проверки при загрузке и выводе:

| Ситуация | Поведение |
|---|---|
| PNG не открыт, ширина ≠ 640, высота не кратна 40 | `load()` → false, в консоль `шрифт: не загружен`; текст HUD и меню не рисуется, игра работает |
| глифов больше 164 | лишние игнорируются (`count_` ограничен `kCharCount`) |
| символа нет в `kChars[]` | не рисуется, но занимает 8×scale px (визуально пробел) |
| пустая ячейка за 164 | недостижима по таблице, не рисуется |

Рендер текста (`FontAtlas::draw`): при **целочисленном** масштабе
рендерера (100/200 %) строка рисуется в логических координатах с NEAREST
из 4× атласа — пиксель в пиксель. При **нецелом** (125/150 %, DPI) SDL
logical presentation временно отключается, строка рисуется в физических
пикселях с LINEAR: без дублирования строк растра («полосок»), ценой
лёгкого сглаживания. Клип-прямоугольник и вьюпорт при этом
пересчитываются в физические координаты и восстанавливаются после строки.

Состав: 164 символа — цифры, пробел, `_`, кириллица (заглавная без `Ъ` в
базовом наборе), пунктуация, латиница, а также `Ё`, `Ъ`, тире, `«»`, `№`,
`…`. Текст на входе — UTF-8.

Генерация: `tools/gen_font_png.py` собирает **инвертированный** PNG 4× из
архивного `wfont.fnt` (0 = чернила → блок 4×4 чёрных точек на белом фоне),
`--check` сверяет PNG с `.fnt`. Тест `png_assets` проверяет файл (чёрные
чернила, белый фон, нет прозрачности, атлас — точное 4× без размытия),
инверсию в `invertFontSurface` (белые чернила, прозрачный фон) и число
глифов. Как добавить глиф: дорисовать ячейку 32×32 в PNG (блоками 4×4,
чёрным по белому) и вписать символ в `kChars[]` под тем же индексом —
таблица живёт в коде, поэтому нужна пересборка.

Историческое: до 2026-12-13 шрифт читался из `wfont.fnt` — 164 глифа по
8 байт, 0 = чернила, бит `0x80` — левый пиксель; оригинальный `WFONT.FNT`
— 912 байт / 114 глифов (`docs/original/10_АССЕТЫ.md`). Файл и
`tools/extend_wfont.py` лежат в `tmp/_ARCHIVE_2026-12-13/`.

### 5.2. `w?land.png` + `tile_rects.json` — тайлы

Тайлы — исходные листы `W?LAND.bmp`, сконвертированные в PNG 256×576
(16×36 ячеек, 16×16 px) и скопированные в `sprites/tiles/` байт в байт
(`tools/gen_color_tiles.py`). `tile_rects.json` задаёт для каждого номера
тайла прямоугольник в листе: исходно 385 записей (0..384); у w3 часть
`null` — этих тайлов в листе нет.

| Параметр | Значение |
|---|---|
| Файлы | `assets/sprites/tiles/w1land.png` … `w4land.png`; координаты — `assets/data/tile_rects.json` |
| Лист | ширина 256 px, исходно высота 576 px; тайл 16×16; при нехватке места высота растёт вниз кратно 16 |
| Координаты | `rects[t] = [x, y, 16, 16]`; `null` — тайла нет |
| Выбор набора | секция `TILESET` карты (`w1land`…`w4land`) → ключ `tileset_w1`…`tileset_w4` |
| Тайл 384 | «одиночное дерево»: есть в PNG и `tile_rects` (в старом `.dat` его не было) |

Загрузка: `Content` проверяет наличие PNG и `tile_rects`, читает координаты
(`loadTileRects`, `src/core/tile_rects.cpp:11`). `TileAtlas::build`
(`src/render/atlas.cpp:25`) грузит PNG, требует ширину 256 и чтобы все
прямоугольники были внутри листа, затем создаёт текстуру NEAREST. У
неизвестного тайла пустой `srcRect` — он не рисуется.

Анимации тайлов вынесены в `assets/data/tile_animations.json`
(`core/tile_animations`). Запись набора содержит `base`, `frames` (порядок
показа, включая базу), `frame_ms` и необязательный `loop` (по умолчанию
true). `Content` проверяет кадры по `TileRects` текущего набора и хранит
таблицу в `Content.tileAnimations`. `terrainAnimatedTile` заменён на
`TileAtlas::animatedTile(tile, ms)`: карта по-прежнему хранит только
базовый номер. `terrain.json` умеет точечно переопределять тип:
`overrides[{tile,kind,name,ink,paper,passable,palette,palette_group}]`;
`terrainFor` проверяет override раньше диапазонов, поэтому override
влияет на проходимость и на палитру `braeditor`.

`braresedit` редактирует `overrides` и анимации в документе
`resedit/tile_metadata_document` (кнопка «Сделать override для тайла» и
блок «Анимация» в свойствах тайла). Новый тайл сначала занимает свободный
`null`-слот, затем получает следующий id (385+) и свободную область 16×16;
если её нет, PNG и `tile_rects` растут вниз на 16 px. Старые координаты не
меняются. Копия старого файла при записи — в `saves/resedit_backups/`.

Наборы: у w1/w2/w4 заданы все 385 координат, у w3 — 98 (287 `null`, тайла 384
нет; координаты из оригинального `W3SPR.DAT`/`L2S1`, без поверхностных
сдвигов строк — исправлено 2026-12-19);
`building_frames.json` даёт 3×3/2×2-рамки зданий, `tile_rects` — координаты
отдельных тайлов. Тест `png_assets` проверяет PNG, границы координат и
отсутствие старых файлов в `assets/`.

Историческое: до 2026-12-13 тайлы читались из `w?spr.dat` — 384 тайла по
32 байта, 16×16, 1 бит/пиксель, 0 = чернила, колоночная раскладка; вместе с
этим путём удалены `--mono-tiles`/`--color-tiles` и палитровый рендер тайлов.
Файлы и описание — `tmp/_ARCHIVE_2026-12-13/`.

---

## 6. Рантайм-структуры

| Структура | Из чего | Кто потребляет |
|---|---|---|
| `Content` | всё перечисленное | игра |
| `Rules` | `units.json`, `buildings.json`, `tech.json` (blade/horse) | сим |
| `TechTree` | `tech.json` | сим, панель |
| `ResourceData` | `resources.json` | сим, HUD |
| `TerrainData` | `terrain.json` | рендер, сим |
| `TileRoles` | `tiles_semantics.json` | сим |
| `MapData` | `.brmap` + `missions/<id>.json` | сим, рендер |
| `Mission` | `missions/<id>.json` или секции карты | сим, UI |
| `TaskTexts` | `tasks/tasks.json` | брифинг |
| `CorpseTable` | `corpses.json` | сим, рендер |
| `UnitCatalog` | `units_sprites.json` | рендер |
| `UnitSheets` | `wshum/wsorc/wscreat*.dat`, `wgrizold.dat` | рендер |
| `UiConfig` | `ui.json` | интерфейс |
| `KeyConfig` | `keys.json` | ввод |

---

## 7. Потоки по подсистемам

**Рендер карты**: PNG-лист `sprites/tiles/w?land.png` + координаты
`tile_rects.json` + `MapData.tiles` → `TileAtlas` → `drawScene`.

**Юниты**: `UnitCatalog` (где спрайт) + `UnitSheets` (пиксели) +
`Rules.units` (броня/здоровье) → анимация.

**Симуляция**: `Rules` + `TechTree` + `ResourceData` + `MapData` +
`Mission` (триггеры) + `CorpseTable` → `stepSim`.

**Интерфейс**: `UiConfig` (геометрия/цвета) + `UnitCatalog` (иконки) +
`Rules` (цены) + `ResourceData` (деньги/лес) + `KeyConfig` (подписи).

**Звук/музыка**: `tracks.json` + `music/*.wav` (музыка);
`sounds.json` + `sounds/fx/*.wav` (удары, выстрелы, взрывы).

**Миссии**: `.brmap`/`missions/*.json` (зоны, триггеры) + `tasks.json`
(брифинг) + `_мусор/data_snapshots/endings.json` (финал).

---

## 8. Что пока НЕ подключено или зашито

Честный список (по состоянию на текущий коммит):

| Что | Состояние |
|---|---|
| `effects.json` | не читается ни игрой, ни тестами — только `tools/export_effects.py` его создаёт |
| `sounds.json` | подключён: удары/выстрелы/взрывы играют через `render/sound` |
| `tracks.json` | читается в `main.cpp` напрямую, не через `Content` |
| `units_all.json`, `units_w101_s4.json` | справочные дампы; перенесены в `_мусор/data_snapshots` |
| `art/units_bmp/color_unit_map.json`, `wmisc_map.json` | производные для инструментов |
| `story/endings.json` | не читается; перенесён в `_мусор/data_snapshots` |
| `tech.json` | читается **дважды**: `core/rules.cpp` (blade/horse) и `core/tech.cpp` (полное дерево) |
| Музыка | плейлист собирается в `main.cpp`, а не в `MusicPlayer`/`Content` |

---

## 9. Моды

1. Создать `mods/<id>/` с тем же относительным путём, что в `manifest.paths`.
2. Добавить `<id>` в `manifest.mods`.
3. `resolveAsset()` отдаст файл мода раньше базового.

Подменять можно любой JSON и бинарник; схема не меняется.

---

## 10. Быстрые ссылки

- Пути — `assets/manifest.json`.
- Загрузка — `core/content.cpp`.
- Проверка данных — `blackraven --validate-data`.
- Экспорт миссии карты — `blackraven --export-mission assets/data/missions`.
- Аудит документации — `python tools/doc_audit.py`.


---

## 11. Цветная графика

| Что | Источник цвета | Как включено |
|---|---|---|
| Тайлы карты | PNG-лист `sprites/tiles/w?land.png` + `tile_rects.json` | **единственный путь**; `.dat` и `--mono-tiles` удалены 2026-12-13 |
| Спрайты юнитов | `sprites/units/<id>.png`; цветные листы BMP — см. `docs/mechanics/SPRITES_COLOR.md` | автоматически, если PNG есть; иначе `.dat` + тонировка стороной |
| Трупы | `corpses.json` (`sprite.png`) | автоматически, если PNG есть; иначе `.dat` + тонировка |
| Наборы пленных | `sprites/units/prisoners/<id>.png` | отдельные спрайты пленных людей и кунгов |
| Эффекты/снаряды | `sprites/projectiles/<id>.png` (по файлу на снаряд) или `.dat` | `EffectAtlas`; летят при выстреле |
| UI (панель, кнопки) | PNG-файлы | `SDL_LoadPNG` |

Перегенерация спрайтов:

```
python tools/export_unit_colors.py          # записать PNG юнитов
python tools/export_unit_colors.py --check  # сверить с текущими
python tools/export_prisoner_png.py         # наборы пленных (серые)
python tools/export_prisoner_png.py --check
python tools/export_corpse_png.py           # цветной атлас трупов
python tools/export_corpse_png.py --check
python tools/export_effect_png.py           # PNG по файлу на снаряд
python tools/export_effect_png.py --check
```

Формат PNG юнита: горизонтальная полоса кадров, width × frames на
height; тело окрашено, фон прозрачен. Игра берёт файл из
`assets/sprites/units/<id>.png` (см. `render/units.cpp`), поэтому
перекраска — это правка `unit_colors.json` + перегенерация.

**Цветные листы BMP.** Полноцветные спрайты лежат в
`assets/art/sprites/WHUM1.png`, `WHUM2.png`, `WORC1.png`, `WORC2.png`,
`WCREAT1.png`, `WCREAT2.png` (256×192, фон `228,0,255`). Карта
«тип → кадр → прямоугольник» и сборка полос — `tools/gen_color_units.py`,
описание — `docs/mechanics/SPRITES_COLOR.md`. `export_unit_colors.py` заливает тело
одним цветом и перезапишет такую замену, поэтому после перехода на цветные
листы его не запускать.

## 12. Пользовательские палитры `braresedit`

Палитры пиксельного редактора не входят в `assets/` и не читаются игрой.
Файлы по умолчанию лежат в `saves/resedit_palettes/`; можно указать любой
путь с расширением `.json` или `.gpl`.

- Native JSON: `format: "braresedit.palette/1"`, `name`, `colors` — массив
  строк `#RRGGBB`/`#RRGGBBAA`, до 256 цветов.
- GIMP Palette: заголовок `GIMP Palette`, `Name:`, строки `R G B [имя]`.
  Альфа-канал GPL не хранит: при чтении и записи используется `A=255`.
- «Перекрасить…» заменяет RGB каждого пикселя с `A>0` на ближайший цвет
  палитры (sRGB, сумма квадратов разностей); альфа остаётся исходной.
- Редактор тайлов, спрайтов юнитов, палитр и перекраски — `braresedit`;
  план и ограничения —
  `docs/archive/RESEDITOR_PLAN.md`.

### 12.1. Редактор `units.json`

`braresedit` читает `units.json` и показывает 28 типов. Редактируются
здоровье, мана, атака, защита, обзор, скан, найм, `requires`, труп,
`carry_*`, `sounds`, `raise_dead`, роль, тип атаки и примечание. Поля `id` и
неиспользуемое `cost` не переписываются. Перед сохранением изменённый
документ проверяется штатным `loadRulesFiles`, затем заменяется атомарно;
копия исходного файла кладётся в `saves/resedit_backups/`.
