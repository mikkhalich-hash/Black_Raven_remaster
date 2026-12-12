# Цветные тайлы карты и здания

> **Примечание (2026-12-12):** ссылки на `docs/sources/*` и `br_port/*` относятся к внешнему архиву-донору и в поставку не входят.

Цветные тайлы — это исходные листы NedoOS `W?LAND.bmp` **без перепаковки**.
`assets/sprites/tiles/w1land.png … w4land.png` — точная копия
`assets/art/objects/w1land.png … w4land.png` (256×576, 16×36).
Игра берёт из неё тайлы по таблице координат.

Палитра `terrain.json` осталась запасным путём и для `--mono-tiles`.

## Источники

| Файл | Что |
|---|---|
| `br_port/.../images/W?LAND.bmp` | 256×576, 36×16 ячеек, палитра EGA |
| `br_port/.../images/W?LAND.dat` | текстовая карта «ячейка BMP → номер тайла» |
| `sources/black_raven_atlas.md` (внешний архив) | координаты блоков зданий |

`W?LAND.dat` содержит 36 строк по 16 чисел. Смещение по Y:

- строки 0..9 → `y = строка`;
- строки 10..35 → `y = строка - 1`;
- 2×2-здания (x ≥ 12) в строках 12/13 и 24/25 — `y = строка`.

Блоки зданий на листе начинаются на **16 px ниже** координат из атласа,
поэтому в таблице координат они сдвинуты на `y + 1`.

## Координаты тайлов

Номер тайла больше не совпадает с позицией в сетке 16×24. Таблица
«тайл → прямоугольник» лежит в `assets/data/tile_rects.json`:

```json
"w1land": {
  "atlas": "sprites/tiles/w1land.png",
  "rects": [
    [0, 32, 16, 16],
    [128, 32, 16, 16]
  ]
}
```

`rect = [x, y, w, h]` — координаты в PNG; `null` — тайла нет (W3).
Генерируется `tools/gen_tile_rects.py` из `W?LAND.dat` и
`building_frames.json`.

## Каталог тайлов

`assets/data/tiles_catalog.json` — человекочитаемое описание (1536
записей):

```json
{"id": 86,
 "name": "building",
 "kind": "building",
 "comment": "Главная, центр",
 "rect": [16, 208, 16, 16],
 "source": [1, 13],
 "used_in_maps": 73}
```

- `rect` — координаты в `sprites/tiles/*.png`;
- `source` — ячейка `W?LAND.bmp` (у зданий +16 px);
- `name`/`kind` — техническое имя;
- `comment` — русское описание;
- `used_in_maps` — сколько раз тайл встречается на картах.

## Сборка

```bat
cd port
python tools\gen_objects_atlas.py   # art/objects/*.png
python tools\gen_color_tiles.py     # копия в sprites/tiles 1:1
python tools\gen_tile_rects.py      # tile_rects.json
python tools\gen_tile_catalog.py    # tiles_catalog.json
```

`gen_color_tiles.py` ничего не перепаковывает и не чистит фон: листы
копируются байт в байт.

## Как рисуется

- `Content` загружает `tile_rects.json` для текущего `TILESET.id`.
- `TileAtlas::buildColor` грузит PNG, а `srcRect(tile)` берёт
  прямоугольник из таблицы.
- `drawBuilding` рисует 3×3/2×2 по `building_frames.json`; у 3×3 рамка
  поднимается на 4 px, чтобы не обрезать конёк.
- Под клетками здания фон рисует тайл земли 1.
- Палитра `terrain.json` используется для проходимости, воды и
  `--mono-tiles`.

## Ограничения

- W3: в `.dat` только 98 тайлов, остальные `null`; в подземельях они не
  используются.
- На исходном листе есть авторские подписи в пустых ячейках; это часть
  BMP, а не наш текст.
- Крыши могут терять отдельные чёрные штрихи только в режиме палитры;
  в цветном режиме лист используется как есть.
