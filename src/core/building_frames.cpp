// core/building_frames — реализация.
#include "core/building_frames.h"

#include "core/json.h"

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

std::string loadBuildingFrames(const std::string& path,
                               const std::string& tilesetId,
                               BuildingFrames& out) {
    out.byTile.assign(kTileCount, BuildingFrame{});

    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;

    const json::Value* sets = root.find("sets");
    if (!sets || !sets->isObject()) return path + ": нет объекта sets";

    const json::Value* set = sets->find(tilesetId);
    if (!set) return {};   // для этого набора рамок нет

    const json::Value* frames = set->find("frames");
    if (!frames || !frames->isObject()) return path + ": нет объекта frames";

    for (const auto& kv : frames->obj) {
        int center = -1;
        if (!parseTileKey(kv.first, center))
            return path + ": центр " + kv.first + " вне 0.." +
                   std::to_string(kTileCount - 1);

        BuildingFrame frame;
        frame.tiles.fill(-1);   // контракт: -1 — пустой тайл; для size=2
                                // хвост массива не заполняется циклом ниже
        frame.size = kv.second.find("size")
                         ? kv.second.find("size")->asInt(0)
                         : 0;
        if (frame.size != 2 && frame.size != 3)
            return path + ": у центра " + kv.first + " размер не 2/3";

        const json::Value* tiles = kv.second.find("tiles");
        if (!tiles || !tiles->isArray() ||
            int(tiles->items().size()) != frame.size)
            return path + ": у центра " + kv.first + " не " +
                   std::to_string(frame.size) + " строк";

        int n = 0;
        int rowIndex = 0;
        for (const json::Value& row : tiles->items()) {
            if (!row.isArray() || int(row.items().size()) != frame.size)
                return path + ": у центра " + kv.first + " строка " +
                       std::to_string(rowIndex) + " не " +
                       std::to_string(frame.size);
            for (const json::Value& cell : row.items()) {
                const int tile = cell.asInt(-1);
                if (tile < -1 || tile >= kTileCount)
                    return path + ": у центра " + kv.first + " строка " +
                           std::to_string(rowIndex) + " тайл " +
                           std::to_string(tile) + " вне -1.." +
                           std::to_string(kTileCount - 1);
                frame.tiles[std::size_t(n++)] = tile;
            }
            ++rowIndex;
        }
        out.byTile[std::size_t(center)] = frame;
    }
    return {};
}

const BuildingFrame* buildingFrame(const BuildingFrames& frames, int tile) {
    if (tile < 0 || std::size_t(tile) >= frames.byTile.size()) return nullptr;
    const BuildingFrame& f = frames.byTile[std::size_t(tile)];
    return f.size ? &f : nullptr;
}

}  // namespace br
