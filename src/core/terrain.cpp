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

    auto readPalette = [&](const json::Value& item,
                           TerrainRange& r) -> std::string {
        if (const json::Value* palette = item.find("palette")) {
            if (palette->type != json::Value::Type::Bool)
                return "поле palette должно быть bool";
            r.hasPalette = true;
            r.palette = palette->asBool(true);
        }
        if (const json::Value* group = item.find("palette_group")) {
            if (group->type != json::Value::Type::String)
                return "поле palette_group должно быть строкой";
            r.paletteGroup = group->asString();
        }
        return {};
    };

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
        if (const std::string problem = readPalette(item, r); !problem.empty())
            return bad("ranges[" + std::to_string(out.ranges.size()) +
                       "] " + r.kind + ": " + problem);

        out.ranges.push_back(std::move(r));
    }

    if (out.ranges.empty()) return bad("пустой список диапазонов");

    if (const json::Value* overrides = root.find("overrides")) {
        if (!overrides->isArray()) return bad("overrides должен быть массивом");
        for (std::size_t i = 0; i < overrides->items().size(); ++i) {
            const json::Value& item = overrides->items()[i];
            if (!item.isObject())
                return bad("overrides[" + std::to_string(i) +
                           "] должен быть объектом");
            TerrainRange r;
            const int tile = fieldInt(item, "tile", -1);
            if (tile < 0 || tile > 65535)
                return bad("overrides[" + std::to_string(i) +
                           "]: tile должен быть целым 0..65535");
            for (const TerrainRange& existing : out.overrides)
                if (existing.from == tile)
                    return bad("overrides: повторяется tile " +
                               std::to_string(tile));
            r.from = tile;
            r.to = tile;
            r.kind = fieldStr(item, "kind");
            if (r.kind.empty())
                return bad("overrides[" + std::to_string(i) +
                           "] пустой kind");
            r.name = fieldStr(item, "name");
            r.ink = parseColor(fieldStr(item, "ink"), 0x808080);
            r.paper = parseColor(fieldStr(item, "paper"), 0x000000);
            r.passable = item.find("passable")
                             ? item.find("passable")->asBool(false)
                             : out.defaultPassable;
            if (const std::string problem = readPalette(item, r);
                !problem.empty())
                return bad("overrides[" + std::to_string(i) + "] " + r.kind +
                           ": " + problem);
            out.overrides.push_back(std::move(r));
        }
    }
    return out;
}


const TerrainRange* terrainFor(const TerrainData& data, int tile) {
    for (const TerrainRange& r : data.overrides)
        if (tile == r.from) return &r;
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
