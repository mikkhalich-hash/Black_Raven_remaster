// core/tile_rects — реализация.
#include "core/tile_rects.h"

#include <limits>

#include "core/json.h"
#include "core/load_util.h"

namespace br {

tl::expected<TileRects, LoadError> loadTileRects(
    const std::string& path, const std::string& tilesetId) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    TileRects out;

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = "tile_rects";
        const std::size_t rp = msg.find("rects[");
        if (rp != std::string::npos) {
            const std::size_t end = msg.find(']', rp);
            field = end == std::string::npos
                        ? "rects"
                        : msg.substr(rp, end - rp + 1);
        } else if (msg.find("sets") != std::string::npos) {
            field = "sets";
        } else if (msg.find("rects") != std::string::npos) {
            field = "rects";
        }
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };


    const json::Value* sets = root.find("sets");
    if (!sets || !sets->isObject()) return bad(path + ": нет объекта sets");
    const json::Value* set = sets->find(tilesetId);
    if (!set) return out;   // для набора нет таблицы

    const json::Value* rects = set->find("rects");
    if (!rects || !rects->isArray()) return bad(path + ": нет массива rects");

    out.byTile.resize(rects->items().size());
    for (std::size_t i = 0; i < out.byTile.size(); ++i) {
        const json::Value& item = rects->items()[i];
        if (item.isNull()) continue;   // тайла нет — пустой прямоугольник
        if (!item.isArray() || item.items().size() != 4)
            return bad(path + ": rects[" + std::to_string(i) +
                   "] должен быть массивом из 4 чисел");
        constexpr int kMissing = std::numeric_limits<int>::min();
        const int x = item.items()[0].asInt(kMissing);
        const int y = item.items()[1].asInt(kMissing);
        const int w = item.items()[2].asInt(kMissing);
        const int h = item.items()[3].asInt(kMissing);
        if (x == kMissing || y == kMissing || w == kMissing || h == kMissing)
            return bad(path + ": rects[" + std::to_string(i) +
                   "] содержит не число");
        if (x < 0 || y < 0 || w <= 0 || h <= 0)
            return bad(path + ": rects[" + std::to_string(i) +
                   "] имеет неположительные/отрицательные координаты");
        if (x > kTileAtlasWidth || w > kTileAtlasWidth ||
            x > kTileAtlasWidth - w || y > kTileAtlasHeight ||
            h > kTileAtlasHeight || y > kTileAtlasHeight - h)
            return bad(path + ": rects[" + std::to_string(i) +
                   "] выходит за атлас 256x576");
        TileRect& r = out.byTile[i];
        r.x = x;
        r.y = y;
        r.w = w;
        r.h = h;
    }
    return out;
}


}  // namespace br
