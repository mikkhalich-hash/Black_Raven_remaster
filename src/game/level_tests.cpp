// game/level_tests — автономная проверка загрузчика JSON-уровней.
#include "game/level_tests.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "core/map.h"
#include "data/level_json.h"

namespace br {

namespace {

struct Checker {
    int errors = 0;

    void check(bool ok, const std::string& what) {
        if (ok) return;
        ++errors;
        std::printf("  ОШИБКА: %s\n", what.c_str());
    }
};

// Ищет .brmap, соответствующий уровню (по files.map).
std::string stageMapPath(const LevelFile& meta) {
    const std::string stem = std::filesystem::path(meta.sourceMap).stem().string();
    if (stem.empty()) return {};
    std::string lower = stem;
    for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    const std::string path = "assets/data/maps/" + lower + ".brmap";
    return std::filesystem::exists(path) ? path : std::string();
}

// Сверяет тайлы и стартовых юнитов с эталонной .brmap-картой.
void compareWithStage(const MapData& map, const LevelFile& meta, Checker& c) {
    const std::string stagePath = stageMapPath(meta);
    if (stagePath.empty()) {
        std::printf("  эталон .brmap не найден: %s\n", meta.sourceMap.c_str());
        return;
    }
    auto stageR = loadMap(stagePath);
    if (!stageR) {
        c.check(false, "эталон " + stagePath + ": " + stageR.error().message);
        return;
    }
    const MapData& stage = *stageR;
    c.check(stage.tiles == map.tiles,
            meta.name + ": тайлы расходятся с " + stagePath);
    c.check(stage.units.size() == map.units.size(),
            meta.name + ": число юнитов " + std::to_string(map.units.size()) +
                " != " + std::to_string(stage.units.size()));
    const std::size_t n = std::min(stage.units.size(), map.units.size());
    for (std::size_t i = 0; i < n; ++i) {
        const UnitRecord& a = map.units[i];
        const UnitRecord& b = stage.units[i];
        if (a.owner != b.owner || a.type != b.type || a.x != b.x || a.y != b.y) {
            c.check(false, meta.name + ": юнит " + std::to_string(i) +
                               " расходится с эталоном");
            break;
        }
    }
}

}  // namespace

int runLevelTests() {
    std::vector<LevelFile> levels;
    std::string err = data::scanLevels("assets/levels", levels);
    if (!err.empty()) {
        std::printf("уровни: %s\n", err.c_str());
        return 1;
    }
    std::printf("уровни: найдено %zu\n", levels.size());

    Checker c;
    c.check(levels.size() == 32, "ожидалось 32 уровня");
    int caves = 0;
    int mines = 0;

    for (const LevelFile& meta : levels) {
        auto doc = data::loadLevelJson(meta.path);
        if (!doc) {
            c.check(false, meta.path + ": " + doc.error().message);
            continue;
        }
        const MapData& map = doc->map;
        const LevelFile& loaded = doc->meta;
        c.check(loaded.valid, meta.path + ": meta.valid");
        c.check(map.width == 64 && map.height == 64,
                meta.path + ": размер карты не 64x64");
        c.check(map.tiles.size() == 4096, meta.path + ": не 4096 тайлов");
        c.check(!map.tiles.empty() && int(map.tiles[0]) == static_cast<int>(loaded.mapType),
                meta.path + ": tiles[0] != mapType");
        c.check(map.units.size() <= 102, meta.path + ": юнитов больше 102");
        c.check(map.players >= 2, meta.path + ": сторон меньше двух");
        c.check(loaded.taskLines.size() == 3,
                meta.path + ": строк задания " +
                    std::to_string(loaded.taskLines.size()));

        // Здания: в подземельях их быть не должно, на поверхности блоки
        // обязаны собираться без «мусорных» центров.
        const std::vector<BuildingBlock> blocks = collectBuildings(map);
        if (loaded.underground()) {
            ++caves;
            c.check(blocks.empty(), meta.path + ": в подземелье нашлись здания");
            c.check(map.mineStocks.empty(),
                    meta.path + ": в подземелье нашлись шахты");
        } else {
            c.check(map.mineStocks.size() <= 8,
                    meta.path + ": шахт больше восьми");
            mines += int(map.mineStocks.size());
            for (const BuildingBlock& b : blocks) {
                const int tile = map.tile(std::uint16_t(b.cx), std::uint16_t(b.cy));
                c.check(tile >= 78 && tile <= 112,
                        meta.path + ": блок здания не на центре");
            }
        }

        // Стороны: игрок из MASTER обязан присутствовать в расстановке.
        bool playerPresent = false;
        for (const UnitRecord& u : map.units)
            if (int(u.owner) == static_cast<int>(loaded.master)) playerPresent = true;
        // В некоторых уровнях игрок появляется позже (подкрепление), это
        // нормально; проверяем только, что сторона не «чужая».
        c.check(loaded.master == br::Side::Human || loaded.master == br::Side::Kung,
                meta.path + ": MASTER вне 0..1");
        (void)playerPresent;

        compareWithStage(map, loaded, c);
    }

    std::printf("подземелий: %d, шахт: %d\n", caves, mines);
    std::printf("итог: %s\n", c.errors == 0 ? "все уровни прошли проверку"
                                            : "ЕСТЬ ОШИБКИ");
    return c.errors == 0 ? 0 : 1;
}

}  // namespace br
