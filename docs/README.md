# Документация проекта

Актуально на **2026-12-27**, стадия — **бета-тестирование**.
Главный документ о состоянии проекта — [BETA_STATUS.md](BETA_STATUS.md).
Правила ведения документации — [../AGENTS.md](../AGENTS.md).
Индекс описывает только существующие в репозитории документы.

## Статус и планы

| Документ | О чём |
|---|---|
| [BETA_STATUS.md](BETA_STATUS.md) | **актуальный статус**: что работает, метрики, известные ограничения, карта документации |
| [BETA_ACTION_PLAN.md](BETA_ACTION_PLAN.md) | итоговый план действий по бете: быстрые исправления, спецтриггеры, проверка кампании, `cARC`, визуальный редактор сценариев E1, финальные ворота |
| [INVARIANTS.md](INVARIANTS.md) | инварианты поведения и регрессии, которые нельзя ломать (вынесено из `AGENTS.md` §6) |
| [PROGRESS.md](PROGRESS.md) | обзор выполненных работ (обновлён под текущие пути) |
| [SPEC_COMPLIANCE.md](SPEC_COMPLIANCE.md) | соответствие `DEVELOPMENT_SPEC-v4` |
| [AI_FIX_PLAN_STATUS.md](AI_FIX_PLAN_STATUS.md) | статус правок ИИ: P1.2–P5, P1.2a (профиль ИИ из `k*`), P2.4 (кулдаун повтора приказа), P2.5 (приоритет зданий и лимит `levTYP=2`), P3.1a/P3.3a/P4.2b (REpeon/ZAMENA/OUTme), P3.4a (отход магов), P4.2a (стартовые рабочие) и P3.4b (заклинания магов) сделаны; P4.1 закрыт; P1.1/P5.1/P5.2 сняты с реализации — реализовывать не будем (решение 2026-12-27) |
| [RESEDITOR_PLAN.md](RESEDITOR_PLAN.md) | план и статус `braresedit`: реализованы тайлы, спрайты юнитов и палитры; настройки юнитов впереди |
| [TILE_SYSTEM_PLAN.md](TILE_SYSTEM_PLAN.md) | план типов тайлов, палитры, новых тайлов и общих анимаций для игры и `braeditor` |
| [RESOURCE_EDITOR_PLAN.md](RESOURCE_EDITOR_PLAN.md) | согласованный план полного редактора ресурсов и состояние этапов |
| [RESOURCE_COVERAGE.md](RESOURCE_COVERAGE.md) | что уже редактируется, где и какие ограничения остаются |

## Запуск, сборка, окружение

| Документ | О чём |
|---|---|
| [HOWTO_PLAY.md](HOWTO_PLAY.md) | запуск, управление, добыча, бой |
| [WORKING_BUILD.md](WORKING_BUILD.md) | рабочий билд: `blackraven.exe`, `braeditor.exe`, `braresedit.exe`, `assets/`, `SDL3.dll` |
| [ENVIRONMENT.md](ENVIRONMENT.md) | тулчейн, версии, переменные окружения, настройки |
| [STRUCTURE.md](STRUCTURE.md) | структура каталогов текущего дерева |
| [QUALITY_GATES.md](QUALITY_GATES.md) | покрытие gcov, fuzz-smoke, замеры производительности, ASan/UBSan |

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
| [MECHANICS.md](MECHANICS.md) | механики оригинала (обзор; детали — в `original/`) |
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
| [ORIGINAL_VS_NEDOOS.md](ORIGINAL_VS_NEDOOS.md) | отличия версии NedoOS от оригинала |
| [EDITOR.md](EDITOR.md) | редактор карт `.brmap` |

## Документация исходной игры (мастер-комплект)

Это реверс-инжиниринг оригинала, а не ТЗ ремастера; решения и ограничения
ремастера — в [BETA_STATUS.md](BETA_STATUS.md) и [INVARIANTS.md](INVARIANTS.md).
Главы лежат в `docs/original/`.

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
| [rts_architecture_rules.md](rts_architecture_rules.md) | правила архитектуры RTS |
| [rts_code_reuse_guide.md](rts_code_reuse_guide.md) | правила переиспользования кода |

## Архив

| Документ | О чём |
|---|---|
| [BETA_HISTORY.md](BETA_HISTORY.md) | исторический журнал исправлений и снятых ограничений (бывший §4 `BETA_STATUS.md`) |

Исторические планы, отчёты и выполненные stage-задания 2026-12-11…14
перенесены 2026-12-15 в локальный `tmp/docs/` (вне git). Туда же после
выноса глав 10–13 перенесена историческая сборка `BlackRaven_Master_Bible.md`.

> Скриншоты `docs/screenshots/*.png` отсутствуют в рабочем дереве
> (tracked-файлы удалены до 2026-12-12). Восстановление:
> `git restore -- docs/screenshots`.
