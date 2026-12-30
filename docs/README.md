# Документация проекта

Актуально на **2026-12-30**, стадия — **бета-тестирование**.
Главный документ о состоянии проекта — [status/BETA_STATUS.md](status/BETA_STATUS.md).
Правила ведения документации — [../AGENTS.md](../AGENTS.md).
Индекс описывает только существующие в репозитории документы.

## Структура

| Папка | Содержимое |
|---|---|
| `status/` | статус, инварианты, соответствие ТЗ |
| `reports/` | обзор работ, история исправлений, статус правок ИИ |
| `plans/` | действующие планы |
| `architecture/` | устройство движка, данные, форматы |
| `mechanics/` | механики, тайлы, спрайты, технологии |
| `ui/` | интерфейс |
| `editors/` | редакторы и покрытие |
| `build/` | сборка, окружение, проверки |
| `archive/` | исторические планы |
| `original/` | реверс-инжиниринг исходной игры |
| `mockups/` | макеты интерфейса |

## Статус и правила

| Документ | О чём |
|---|---|
| [status/BETA_STATUS.md](status/BETA_STATUS.md) | **актуальный статус**: что работает, метрики, известные ограничения, карта документации |
| [status/INVARIANTS.md](status/INVARIANTS.md) | инварианты поведения и регрессии, которые нельзя ломать (вынесено из `AGENTS.md` §6) |
| [status/SPEC_COMPLIANCE.md](status/SPEC_COMPLIANCE.md) | соответствие `DEVELOPMENT_SPEC-v4` |

## Планы

| Документ | О чём |
|---|---|
| [plans/BETA_ACTION_PLAN.md](plans/BETA_ACTION_PLAN.md) | итоговый план действий по бете: этапы 1, 2, 4 и E1 завершены, этап 3 отложен, этап 6 ждёт подтверждения 32/32 (подтверждено 23/32) |
| [plans/RESOURCE_EDITOR_PLAN.md](plans/RESOURCE_EDITOR_PLAN.md) | согласованный план полного редактора ресурсов и состояние этапов |

## Отчёты и история

| Документ | О чём |
|---|---|
| [reports/PROGRESS.md](reports/PROGRESS.md) | обзор выполненных работ (обновлён под текущие пути) |
| [reports/AI_FIX_PLAN_STATUS.md](reports/AI_FIX_PLAN_STATUS.md) | статус правок ИИ: закрытые и снятые с реализации пункты (`P1.1/P5.1/P5.2`) |
| [reports/BETA_HISTORY.md](reports/BETA_HISTORY.md) | исторический журнал исправлений и снятых ограничений (бывший §4 `BETA_STATUS.md`) |

## Запуск, сборка, окружение

| Документ | О чём |
|---|---|
| [HOWTO_PLAY.md](HOWTO_PLAY.md) | запуск, управление, добыча, бой |
| [build/WORKING_BUILD.md](build/WORKING_BUILD.md) | рабочий билд: `blackraven.exe`, `braeditor.exe`, `braresedit.exe`, `assets/`, `SDL3.dll` |
| [build/ENVIRONMENT.md](build/ENVIRONMENT.md) | тулчейн, версии, переменные окружения, настройки |
| [architecture/STRUCTURE.md](architecture/STRUCTURE.md) | структура каталогов текущего дерева |
| [build/QUALITY_GATES.md](build/QUALITY_GATES.md) | покрытие gcov, fuzz-smoke, замеры производительности, ASan/UBSan |

## Устройство движка

| Документ | О чём |
|---|---|
| [architecture/ARCHITECTURE.md](architecture/ARCHITECTURE.md) | слои, главный цикл `stepSim`, модули, детерминизм |
| [architecture/SIM.md](architecture/SIM.md) | координаты, тик 50 Гц, структуры состояния |
| [architecture/RENDERING.md](architecture/RENDERING.md) | слои вывода и порядок сортировки |
| [architecture/RESOURCES.md](architecture/RESOURCES.md) | путь данных от файла до экрана |
| [architecture/ASSETS.md](architecture/ASSETS.md) | манифест ассетов и моды |
| [architecture/CONVENTIONS.md](architecture/CONVENTIONS.md) | стандарт комментирования и именования |
| [architecture/ERRORS.md](architecture/ERRORS.md) | конвенция ошибок загрузчиков |
| [architecture/rts_architecture_rules.md](architecture/rts_architecture_rules.md) | правила архитектуры RTS |
| [architecture/rts_code_reuse_guide.md](architecture/rts_code_reuse_guide.md) | правила переиспользования кода |

## Механики, форматы, графика

| Документ | О чём |
|---|---|
| [mechanics/MECHANICS.md](mechanics/MECHANICS.md) | механики оригинала (обзор; детали — в `original/`) |
| [mechanics/MECHANICS_MENU.md](mechanics/MECHANICS_MENU.md) | меню, постройки, производство |
| [mechanics/OBJECTS.md](mechanics/OBJECTS.md) | составные объекты: дома, мосты, деревья |
| [mechanics/BUILDINGS_TILES.md](mechanics/BUILDINGS_TILES.md) | тайлы зданий и лес |
| [mechanics/COLOR_TILES.md](mechanics/COLOR_TILES.md) | цветные тайлы карты и здания |
| [mechanics/SPRITES_COLOR.md](mechanics/SPRITES_COLOR.md) | цветные спрайты юнитов: листы и карта кадров |
| [mechanics/SPRITES_WMISC.md](mechanics/SPRITES_WMISC.md) | трупы, огонь, магия, снаряды из WMISC |
| [mechanics/TECH_MAP.md](mechanics/TECH_MAP.md) | дерево технологий и иконки |
| [mechanics/ORIGINAL_VS_NEDOOS.md](mechanics/ORIGINAL_VS_NEDOOS.md) | отличия версии NedoOS от оригинала |

## Интерфейс и редакторы

| Документ | О чём |
|---|---|
| [ui/UI.md](ui/UI.md) | экраны и раскладка интерфейса |
| [ui/UI_PANEL.md](ui/UI_PANEL.md) | правая панель и таблица `LEVEL` |
| [ui/UI_BUTTONS.md](ui/UI_BUTTONS.md) | иконки кнопок |
| [editors/EDITOR.md](editors/EDITOR.md) | редактор карт `.brmap` |
| [editors/RESOURCE_COVERAGE.md](editors/RESOURCE_COVERAGE.md) | покрытие редактора ресурсов `braresedit` |

## Документация исходной игры (мастер-комплект)

Это реверс-инжиниринг оригинала, а не ТЗ ремастера; решения и ограничения
ремастера — в [status/BETA_STATUS.md](status/BETA_STATUS.md) и
[status/INVARIANTS.md](status/INVARIANTS.md). Главы лежат в `docs/original/`.

| Документ | О чём |
|---|---|
| [original/00_README.md](original/00_README.md) | обзор комплекта и порядок чтения |
| [original/01_АУДИТ.md](original/01_АУДИТ.md) | аудит исходной серии документов |
| [original/02_ЯДРО_И_FSM.md](original/02_ЯДРО_И_FSM.md) | модель времени, структуры, FSM |
| [original/03_УРОВНИ_И_МИССИИ.md](original/03_УРОВНИ_И_МИССИИ.md) | уровни, `.MAP`/`.HER`/`.TSK` |
| [original/04_ЭКОНОМИКА.md](original/04_ЭКОНОМИКА.md) | экономика, цены, апгрейды |
| [original/05_БОЙ.md](original/05_БОЙ.md) | бой, урон, снаряды |
| [original/06_ДВИЖЕНИЕ_И_ТУМАН.md](original/06_ДВИЖЕНИЕ_И_ТУМАН.md) | движение, путь, туман |
| [original/07_МАГИЯ.md](original/07_МАГИЯ.md) | магия и призыв |
| [original/08_ИИ.md](original/08_ИИ.md) | ИИ оригинала: роли, волны, тайминги |
| [original/09_ИНТЕРФЕЙС_И_PC.md](original/09_ИНТЕРФЕЙС_И_PC.md) | интерфейс и PC-слой |
| [original/10_АССЕТЫ.md](original/10_АССЕТЫ.md) | Asset Manifest: кадр, `XPUT`, юниты, тайлы, эффекты, шрифты |
| [original/11_ЗВУК_И_МУЗЫКА.md](original/11_ЗВУК_И_МУЗЫКА.md) | звук и музыка: `pSOUND`, SFX, треки, плеер |
| [original/12_СОХРАНЕНИЕ.md](original/12_СОХРАНЕНИЕ.md) | сохранение оригинала: снимок, шифрование, JSON-схема |
| [original/13_БАГИ_И_ЧЕКЛИСТ.md](original/13_БАГИ_И_ЧЕКЛИСТ.md) | реестр багов, чек-лист аутентичности, глоссарий |
| [original/14_РОЛИКИ.md](original/14_РОЛИКИ.md) | ролики: заставка, мультфильм-интро, два финала, музыка |
| [original/15_ПРИНЦИПЫ_ИИ.md](original/15_ПРИНЦИПЫ_ИИ.md) | принципы ИИ: конвейер волн, такты, роли, реакции |
| [original/16_ЗВУК_УДАРА_МЕЧА.md](original/16_ЗВУК_УДАРА_МЕЧА.md) | звук удара мечом: расследование и новый набор WAV |
| [original/17_ИИ_И_ДАННЫЕ_КАРТ.md](original/17_ИИ_И_ДАННЫЕ_КАРТ.md) | ИИ и данные карты: `.HER`/JSON, роли, цели |
| [../DEVELOPMENT_SPEC-v4.md](../DEVELOPMENT_SPEC-v4.md) | техническое задание ремастера (корень репозитория) |

## Архив

Исторические планы закрыты и перенесены в `docs/archive/` 2026-12-30.
Содержимое не переписывается; пометка «историческое» и актуальный статус — в шапке каждого документа.

| Документ | О чём |
|---|---|
| [archive/TILE_SYSTEM_PLAN.md](archive/TILE_SYSTEM_PLAN.md) | историческое: план типов тайлов, палитры, новых тайлов и общих анимаций (реализован 2026-12-26) |
| [archive/RESEDITOR_PLAN.md](archive/RESEDITOR_PLAN.md) | историческое: план `braresedit` (функциональный объём выполнен 2026-12-26) |
| [archive/DATA_PLAN.md](archive/DATA_PLAN.md) | историческое: план выноса настроек во внешние файлы (устарел; сверено с кодом 2026-12-30) |

Исторические планы, отчёты и выполненные stage-задания 2026-12-11…14
перенесены 2026-12-15 в локальный `tmp/docs/` (вне git). Туда же после
выноса глав 10–13 перенесена историческая сборка `BlackRaven_Master_Bible.md`.

> Скриншоты `docs/screenshots/*.png` отсутствуют в рабочем дереве
> (tracked-файлы удалены до 2026-12-12). Восстановление:
> `git restore -- docs/screenshots`.
