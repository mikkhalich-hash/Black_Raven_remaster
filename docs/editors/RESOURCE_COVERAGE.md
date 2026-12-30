# Покрытие редактора ресурсов

> Актуально на 2026-12-26. Источник истины по применению — код и
> `docs/status/BETA_STATUS.md`. Цель — полный редактор ресурсов `braresedit`.

| Ресурс | Где редактируется | Статус |
|---|---|---|
| `tile_rects.json`, PNG-атласы тайлов | раздел «Тайлы» | специализированно |
| `terrain.json` overrides, `tile_animations.json` | «Тайлы» → свойства | специализированно (базовые range ещё не в UI) |
| `units.json` | «Юниты» | специализированно, кроме `cost` |
| `units_sprites.json` | «Спрайты» | пиксели и основные метаданные; часть служебных полей не выведена |
| `spells.json` | «Заклинания» | специализированно: мана, поля, копии, удаление |
| `effects.json` + 16 PNG в `sprites/projectiles/` | «Эффекты» | специализированно: PNG-кисть, спрайты, снаряды, стрелы |
| `buildings.json` | «JSON-ресурсы» | полный JSON-текст; специализированной формы пока нет |
| `building_frames.json` | «JSON-ресурсы» | полный JSON-текст |
| `tech.json`, `resources.json` | «JSON-ресурсы» | полный JSON-текст |
| `sounds.json` | «JSON-ресурсы» | полный JSON-текст |
| `corpses.json` + `corpses.png`/`catapult.png` | «JSON-ресурсы» → «Пиксели трупов» | полный JSON-текст, пиксельная кисть/пипетка и сохранение PNG |
| `unit_menu.json`, `building_menu.json` | «JSON-ресурсы» | полный JSON-текст |
| `tiles_semantics.json`, `unit_colors.json` | «JSON-ресурсы» | полный JSON-текст |
| `ui.json`, `keys.json`, `ui_buttons.json`, `tracks.json` | «JSON-ресурсы» | полный JSON-текст; аудио — только пути |
| `manifest.json` | не редактируется | намеренно: точки входа/пути |
| `tiles_catalog.json`, `objects_catalog.json`, `assets/art/` | не редактируются | сгенерированные/справочные |
| `assets/levels/**`, миссии, карты | `braeditor` | вне `braresedit` |

## Ограничения текущего этапа

- JSON-ресурсы проверяются синтаксическим JSON-парсером; для
  `buildings.json`, `building_frames.json`, `tech.json`, `resources.json`,
  `sounds.json`, `corpses.json`, `unit_menu.json`, `building_menu.json`
  дополнительно вызываются штатные загрузчики ядра. Остальные файлы
  (роли, цвета, UI, клавиши, иконки, треки) проверяются только по синтаксису.
- Создание/удаление в JSON-разделе делается правкой текста; ссылки между
  ресурсами автоматически не проверяются.
- Пиксельная правка есть у тайлов, юнитов, эффектов/снарядов и трупов.
