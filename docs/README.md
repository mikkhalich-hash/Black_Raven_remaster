# Документация проекта

Актуально на **2026-12-13**, стадия — **бета-тестирование**.
Главный документ о состоянии проекта — [BETA_STATUS.md](BETA_STATUS.md).
Правила ведения документации — [../AGENTS.md](../AGENTS.md).
Индекс описывает только существующие в репозитории документы; старые
отчёты помечены как исторические.

## Статус и планы

| Документ | О чём |
|---|---|
| [BETA_STATUS.md](BETA_STATUS.md) | **актуальный статус**: что работает, метрики, известные ограничения, карта документации |
| [PROGRESS.md](PROGRESS.md) | обзор выполненных работ (обновлён под текущие пути) |
| [SPEC_COMPLIANCE.md](SPEC_COMPLIANCE.md) | соответствие `DEVELOPMENT_SPEC-v4` |
| [AI_FIX_PLAN_STATUS.md](AI_FIX_PLAN_STATUS.md) | статус правок ИИ: P1.2–P5, P1.2a (профиль ИИ из `k*`), P2.4 (кулдаун повтора приказа), P2.5 (приоритет зданий и лимит `levTYP=2`), P3.1a/P3.3a/P4.2b (REpeon/ZAMENA/OUTme), P3.4a (отход магов), P4.2a (стартовые рабочие) и P3.4b (заклинания магов) сделаны, P1.1/P4.1/P5.1/P5.2 — нет |
| [AI_FIX_PLAN.md](AI_FIX_PLAN.md) | план правок ИИ (исторический план 2026-12-11) |
| [AI_COMPARISON.md](AI_COMPARISON.md) | сравнение с оригиналом (2026-12-11; часть разделов устарела после P1.2–P5) |
| [PEASANT_ACCESS_PLAN.md](PEASANT_ACCESS_PLAN.md) | план/реализация: доступ крестьян к клеткам периметра зданий, ожидание/повтор при заторе, отдельный пункт «Настройки поведения» |
| [BUGFIX_PLAN_2026-12-13.md](BUGFIX_PLAN_2026-12-13.md) | выполненный план: debug-меню, выбор миссии, реакция охраны, полосы тайлов на зуме 3x |
| [AI_RANGED_MAGE_AUDIT_2026-12-13.md](AI_RANGED_MAGE_AUDIT_2026-12-13.md) | аудит дальнобойных юнитов и приоритета заклинаний у магов |
| [ROADMAP.md](ROADMAP.md) | историческая дорожная карта M0–M10 (статус — в BETA_STATUS) |

## Запуск, сборка, окружение

| Документ | О чём |
|---|---|
| [HOWTO_PLAY.md](HOWTO_PLAY.md) | запуск, управление, добыча, бой |
| [WORKING_BUILD.md](WORKING_BUILD.md) | рабочий билд: `blackraven.exe`, `braeditor.exe`, `assets/`, `SDL3.dll` |
| [ENVIRONMENT.md](ENVIRONMENT.md) | тулчейн, версии, переменные окружения, настройки |
| [STRUCTURE.md](STRUCTURE.md) | структура каталогов текущего дерева |

## Устройство движка

| Документ | О чём |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | слои, главный цикл `stepSim`, модули, детерминизм |
| [SIM.md](SIM.md) | координаты, тик 50 Гц, структуры состояния |
| [RENDERING.md](RENDERING.md) | слои вывода и порядок сортировки |
| [RESOURCES.md](RESOURCES.md) | путь данных от файла до экрана |
| [DATA_PLAN.md](DATA_PLAN.md) | что вынесено в JSON и что осталось |
| [CONVENTIONS.md](CONVENTIONS.md) | стандарт комментирования и именования |
| [ERRORS.md](ERRORS.md) | конвенция ошибок загрузчиков |
| [ASSETS.md](ASSETS.md) | манифест ассетов и моды |

## Механики, форматы, графика

| Документ | О чём |
|---|---|
| [MECHANICS.md](MECHANICS.md) | механики оригинала (обзор; детали — в `chapters/`) |
| [MECHANICS_MENU.md](MECHANICS_MENU.md) | меню, постройки, производство |
| [OBJECTS.md](OBJECTS.md) | составные объекты: дома, мосты, деревья |
| [BUILDINGS_TILES.md](BUILDINGS_TILES.md) | тайлы зданий и лес |
| [COLOR_TILES.md](COLOR_TILES.md) | цветные тайлы карты и здания |
| [SPRITES_COLOR.md](SPRITES_COLOR.md) | цветные спрайты юнитов: листы и карта кадров |
| [SPRITES_WMISC.md](SPRITES_WMISC.md) | трупы, огонь, магия, снаряды из WMISC |
| [UI.md](UI.md) | экраны и раскладка интерфейса |
| [UI_PANEL.md](UI_PANEL.md) | правая панель и таблица `LEVEL` |
| [UI_BUTTONS.md](UI_BUTTONS.md) | иконки кнопок |
| [TECH_MAP.md](TECH_MAP.md) | дерево технологий и иконки |
| [MUSIC_WAV.md](MUSIC_WAV.md) | как получены WAV/OGG музыки (историческая запись) |
| [ORIGINAL_VS_NEDOOS.md](ORIGINAL_VS_NEDOOS.md) | отличия версии NedoOS от оригинала |
| [EDITOR.md](EDITOR.md) | редактор карт `.brmap` |

## Спецификация оригинала (мастер-комплект)

| Документ | О чём |
|---|---|
| [chapters/00_README.md](chapters/00_README.md) | обзор комплекта и порядок чтения |
| [chapters/01_АУДИТ.md](chapters/01_АУДИТ.md) | аудит исходной серии документов |
| [chapters/02_ЯДРО_И_FSM.md](chapters/02_ЯДРО_И_FSM.md) | модель времени, структуры, FSM |
| [chapters/03_УРОВНИ_И_МИССИИ.md](chapters/03_УРОВНИ_И_МИССИИ.md) | уровни, `.MAP`/`.HER`/`.TSK` |
| [chapters/04_ЭКОНОМИКА.md](chapters/04_ЭКОНОМИКА.md) | экономика, цены, апгрейды |
| [chapters/05_БОЙ.md](chapters/05_БОЙ.md) | бой, урон, снаряды |
| [chapters/06_ДВИЖЕНИЕ_И_ТУМАН.md](chapters/06_ДВИЖЕНИЕ_И_ТУМАН.md) | движение, путь, туман |
| [chapters/07_МАГИЯ.md](chapters/07_МАГИЯ.md) | магия и призыв |
| [chapters/08_ИИ.md](chapters/08_ИИ.md) | ИИ оригинала: роли, волны, тайминги |
| [chapters/09_ИНТЕРФЕЙС_И_PC.md](chapters/09_ИНТЕРФЕЙС_И_PC.md) | интерфейс и PC-слой |
| [BlackRaven_Master_Bible.md](BlackRaven_Master_Bible.md) | историческая сборка v1.0 (главы 02–13) |
| [DEVELOPMENT_SPEC-v4.md](DEVELOPMENT_SPEC-v4.md) | техническое задание ремастера |
| [rts_architecture_rules.md](rts_architecture_rules.md) | правила архитектуры RTS |
| [rts_code_reuse_guide.md](rts_code_reuse_guide.md) | правила переиспользования кода |

## Архив и выполненные задания

| Документ | О чём |
|---|---|
| [AUDIT.md](AUDIT.md) | исторический аудит репозитория (port-эпоха) |
| [AUDIT_FIXES.md](AUDIT_FIXES.md) | исторический ответ на аудит модулей ядра |
| [OPTIMIZATION.md](OPTIMIZATION.md) | исторический отчёт об оптимизации |
| [NEXT_STAGE_TASKS.md](NEXT_STAGE_TASKS.md) | выполненное stage-задание 2 |
| [PRIMITIVES_TASKS.md](PRIMITIVES_TASKS.md) | выполненное задание primitive-загрузчиков |
| [SAVEGAME_TASKS.md](SAVEGAME_TASKS.md) | выполненное stage-задание 3 |
| [STAGE4_TASKS.md](STAGE4_TASKS.md) | выполненное stage-задание 4 |
| [UNIT_MENU_TASKS.md](UNIT_MENU_TASKS.md) | меню юнитов и зданий |

> Скриншоты `docs/screenshots/*.png` отсутствуют в рабочем дереве
> (tracked-файлы удалены до 2026-12-12). Восстановление:
> `git restore -- docs/screenshots`.
