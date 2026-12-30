# Структура каталогов

Актуально на 2026-12-12 (бета). Описывает **текущее** дерево
`BlackRaven_src2`; исторические раскладки `port/`, `br_port/`, `br_src/`
в репозитории отсутствуют.

## Корень репозитория

| Каталог / файл | Что это |
|---|---|
| `src/` | C++20: симуляция, данные, рендер, UI, игра, редакторы (242 файла исходников) |
| `assets/` | игровые данные и ресурсы: `manifest.json`, `data/`, `levels/`, `sprites/`, `music/`, `sounds/`, `intro/` (≈950 файлов) |
| `docs/` | документация: `status/`, `reports/`, `plans/`, `architecture/`, `mechanics/`, `ui/`, `editors/`, `build/`, `archive/`, `original/` (58 `.md`) |
| `tools/` | Python-инструменты экспорта/генерации (62 файла, индекс — `tools/README.md`) |
| `tests/` | тестовые исходники и `smoke/` — проверка SDL3 |
| `scripts/` | `ci_check.py` — UTF-8, документация, сборка, T8 и ctest; `quick_check.py` — быстрый прогон без slow-тестов; `configure.py`/`toolchain.py` — конфигурация и поиск тулчейна; `check_test_counts.py` — числа тестов; `package_release.py` — сборка `release/BlackRaven-beta-YYYY-MM-DD-HHMM`; `coverage_report.py`, `fuzz_smoke.py`, `perf_bench.py`, `sanitizer_smoke.py` — инструментальные проверки из `docs/build/QUALITY_GATES.md` |
| `third_party/` | `tl::expected` (header-only) |
| `toolchain/` | w64devkit + SDL3 3.4.20 (**вне git**, ~800 МБ) |
| `build/` | текущая сборка: `blackraven.exe`, `braeditor.exe`, `braresedit.exe`, `SDL3.dll` (вне git) |
| `build_verify/` | второй сборочный каталог для проверок (вне git, можно удалить) |
| `dist/` | замороженный исторический дистрибутив (вне git, не изменять) |
| `release/` | актуальная поставка, собираемая `scripts/package_release.py` (вне git, игнорируется) |
| `tmp/` | карантин временных и мусорных файлов (вне git, 2026-12-15) |
| `saves/` | сейвы игры: основные и быстрые слоты, `quicksave_meta.json` (вне git) |
| `tmp/_DOCS_BACKUP_2026-12-12/` | копия документации до обновления (59 файлов + манифест) |
| `tmp/_DOC_AUDIT_2026-12-12/` | отчёт аудита документации 2026-12-12 |
| `tmp/_TRIAGE_2026-12-12/` | карантин уборки рабочего каталога 2026-12-12 |
| `tmp/_ARCHIVE_2026-12-13/` | архив старых ассетов (`.fnt`, `w?spr.dat`) |
| `CMakeLists.txt`, `*.cmake` | сборка (C++20, SDL3, MinGW Makefiles) |
| `README.md`, `DEVELOPMENT_SPEC-v4.md` | входные документы проекта (правила RTS — в `docs/architecture/rts_*.md`) |
| `run-game.cmd`, `run-editor.cmd`, `run-resedit.cmd` | запуск игры, редактора карт и редактора ресурсов |
| `settings.example.json` | шаблон настроек; `settings.json`, `progress.json` — данные игрока; сейвы — в `saves/` |
| `merge_split.{bat,ps1,sh}` | служебный бандлер исходников (в сборке не участвует; `bat` вызывает `ps1` с `-MaxChunkBytes 319000`, результат — `part_NNN.txt`) |

## `src/`

| Каталог | Содержимое |
|---|---|
| `src/core/` | детерминированная симуляция без SDL: `sim*.cpp`, `building_access`, `rules`, `level`, `path`, `fog`, `tech`, `assets`, `json` |
| `src/data/` | загрузка JSON-уровней, контента, сейвы (`savegame.cpp`, CRC32) |
| `src/render/` | атласы, сцена, камера, шрифт, звук (SDL3) |
| `src/ui/` | HUD, миникарта, меню, настройки, исследования, отладочное меню |
| `src/game/` | сессия (`session*.cpp`), ввод, группы, CLI, автотесты |
| `src/editor/` | редактор `.brmap`: `main.cpp` (точка входа/CLI/цикл), `state`+`editor_state`, `ui_model`/`ui_theme`/`ui_shell` (режимы, тема, верхняя оболочка), `view`, `input`/`input_key`/`input_mouse`, `ui_helpers`, `document`, `operations`, `persistence`, `autosave`, `layout`, `help_overlay`, `files`, `editor_tests` |
| `src/resedit/` | отдельный `braresedit`: `main.cpp` (SDL3/ImGui), `tile_document` — тайлы, `tile_metadata_document` — `terrain.json overrides` и анимации, `unit_sprite_document` — полосы и кадры юнитов, `unit_rules_document` — `units.json`; общие пиксели/Undo; `palette` — JSON/GPL-палитры; `resedit_tests` — self-test |

## `assets/`

| Каталог | Содержимое |
|---|---|
| `assets/data/` | `units.json`, `buildings.json`, `tech.json`, `spells.json`, `resources.json`, `tracks.json`, `sounds.json`, `ui.json`, `keys.json`, `*_sprites.json`, `wfont.png`, `tile_rects.json`, `tile_animations.json`, `terrain.json` |
| `assets/levels/` | 32 JSON-уровня `level_<campaign>_<NN>.json` (карта, юниты, лимиты, задание) |
| `assets/data/maps/` | 34 старых `.brmap` (v2/v3) для редактора и совместимости |
| `assets/sprites/` | юниты, тайлы, снаряды, трупы, курсоры, UI, иконки |
| `assets/art/` | справочная графика и контактные листы (не читается игрой) |
| `assets/music/`, `assets/sounds/` | WAV/OGG музыка и боевые эффекты |
| `assets/intro/` | интро-кадры, тексты, финалы |
| `assets/manifest.json` | именованные пути и моды |
| `assets/data/tasks/` | `tasks.json` (33 задания) и таблица шрифта |

## `docs/`

| Что | Где |
|---|---|
| Актуальный статус | `docs/status/BETA_STATUS.md` |
| Инварианты | `docs/status/INVARIANTS.md` |
| История исправлений BETA | `docs/reports/BETA_HISTORY.md` |
| Планы/статусы | `docs/reports/PROGRESS.md`, `docs/reports/AI_FIX_PLAN_STATUS.md`, `docs/status/SPEC_COMPLIANCE.md` |
| Спецификация оригинала | `docs/original/` (главы 02–17) |
| Форматы и механики | `docs/mechanics/MECHANICS*.md`, `docs/architecture/RESOURCES.md`, `docs/architecture/ASSETS.md`, `docs/mechanics/SPRITES_*.md` |
| Архив | `docs/archive/` — исторические планы; `tmp/docs/` — исторические планы и отчёты (вне git) |

Индекс — `docs/README.md`.

## Правила

- `assets/` — только то, что читает игра/редактор или генераторы.
- `toolchain/`, `build*/`, `dist/` — вне git; `build/` не коммитится.
- `tmp/_DOCS_BACKUP_*`, `tmp/_DOC_AUDIT_*`, `tmp/_TRIAGE_*`, `tmp/_ARCHIVE_*` —
  замороженные служебные архивы (вне git), не входят в поставку.
- Новые главы спецификации — в тематическую подпапку `docs/` или `docs/original/`, служебные
  артефакты — не в `docs/`.

## Оболочка редактора (2026-12-26)

| Путь | Назначение |
|---|---|
| `src/editor/imgui_shell.{h,cpp}` | новая ImGui-оболочка: меню, тулбар, панель инструментов, правый док, статус-бар, инспектор зоны/триггера |
| `third_party/imgui/` | зафиксированные исходники Dear ImGui + backend SDL3/SDLRenderer3, лицензия MIT |
| `assets/fonts/PTSans-*.ttf`, `assets/fonts/OFL.txt` | шрифты UI с кириллицей и лицензия OFL |
| `docs/mockups/editor_ui_v2_mockup.png` | согласованный статичный макет новой оболочки |

| `src/editor/minimap.{h,cpp}` | кэшированная миниатюра карты: текстура-цель из тайлов атласа, рамка viewport и центрирование камеры по клику |

| `src/editor/imgui_inspector.{h,cpp}` | контекстный инспектор правого дока: поля зоны/триггера, выбор слоёв и применение изменений |

| `src/editor/imgui_dialogs.{h,cpp}` | ImGui-модали F1-справки, F2-размера, ввода имени/текста и подтверждения несохранённых правок |
| `src/editor/help_content.h` | общий текст справки F1 для ImGui-окна и старого fallback |

| `src/resedit/palette.{h,cpp}` | пользовательские палитры JSON и GIMP Palette, цвет и ближайшее совпадение |
| `src/resedit/tile_document.{h,cpp}` | `tile_rects.json` + PNG-тайлы, правка пикселей, перекраска, история и запись с бэкапами |
| `src/resedit/tile_metadata_document.{h,cpp}` | `terrain.json overrides` (тип, палитра) и `tile_animations.json`: загрузка, проверка, запись с бэкапами |
| `src/resedit/spellbook_document.{h,cpp}` | `spells.json`: книга заклинаний, мана, копирование/удаление с проверками ссылок и Undo/Redo |
| `src/resedit/effects_document.{h,cpp}` | `effects.json` и PNG-полосы: эффекты, стрелы, снаряды, пиксельная кисть, копирование/удаление и бэкапы |
| `src/resedit/json_text_document.{h,cpp}` | полный текстовый редактор оставшихся JSON-ресурсов, проверка синтаксиса и бэкапы |
| `src/resedit/corpse_images_document.{h,cpp}` | PNG трупов `corpses.png`/`catapult.png`: загрузка, пиксельная кисть и запись с бэкапами |
| `src/resedit/unit_sprite_document.{h,cpp}` | `units_sprites.json` + PNG-полосы юнитов, кадры, метаданные, перекраска и история |
| `src/resedit/unit_rules_document.{h,cpp}` | `units.json`: характеристики, снимки Undo/Redo, проверка штатным загрузчиком и атомарная запись |
| `src/resedit/main.cpp` | отдельное окно `braresedit` на SDL3 + ImGui: редактор тайлов и вкладка палитр |
| `docs/archive/RESEDITOR_PLAN.md` | план и фактический статус редактора ресурсов |
| `docs/archive/TILE_SYSTEM_PLAN.md` | план типов, палитры и анимаций тайлов; фактическая реализация |
| `docs/plans/RESOURCE_EDITOR_PLAN.md` | согласованный план полного редактора ресурсов и статус этапов |
| `docs/mockups/resedit_*.png` | макеты меню и экрана редактора ресурсов |

| `src/editor/selection.{h,cpp}` | выбор юнита/здания/зоны/триггера и удаление выбранного (кнопка «Удалить»/Del) |
