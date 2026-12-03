# Меню юнитов и зданий: состояние

Реализовано data-driven меню. Картинки и слоты — в
[UNIT_MENUS.xlsx](UNIT_MENUS.xlsx) / [unit_menus.html](unit_menus.html).

## Что сделано

| Что | Где | Статус |
|---|---|---|
| 6 слотов юнита, пустые слоты | `assets/data/unit_menu.json`, `core/unit_menu` | ✅ |
| Страницы крестьянина 2 / 4 / 5 | `unit_menu.json` → `pages` | ✅ |
| Люди: крестьянин, воин, лучник, священник, катапульта, волшебник, стеногрыз, скорпион | `unit_menu.json` | ✅ |
| Кунги: пеоны, лангольер, кунг, некромант, варлок, катапульта, грюнвер | `unit_menu.json` | ✅ |
| Меню зданий по ключу | `assets/data/building_menu.json`, `core/building_menu` | ✅ |
| Церковь: священник + 3 заклинания | `building_menu.json` | ✅ |
| Башня: волшебник + 3 заклинания | `building_menu.json` | ✅ |
| Крепость: 4 юнита, включая катапульту | `building_menu.json`, `buildings.json` | ✅ |
| Лесопилка/конюшня/кузня — апгрейды | `building_menu.json` | ✅ |
| Изба — пища/люди, Городище — дорожки/крестьянин/стена | `building_menu.json`, ключ `main` | ✅ |
| Кунгские здания | `building_menu.json` | ✅ |
| Иконки 1, 3, 27, 47, 58, 59, 71 | `ui_buttons.json` | ✅ |
| Иконки атаки/щита от уровня | `icon_base` + `branch` | ✅ |
| Заклинания закрыты до исследования | `min_level` | ✅ |
| Найм требует здание (лесопилка/конюшня/кузня) | `requires` | ✅ |
| Ветка «Развитие» открывает продвинутые постройки | `tech.json`, `unit_menu.json` | ✅ |
| Развитие 1: церковь/кузня; 2: конюшня/башня | `min_level` + `branch` | ✅ |

## Как работает

- `buildCommands` берёт меню по типу юнита или ключу здания.
- `page` переключает `gApp.cmdPage`; `back` возвращает на 0.
- `research` получает целевой уровень; кнопка 2/3 включается после
  предыдущего.
- `hire` вызывает `orderProduce`; катапульта добавлена в `produces`
  крепости.
- `info` печатает число людей; пища пока считается по людям.
- `path`/`wall` — заглушки: печатают, что не реализованы.
- `attack`/`shield`/`spell` — подсказки; боевая механика заклинаний
  отдельная задача.

## Проверка

- Чистая сборка без предупреждений.
- `--validate-data`: 0 ошибок.
- `--sim-test`, `--fight-test`, `--raise-test`, `--resources-test`,
  `--tech-test` — проходят.
- Скриншоты: [крестьянин](images/unit_menu_worker.png),
  [страница 4](images/unit_menu_worker_page4.png),
  [мечник](images/unit_menu_sword.png),
  [церковь](images/unit_menu_church.png),
  [башня](images/unit_menu_tower.png),
  [Городище/Развитие](images/unit_menu_main_development.png).
- `python tools/check_menus.py`: 0 ошибок.
