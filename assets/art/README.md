# Графика проекта

## Что здесь осталось

| Каталог | Что лежит | Источник |
|---|---|---|
| `sprites/` | 15 цветных листов автора (W*LAND, WHUM, WORC…) | `.TIF`/`.bmp` из исходников |
| `objects/` | W1–W4 целиком, как в `W?LAND.bmp` | конвертация BMP |
| `units_bmp/` | `color_unit_map.json`, `wmisc_map.json` | карты кадров |

`sprites/` и `objects/` — справочный материал; игра их не читает.

## Что перенесено в `_мусор`

`screens/`, `tiles/`, `maps/`, `maps_terrain/`, `sheets/` и старые атласы
`units_bmp/` перенесены в `_мусор/` в корне репозитория. Это результаты
скриптов; их можно собрать заново:

```bat
python port\tools\art_export.py
python port\tools\spr_from_bmp.py
python port\tools\map_render.py
python port\tools\map_terrain_render.py
python port\tools\export_units_png.py
python port\tools\export_effects.py
python port\tools\export_sounds.py
```

## Где лежит то, что читает игра

Не здесь. Игровые ассеты — в `port/assets/data`, `port/assets/sprites`,
`port/assets/sounds`, `port/assets/music`. Список имён — в
`port/assets/manifest.json`.
