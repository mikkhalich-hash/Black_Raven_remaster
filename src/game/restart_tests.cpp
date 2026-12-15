// game/restart_tests — проверка полного сброса карты при рестарте миссии.
#include "game/restart_tests.h"
#include "game/test_temp.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/sim.h"
#include "core/sim_world.h"
#include "data/game_content.h"
#include "data/savegame.h"

namespace br {

namespace {

const char* const kManifest = "assets/manifest.json";

bool sameTiles(const Content& a, const Content& b) {
    return a.map.width == b.map.width && a.map.height == b.map.height &&
           a.map.tiles == b.map.tiles;
}

bool sameBlocks(const Content& a, const Content& b) {
    if (a.buildings.size() != b.buildings.size()) return false;
    for (std::size_t i = 0; i < a.buildings.size(); ++i) {
        if (a.buildings[i].cx != b.buildings[i].cx ||
            a.buildings[i].cy != b.buildings[i].cy ||
            a.buildings[i].size != b.buildings[i].size)
            return false;
    }
    return a.buildingMask == b.buildingMask;
}

bool sameUnits(const SimState& a, const SimState& b) {
    if (a.units.size() != b.units.size()) return false;
    for (std::size_t i = 0; i < a.units.size(); ++i) {
        const UnitState& x = a.units[i];
        const UnitState& y = b.units[i];
        if (x.type != y.type || x.owner != y.owner || x.x != y.x ||
            x.y != y.y || x.alive != y.alive)
            return false;
    }
    return true;
}

bool sameSimBuildings(const SimState& a, const SimState& b) {
    if (a.buildings.size() != b.buildings.size()) return false;
    for (std::size_t i = 0; i < a.buildings.size(); ++i) {
        const BuildingState& x = a.buildings[i];
        const BuildingState& y = b.buildings[i];
        if (x.type != y.type || x.owner != y.owner || x.cx != y.cx ||
            x.cy != y.cy || x.size != y.size || x.alive != y.alive)
            return false;
    }
    return true;
}

// Мутирует content.map.tiles событиями симуляции (пни, дороги, постройки,
// руины). Все шаги подбираются по содержимому карты, поэтому тест не
// зависит от конкретной расстановки.
void mutateWorld(SimState& sim, Content& content) {
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    if (w < 4 || h < 4) return;

    // 1. Срубить дерево.
    int tx = -1;
    int ty = -1;
    for (int y = 1; y < h - 1 && tx < 0; ++y)
        for (int x = 1; x < w - 1 && tx < 0; ++x) {
            const std::uint16_t t =
                content.map.tiles[std::size_t(y) * w + std::size_t(x)];
            if (t == 61 || t == 63 || t == 384) {
                tx = x;
                ty = y;
            }
        }
    if (tx >= 0) {
        sim.felledTrees.push_back(FelledTree{tx, ty});
        applyFelledTrees(sim, content);
    }

    // 2. Построить дорогу.
    int bx = -1;
    int by = -1;
    for (int y = 1; y < h - 1 && bx < 0; ++y)
        for (int x = 1; x < w - 1 && bx < 0; ++x) {
            const std::size_t idx =
                std::size_t(y) * w + std::size_t(x);
            if (content.map.tiles[idx] == 1 &&
                (sim.grid.blocked.empty() || !sim.grid.blocked[idx])) {
                bx = x;
                by = y;
            }
        }
    if (bx >= 0) {
        sim.builtTiles.push_back(BuiltTile{bx, by, 7, false});
        applyBuiltTiles(sim, content);
    } else {
        bx = 2;
        by = 2;
        sim.builtTiles.push_back(BuiltTile{bx, by, 7, false});
        applyBuiltTiles(sim, content);
    }

    // 3. Построить здание.
    const BuildingInfo* hut = content.rules.buildingByKey("hut");
    if (!hut) hut = content.rules.buildingByKey("shack");
    if (hut) {
        NewBuilding nb;
        nb.type = hut->id;
        nb.owner = sim.playerSide;
        nb.cx = w / 2;
        nb.cy = h / 2;
        nb.size = hut->size;
        nb.stage = -1;
        sim.newBuildings.push_back(nb);
        applyNewBuildings(sim, content);
    }

    // 4. Разрушить стартовое здание игрока.
    const BuildingState* victim = nullptr;
    for (const BuildingState& b : sim.buildings) {
        if (b.alive && b.owner == sim.playerSide) {
            victim = &b;
            break;
        }
    }
    if (victim) {
        sim.razedBuildings.push_back(*victim);
        applyDestroyedBuildings(sim, content);
    }
}

}  // namespace

int runRestartMapResetTests(Content& content, std::uint32_t simSeed) {
    (void)content;   // пути заданы явно: JSON-уровень и произвольная .brmap
    int fails = 0;
    auto check = [&](const std::string& what, bool ok) {
        std::printf("  %-68s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto testPath = [&](const std::string& path) {
        const std::string tag = path + ": ";
        Content original;
        const std::string loadErr =
            data::loadGameContent(kManifest, path, original, {});
        check(tag + "исходный уровень загружен", loadErr.empty());
        if (!loadErr.empty()) {
            std::printf("    %s\n", loadErr.c_str());
            return;
        }

        // Эталон: состояние ДО мутаций.
        const SimState baseSim = initSim(original, simSeed);

        Content working = original;
        SimState sim = initSim(working, simSeed);
        mutateWorld(sim, working);
        check(tag + "карта изменена событиями симуляции",
              !sameTiles(working, original));

        // Рестарт: тот же путь, что использует игра.
        Content reloaded;
        const std::string restartErr =
            data::loadGameContent(kManifest, path, reloaded, {});
        check(tag + "перезагрузка уровня прошла", restartErr.empty());
        if (!restartErr.empty()) {
            std::printf("    %s\n", restartErr.c_str());
            return;
        }
        working = std::move(reloaded);
        const SimState restarted = initSim(working, simSeed);

        check(tag + "тайлы совпадают с исходными",
              sameTiles(working, original));
        check(tag + "блоки зданий и маска восстановлены",
              sameBlocks(working, original));
        check(tag + "стартовые юниты восстановлены",
              sameUnits(restarted, baseSim));
        check(tag + "стартовые здания восстановлены",
              sameSimBuildings(restarted, baseSim));

        // Путь карты должен пережить сохранение/загрузку, иначе «Начать
        // с начала» после загрузки сейва откроет не ту карту.
        const std::string savePath =
            testTempPath("restart_map_reset_test.save");
        auto saveR = data::saveGame(restarted, working, savePath);
        check(tag + "сейв записан", bool(saveR));
        if (saveR) {
            Content loaded = working;
            SimState loadedSim;
            auto loadR = data::loadGame(loadedSim, loaded, savePath);
            check(tag + "сейв прочитан", bool(loadR));
            check(tag + "путь карты сохраняется в сейве",
                  bool(loadR) && loaded.mapPath == path);
            check(tag + "путь для «Начать с начала» синхронизирован",
                  bool(loadR) && loaded.levelFile.path == path);
            check(tag + "тайлы после сейва совпадают с исходными",
                  bool(loadR) && sameTiles(loaded, original));
            std::remove(savePath.c_str());
        }
    };

    testPath("assets/levels/level_human_02.json");
    testPath("assets/data/maps/w101_s4.brmap");

    std::printf("итог: %s\n", fails == 0 ? "перезапуск сбрасывает карту"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
