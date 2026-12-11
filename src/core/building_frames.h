// core/building_frames — цветные рамки зданий: центр -> тайлы 3x3/2x2.
//
// На карте здание хранится центром 78..112 и общими краями 120..127.
// В цветном листе у каждого здания свой рисунок; номера его тайлов
// собраны в assets/data/building_frames.json (генератор
// tools/gen_building_frames.py).
//
// Зависимости: <array>, <string>, <vector>; JSON разбирается в .cpp.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Число тайлов в наборе w1land..w4land. Верхняя граница всех индексов
// тайлов в данных (tiles_semantics, building_frames, карты) и в памяти.
// Живёт здесь, а не в content.h: building_frames.cpp не должен зависеть
// от всего Content ради одной константы.
inline constexpr int kTileCount = 385;

// Рамка одного здания: size 2 или 3, tiles — построчно.
struct BuildingFrame {
    int size = 0;                 // 0 — рамки нет
    std::array<int, 9> tiles{};   // -1 — пустой тайл
};

// Все рамки текущего набора тайлов, по индексу центрального тайла.
struct BuildingFrames {
    std::vector<BuildingFrame> byTile;   // kTileCount записей
};

// Читает рамки для указанного набора (w1land..w4land).
//
// Вход: path — building_frames.json; tilesetId — id набора из карты.
// Выход: пустая строка при успехе; если набора нет, рамки пустые.
[[nodiscard]] tl::expected<BuildingFrames, LoadError> loadBuildingFrames(
    const std::string& path, const std::string& tilesetId);
std::string loadBuildingFrames(const std::string& path,
                               const std::string& tilesetId,
                               BuildingFrames& out);

// Рамка по центральному тайлу; nullptr, если её нет.
const BuildingFrame* buildingFrame(const BuildingFrames& frames, int tile);

}  // namespace br
