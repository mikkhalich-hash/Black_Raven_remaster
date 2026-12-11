// core/terrain — местность: реализация.
//
// Подробное описание — в core/terrain.h.
#include "core/terrain.h"

#include "core/color.h"
#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

tl::expected<TerrainData, LoadError> loadTerrain(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;

    auto bad = [&](std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "ranges", std::move(msg)});
    };

    TerrainData out;
    out.goMax = fieldInt(root, "go_max", 0);
    if (const json::Value* def = root.find("default_passable"))
        out.defaultPassable = def->asBool(false);

    const json::Value* ranges = root.find("ranges");
    if (!ranges || !ranges->isArray()) return bad("нет массива ranges");

    out.ranges.clear();
    out.ranges.reserve(ranges->items().size());

    for (const json::Value& item : ranges->items()) {
        if (!item.isObject()) return bad("элемент ranges не объект");

        TerrainRange r;
        r.from = fieldInt(item, "from", -1);
        r.to = fieldInt(item, "to", -1);
        r.kind = fieldStr(item, "kind");
        r.name = fieldStr(item, "name");
        r.ink = parseColor(fieldStr(item, "ink"), 0x808080);
        r.paper = parseColor(fieldStr(item, "paper"), 0x000000);
        r.passable = item.find("passable")
                         ? item.find("passable")->asBool(false)
                         : out.defaultPassable;

        if (r.from < 0 || r.to < r.from || r.to > 4095)
            return bad("диапазон " + r.kind + " с неверными границами");
        if (!out.ranges.empty() && r.from <= out.ranges.back().to)
            return bad("диапазоны пересекаются (" + r.kind + ")");

        out.ranges.push_back(std::move(r));
    }

    if (out.ranges.empty()) return bad("пустой список диапазонов");
    return out;
}

std::string loadTerrain(const std::string& path, TerrainData& out) {
    auto result = loadTerrain(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

const TerrainRange* terrainFor(const TerrainData& data, int tile) {
    for (const TerrainRange& r : data.ranges)
        if (tile >= r.from && tile <= r.to) return &r;
    return nullptr;
}

bool tilePassable(const TerrainData& data, int tile) {
    const TerrainRange* r = terrainFor(data, tile);
    return r ? r->passable : data.defaultPassable;
}

int terrainAnimatedTile(int tile, int phase, int waterFrom, int waterTo) {
    if (tile < waterFrom || tile > waterTo) return tile;
    const int u = ((phase % kWaterPhases) + kWaterPhases) % kWaterPhases;
    if (u == 0) return tile;   // базовая фаза 56..60
    return 113 + (tile - waterFrom) + (u - 1) * 5;
}

}  // namespace br
