// core/tile_rects — реализация.
#include "core/tile_rects.h"

#include <limits>

#include "core/json.h"

namespace br {

std::string loadTileRects(const std::string& path, const std::string& tilesetId,
                          TileRects& out) {
    out.byTile.clear();
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;

    const json::Value* sets = root.find("sets");
    if (!sets || !sets->isObject()) return path + ": нет объекта sets";
    const json::Value* set = sets->find(tilesetId);
    if (!set) return {};   // для набора нет таблицы

    const json::Value* rects = set->find("rects");
    if (!rects || !rects->isArray()) return path + ": нет массива rects";

    out.byTile.resize(rects->items().size());
    for (std::size_t i = 0; i < out.byTile.size(); ++i) {
        const json::Value& item = rects->items()[i];
        if (item.isNull()) continue;   // тайла нет — пустой прямоугольник
        if (!item.isArray() || item.items().size() != 4)
            return path + ": rects[" + std::to_string(i) +
                   "] должен быть массивом из 4 чисел";
        constexpr int kMissing = std::numeric_limits<int>::min();
        const int x = item.items()[0].asInt(kMissing);
        const int y = item.items()[1].asInt(kMissing);
        const int w = item.items()[2].asInt(kMissing);
        const int h = item.items()[3].asInt(kMissing);
        if (x == kMissing || y == kMissing || w == kMissing || h == kMissing)
            return path + ": rects[" + std::to_string(i) +
                   "] содержит не число";
        if (x < 0 || y < 0 || w <= 0 || h <= 0)
            return path + ": rects[" + std::to_string(i) +
                   "] имеет неположительные/отрицательные координаты";
        if (x > kTileAtlasWidth || w > kTileAtlasWidth ||
            x > kTileAtlasWidth - w || y > kTileAtlasHeight ||
            h > kTileAtlasHeight || y > kTileAtlasHeight - h)
            return path + ": rects[" + std::to_string(i) +
                   "] выходит за атлас 256x576";
        TileRect& r = out.byTile[i];
        r.x = x;
        r.y = y;
        r.w = w;
        r.h = h;
    }
    return {};
}

}  // namespace br
