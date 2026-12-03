# Документация проекта

Индекс всех документов. Начинать удобно с [PROGRESS.md](PROGRESS.md) — что уже
работает, и [ROADMAP.md](ROADMAP.md) — куда движемся.

## Как запустить и играть

| Документ | О чём |
|---|---|
| [HOWTO_PLAY.md](HOWTO_PLAY.md) | управление, экономика, группы, нижняя панель, исследования |
| [ENVIRONMENT.md](ENVIRONMENT.md) | тулчейн, версии, переменные окружения, `settings.json`, типичные ошибки |
| [../port/README.md](../port/README.md) | сборка, все флаги `brgame` и `breditor`, структура кода |

## Состояние и планы

| Документ | О чём |
|---|---|
| [PROGRESS.md](PROGRESS.md) | что сделано, что проверено, что осталось |
| [ROADMAP.md](ROADMAP.md) | вехи M0–M10, оценки, риски, правила кода |
| [AUDIT.md](AUDIT.md) | аудит репозитория: структура, документация, гигиена |
| [OPTIMIZATION.md](OPTIMIZATION.md) | мёртвый код, замеры, горячие точки |

## Устройство движка

| Документ | О чём |
|---|---|
| [SIM.md](SIM.md) | координаты, тик 50 Гц, детерминизм, структуры состояния |
| [RENDERING.md](RENDERING.md) | слои вывода и порядок сортировки |
| [RESOURCES.md](RESOURCES.md) | путь данных от файла до экрана, кто что читает |
| [DATA_PLAN.md](DATA_PLAN.md) | план данных: что уже в JSON и что ещё предстоит вынести |
| [CONVENTIONS.md](CONVENTIONS.md) | стандарт комментирования и именования файлов |

## Форматы данных

| Документ | О чём |
|---|---|
| [formats/map.md](formats/map.md) | `.brmap` версий 2 и 3, секции, кайма зданий |
| [formats/level.md](formats/level.md) | параметры уровня `LEVDAT` |
| [formats/task.md](formats/task.md) | задания `.tsk` и таблица шрифта |
| [formats/units.md](formats/units.md) | спрайты юнитов, каталог кадров |
| [formats/rules.md](formats/rules.md) | правила: юниты, здания, технологии |
| [formats/tech.md](formats/tech.md) | дерево исследований |
| [formats/effects.md](formats/effects.md) | снаряды и эффекты |
| [formats/sounds.md](formats/sounds.md) | звуки боя, ноты AY-3-8910 |

## Ассеты и графика

| Документ | О чём |
|---|---|
| [ASSETS.md](ASSETS.md) | манифест, поиск файлов, моды |
| [SPRITES_COLOR.md](SPRITES_COLOR.md) | цветные спрайты юнитов: листы, карта кадров, перекраска |
| [SPRITES_COLOR_MAP.csv](SPRITES_COLOR_MAP.csv) | машиночитаемая карта «тип → кадр → прямоугольник» |
| [SPRITES_WMISC.md](SPRITES_WMISC.md) | трупы, огонь, магия и снаряды из WMISC: разметка и сравнение |
| [COLOR_TILES.md](COLOR_TILES.md) | цветные тайлы карты и здания из W?LAND |
| [OBJECTS.md](OBJECTS.md) | составные объекты целиком: дома, мосты, деревья |
| [STRUCTURE.md](STRUCTURE.md) | каталоги проекта, что используется и что в `_мусор` |
| [unit_menus.html](unit_menus.html) | меню юнитов и зданий с иконками |
| [UNIT_MENUS.xlsx](UNIT_MENUS.xlsx) | то же таблицей Excel с картинками |
| [UNIT_MENU_TASKS.md](UNIT_MENU_TASKS.md) | сверка меню с ТЗ и задания |
| [WMISC_TABLE.xlsx](WMISC_TABLE.xlsx) | визуальная таблица «ресурс — сейчас — WMISC» |
| [BUILDINGS_TILES.md](BUILDINGS_TILES.md) | тайлы зданий и их сборка из каймы |
| [../port/assets/art/README.md](../port/assets/art/README.md) | справочная графика: экраны, тайлы, контактные листы |
| [../port/assets/sprites/units/README.md](../port/assets/sprites/units/README.md) | внешние спрайты юнитов `<id>.png` |
| [assets/tech_icons.docx](assets/tech_icons.docx) | отчёт с иконками меню (Word) |

## Интерфейс

| Документ | О чём |
|---|---|
| [UI.md](UI.md) | экраны, геометрия панели, раскладка |
| [UI_PANEL.md](UI_PANEL.md) | правая панель и таблица `LEVEL` |
| [UI_BUTTONS.md](UI_BUTTONS.md) | листы кнопок и номера иконок |
| [MECHANICS_MENU.md](MECHANICS_MENU.md) | меню зданий в оригинале и в порте |
| [TECH_MAP.md](TECH_MAP.md) | карта технологий и соответствие иконок |

## Оригинал и реверс-инжиниринг

| Документ | О чём |
|---|---|
| [MECHANICS.md](MECHANICS.md) | механика игры, восстановленная из ассемблера Z80 |
| [ORIGINAL_VS_NEDOOS.md](ORIGINAL_VS_NEDOOS.md) | чем версия для NedoOS отличается от оригинала |
| [../port/tools/README.md](../port/tools/README.md) | инструменты разбора и экспорта |
| [sources/AUTHOR_NOTES.md](sources/AUTHOR_NOTES.md) | разбор алгоритмов по дневнику автора |
| [sources/epopea_diary.txt](sources/epopea_diary.txt) | дневник разработки автора (извлечённый текст) |
| [sources/epopee_diary_en.txt](sources/epopee_diary_en.txt) | дневник, английская версия |
