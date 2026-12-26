// core/tile_rects — координаты тайлов в исходном листе W?LAND.
//
// После перехода на лист 256×576 (как в port/assets/art/objects) номер
// тайла больше не равен позиции в сетке 16×24: он берётся из W?LAND.dat.
// Этот модуль читает готовую таблицу «тайл -> прямоугольник».
//
// Зависимости: core/json.h, <vector>, <string>.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Прямоугольник тайла в атласе. w/h == 0 — тайла нет.
struct TileRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool valid() const { return w > 0 && h > 0; }
};

struct TileRects {
    std::vector<TileRect> byTile;   // обычно 385 (0..384)
};

// Ширина листа фиксирована (16 колонок тайлов). Высота может расти вниз
// при создании новых тайлов; исходные W?LAND имели 576 px, фактическая
// высота PNG проверяется TileAtlas::build.
constexpr int kTileAtlasWidth = 256;
constexpr int kTileAtlasHeight = 65535;

// Читает таблицу для указанного набора (w1land..w4land).
//
// Вход: path — tile_rects.json; tilesetId — id из карты.
// Выход: пустая строка при успехе; если набора нет — пустая таблица.
[[nodiscard]] tl::expected<TileRects, LoadError> loadTileRects(
    const std::string& path, const std::string& tilesetId);

}  // namespace br
