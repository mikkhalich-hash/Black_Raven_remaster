# Структура каталогов

Актуально на 2026-12-12 (бета). Описывает **текущее** дерево
`BlackRaven_src2`; исторические раскладки `port/`, `br_port/`, `br_src/`
в репозитории отсутствуют.

## Корень репозитория

| Каталог / файл | Что это |
|---|---|
| `src/` | C++20: симуляция, данные, рендер, UI, игра, редактор (178 файлов) |
| `assets/` | игровые данные и ресурсы: `manifest.json`, `data/`, `levels/`, `sprites/`, `music/`, `sounds/`, `intro/` (≈950 файлов) |
| `docs/` | документация: статус, архитектура, главы оригинала, отчёты (56 `.md`) |
| `tools/` | Python-инструменты экспорта/генерации (66 файлов, индекс — `tools/README.md`) |
| `tests/` | тестовые исходники и `smoke/` — проверка SDL3 |
| `scripts/` | `ci_check.py` — UTF-8, сборка, T8 и ctest |
| `third_party/` | `tl::expected` (header-only) |
| `toolchain/` | w64devkit + SDL3 3.4.20 (**вне git**, ~800 МБ) |
| `build/` | текущая сборка: `blackraven.exe`, `braeditor.exe`, `SDL3.dll` (вне git) |
| `build_verify/` | второй сборочный каталог для проверок (вне git, можно удалить) |
| `dist/` | собранный дистрибутив (вне git) |
| `Testing/` | артефакты прогонов ctest в корне (вне git) |
| `_DOCS_BACKUP_2026-12-12/` | копия документации до обновления (59 файлов + манифест) |
| `_DOC_AUDIT_2026-12-12/` | отчёт аудита документации 2026-12-12 |
| `_TRIAGE_2026-12-12/` | карантин уборки рабочего каталога 2026-12-12 |
| `CMakeLists.txt`, `*.cmake` | сборка (C++20, SDL3, MinGW Makefiles) |
| `README.md`, `DEVELOPMENT_SPEC-v4.md`, `rts_*.md` | входные документы проекта |
| `run-game.cmd`, `run-editor.cmd` | запуск игры/редактора |
| `settings.example.json` | шаблон настроек; `settings.json`, `progress.json`, `save_slot1.json` — данные игрока |
| `merge_split.{bat,ps1,sh}` | служебный бандлер исходников (в сборке не участвует) |

## `src/`

| Каталог | Содержимое |
|---|---|
| `src/core/` | детерминированная симуляция без SDL: `sim*.cpp`, `building_access`, `rules`, `level`, `path`, `fog`, `tech`, `assets`, `json` |
| `src/data/` | загрузка JSON-уровней, контента, сейвы (`savegame.cpp`, CRC32) |
| `src/render/` | атласы, сцена, камера, шрифт, звук (SDL3) |
| `src/ui/` | HUD, миникарта, меню, настройки, исследования, отладочное меню |
| `src/game/` | сессия (`session*.cpp`), ввод, группы, CLI, автотесты |
| `src/editor/` | редактор карт `.brmap` |

## `assets/`

| Каталог | Содержимое |
|---|---|
| `assets/data/` | `units.json`, `buildings.json`, `tech.json`, `spells.json`, `resources.json`, `tracks.json`, `sounds.json`, `ui.json`, `keys.json`, `*_sprites.json`, `wfont.png`, `tile_rects.json` |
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
| Актуальный статус | `docs/BETA_STATUS.md` |
| Планы/статусы | `docs/PROGRESS.md`, `AI_FIX_PLAN_STATUS.md`, `SPEC_COMPLIANCE.md` |
| Спецификация оригинала | `docs/chapters/`, `docs/BlackRaven_Master_Bible.md` (историческая сборка) |
| Форматы и механики | `docs/MECHANICS*.md`, `RESOURCES.md`, `ASSETS.md`, `SPRITES_*.md` |
| Архив | `docs/AUDIT*.md`, `OPTIMIZATION.md`, `*_TASKS.md` |

Индекс — `docs/README.md`.

## Правила

- `assets/` — только то, что читает игра/редактор или генераторы.
- `toolchain/`, `build*/`, `dist/` — вне git; `build/` не коммитится.
- `_DOCS_BACKUP_*`, `_DOC_AUDIT_*`, `_TRIAGE_*` — служебные каталоги, не входят
  в поставку; удаляются вручную после разбора.
- Новые главы спецификации — в `docs/` или `docs/chapters/`, служебные
  артефакты — не в `docs/`.
