// core/building_frames — реализация.
#include "core/building_frames.h"

#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Строгий разбор ключа-тайла: только цифры, без atoi.
bool parseTileKey(const std::string& text, int& out) {
    if (text.empty()) return false;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
        if (value >= kTileCount) return false;
    }
    out = value;
    return true;
}

}  // namespace

tl::expected<BuildingFrames, LoadError> loadBuildingFrames(
    const std::string& path, const std::string& tilesetId) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    BuildingFrames out;

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = "building_frames";
        std::size_t cp = msg.find("центра ");
        std::size_t markerLen = std::string("центра ").size();
        if (cp == std::string::npos) {
            cp = msg.find("центр ");
            markerLen = std::string("центр ").size();
        }
        if (cp != std::string::npos) {
            const std::size_t start = cp + markerLen;
            std::size_t end = start;
            while (end < msg.size() && msg[end] != ' ' && msg[end] != ',')
                ++end;
            field = "frames[" + msg.substr(start, end - start) + "]";
        } else if (msg.find("sets") != std::string::npos) {
            field = "sets";
        } else if (msg.find("frames") != std::string::npos) {
            field = "frames";
        }
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    out.byTile.assign(kTileCount, BuildingFrame{});


    const json::Value* sets = root.find("sets");
    if (!sets || !sets->isObject()) return bad(path + ": нет объекта sets");

    const json::Value* set = sets->find(tilesetId);
    if (!set) return out;   // для этого набора рамок нет

    const json::Value* frames = set->find("frames");
    if (!frames || !frames->isObject()) return bad(path + ": нет объекта frames");

    for (const auto& kv : frames->obj) {
        int center = -1;
        if (!parseTileKey(kv.first, center))
            return bad(path + ": центр " + kv.first + " вне 0.." +
                   std::to_string(kTileCount - 1));

        BuildingFrame frame;
        frame.tiles.fill(-1);   // контракт: -1 — пустой тайл; для size=2
                                // хвост массива не заполняется циклом ниже
        frame.size = kv.second.find("size")
                         ? kv.second.find("size")->asInt(0)
                         : 0;
        if (frame.size != 2 && frame.size != 3)
            return bad(path + ": у центра " + kv.first + " размер не 2/3");

        const json::Value* tiles = kv.second.find("tiles");
        if (!tiles || !tiles->isArray() ||
            int(tiles->items().size()) != frame.size)
            return bad(path + ": у центра " + kv.first + " не " +
                   std::to_string(frame.size) + " строк");

        int n = 0;
        int rowIndex = 0;
        for (const json::Value& row : tiles->items()) {
            if (!row.isArray() || int(row.items().size()) != frame.size)
                return bad(path + ": у центра " + kv.first + " строка " +
                       std::to_string(rowIndex) + " не " +
                       std::to_string(frame.size));
            for (const json::Value& cell : row.items()) {
                const int tile = cell.asInt(-1);
                if (tile < -1 || tile >= kTileCount)
                    return bad(path + ": у центра " + kv.first + " строка " +
                           std::to_string(rowIndex) + " тайл " +
                           std::to_string(tile) + " вне -1.." +
                           std::to_string(kTileCount - 1));
                frame.tiles[std::size_t(n++)] = tile;
            }
            ++rowIndex;
        }
        out.byTile[std::size_t(center)] = frame;
    }
    return out;
}


const BuildingFrame* buildingFrame(const BuildingFrames& frames, int tile) {
    if (tile < 0 || std::size_t(tile) >= frames.byTile.size()) return nullptr;
    const BuildingFrame& f = frames.byTile[std::size_t(tile)];
    return f.size ? &f : nullptr;
}

}  // namespace br
