#include "game/core_tests_internal.h"
#include "game/test_temp.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/sim.h"
#include "core/sim_internal.h"
#include "data/savegame.h"
#include "render/world_view.h"
#include "ui/debug_menu.h"
#include "ui/hud.h"

namespace br {

void runCoreEconomyTests(Content& content, std::uint32_t simSeed,
                         CoreTestRunner& runner) {
    // 11. Срубленное дерево: тайл 6, клетка снова проходима.
    {
        // Проверки кромок леса меняют карту; работаем с копией, чтобы не
        // влиять на последующие секции core.
        Content localContent = content;
        int fx = -1;
        int fy = -1;
        for (int y = 1; y < content.map.height - 1 && fy < 0; ++y)
            for (int x = 1; x < content.map.width - 1; ++x) {
                const int v = localContent.map.tile(std::uint16_t(x),
                                                    std::uint16_t(y));
                if (v >= 61 && v <= 63 && !localContent.tileRoles.forest.empty()) {
                    bool forest = false;
                    for (int t : localContent.tileRoles.forest)
                        if (t == v) forest = true;
                    if (!forest) continue;
                } else if (v < 61 || v > 63) {
                    continue;
                }
                fx = x;
                fy = y;
                break;
            }
        runner.check("лес: найдена клетка", fx >= 0);
        if (fx >= 0) {
            runner.check("лес: тайл пня есть в атласе",
                  localContent.tileRects.byTile.size() > 6 &&
                      localContent.tileRects.byTile[6].valid());
            SimState sim = initSim(localContent, simSeed);
            sim.felledTrees.push_back(FelledTree{fx, fy});
            br::applyFelledTrees(sim, localContent);
            runner.check("лес: тайл заменён пнём",
                  (localContent.map.tile(std::uint16_t(fx),
                                         std::uint16_t(fy))) == 6);
            runner.check("лес: клетка разблокирована",
                  sim.grid.free(fx, fy));
        }

        // Кромки: вырубка сверху даёт макушку 61, снизу — низ 63.
        if (localContent.map.width > 10 && localContent.map.height > 10) {
            const int w = int(localContent.map.width);
            localContent.map.tiles[std::size_t(3) * w + 5] = 1;
            localContent.map.tiles[std::size_t(4) * w + 5] = 61;
            localContent.map.tiles[std::size_t(5) * w + 5] = 62;
            localContent.map.tiles[std::size_t(6) * w + 5] = 62;
            localContent.map.tiles[std::size_t(7) * w + 5] = 63;
            localContent.map.tiles[std::size_t(8) * w + 5] = 1;

            SimState edgeSim = initSim(localContent, simSeed);
            edgeSim.felledTrees.push_back(FelledTree{5, 4});
            edgeSim.felledTrees.push_back(FelledTree{5, 7});
            br::applyFelledTrees(edgeSim, localContent);
            runner.check("лес: после вырубки сверху сосед стал макушкой (61)",
                  (localContent.map.tile(5, 5)) == 61);
            runner.check("лес: после вырубки снизу сосед стал низом (63)",
                  (localContent.map.tile(5, 6)) == 63);
        }
    }

    // 14. Потеря склада: рабочий стоит с грузом, после нового склада — сдаёт.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int woodIdx = content.resources.woodIndex;
        const int woodBefore = sim.pools[side].amount(side, woodIdx);

        int workerId = -1;
        int wx = 15;
        int wy = 15;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.type = 1;
                u.harvestPhase = 2;
                u.harvestMine = false;
                u.harvestX = wx;
                u.harvestY = wy;
                u.carryKind = woodIdx;
                u.carryAmount = 100;
                u.action = UnitAction::Move;
                wx = u.x / kCellUnits;
                wy = u.y / kCellUnits;
                break;
            }
        }

        for (BuildingState& b : sim.buildings)
            if (b.alive && b.owner == side) b.alive = false;

        if (workerId >= 0) {
            for (int t = 0; t < 10; ++t) stepSim(sim, content);
            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            runner.check("добыча: без склада рабочий стоит с грузом",
                  w && w->action == UnitAction::Idle &&
                      w->carryAmount == 100);

            int sx = -1;
            int sy = -1;
            for (int r = 3; r <= 10 && sx < 0; ++r)
                for (int dy = -r; dy <= r && sx < 0; ++dy)
                    for (int dx = -r; dx <= r && sx < 0; ++dx) {
                        const int cx = wx + dx;
                        const int cy = wy + dy;
                        if (canPlaceBuilding(sim, content, 2, cx, cy)) {
                            sx = cx;
                            sy = cy;
                        }
                    }

            if (sx >= 0) {
                debugBuildBuilding(sim, content, side, 2, sx, sy);
                for (int t = 0; t < 400; ++t) {
                    stepSim(sim, content);
                    if (sim.pools[side].amount(side, woodIdx) > woodBefore)
                        break;
                }
                runner.check("добыча: после новой лесопилки груз сдан",
                      sim.pools[side].amount(side, woodIdx) ==
                          woodBefore + 100);
            }
        }
    }

    // 15. Ближайший склад: лесопилка ближе главного здания.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int woodIdx = content.resources.woodIndex;
        for (BuildingState& b : sim.buildings)
            if (b.owner == side) b.alive = false;

        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.x = 30 * kCellUnits + kCellUnits / 2;
                u.y = 30 * kCellUnits + kCellUnits / 2;
                u.type = 1;
                u.harvestPhase = 2;
                u.harvestMine = false;
                u.harvestX = 28;
                u.harvestY = 30;
                u.carryKind = woodIdx;
                u.carryAmount = 100;
                u.action = UnitAction::Idle;
                break;
            }
        }
        if (workerId >= 0) {
            debugBuildBuilding(sim, content, side, 0, 10, 10);
            debugBuildBuilding(sim, content, side, 2, 34, 30);
            stepSim(sim, content);
            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            runner.check("добыча: выбран ближайший склад (лесопилка)",
                  w && std::abs(w->targetX - 34) <= 3 &&
                      std::abs(w->targetY - 30) <= 3);
        }
    }

    // 20. Подземелье: дверь ломается за 48 тиков, без леса и кромок.
    {
        Content cave = content;
        cave.levelFile.valid = true;
        cave.levelFile.mapType = br::MapType::Underground;
        cave.map.width = 16;
        cave.map.height = 16;
        cave.map.tiles.assign(16 * 16, 1);
        cave.map.tiles[5 * 16 + 8] = 62;
        cave.map.tiles[6 * 16 + 8] = 62;

        SimState sim = initSim(cave, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 7 * kCellUnits + kCellUnits / 2;
        w.y = 6 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        const int woodIdx = cave.resources.woodIndex;
        const int woodBefore = sim.pools[0].amount(0, woodIdx);

        const bool ordered = orderHarvestAt(sim, cave, w.id, 8, 6, false);
        runner.check("подземелье: приказ сломать дверь принят", ordered);

        for (int t = 0; t < 60; ++t) {
            stepSim(sim, cave);
            br::applyFelledTrees(sim, cave);
        }

        const UnitState* workerAfter = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) workerAfter = &u;
        const int clearedTile = cave.map.tile(8, 6);
        const int neighborTile = cave.map.tile(8, 5);

        runner.check("подземелье: проход открыт (тайл 6, проходимо)",
              clearedTile == 6 && sim.grid.free(8, 6));
        runner.check("подземелье: дерево не начислено, рабочий в Idle",
              sim.pools[0].amount(0, woodIdx) == woodBefore &&
                  workerAfter && workerAfter->action == UnitAction::Idle &&
                  workerAfter->carryAmount == 0);
        runner.check("подземелье: кромки леса у соседнего тайла не менялись",
              neighborTile == 62);
    }

    // 21. Стройка: грунт, дорога своего цвета в периметре, лимиты.
    {
        Content roadContent = content;
        roadContent.map.width = 20;
        roadContent.map.height = 20;
        roadContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(roadContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.pools[0].add(0, roadContent.resources.moneyIndex, 5000);
        sim.pools[0].add(0, roadContent.resources.woodIndex, 5000);

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 5 * kCellUnits + kCellUnits / 2;
        w.y = 10 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        int hutId = -1;
        for (const BuildingInfo& bi : roadContent.rules.buildings)
            if (bi.key == "hut") hutId = bi.id;

        if (hutId >= 0) {
            std::string why;
            runner.check("стройка: без дороги рядом запрещена",
                  !canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0) &&
                      !orderBuild(sim, roadContent, w.id, hutId, 10, 10,
                                  &why));

            roadContent.map.tiles[10 * 20 + 11] = 8;
            runner.check("стройка: чужая дорога не подходит",
                  !canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0));

            roadContent.map.tiles[10 * 20 + 11] = 7;
            runner.check("стройка: со своей дорогой разрешена",
                  canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0) &&
                      orderBuild(sim, roadContent, w.id, hutId, 10, 10,
                                 &why));
        }
    }

    // 22. Постройка дорог: очередь builtTiles, 50 золота, тайл 7/8.
    {
        Content pathContent = content;
        pathContent.map.width = 20;
        pathContent.map.height = 20;
        pathContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(pathContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        const int moneyIdx = pathContent.resources.moneyIndex;
        sim.pools[0].add(0, moneyIdx, 200);

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 5;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);

        std::string why;
        runner.check("дорога: вдали от базы запрещена",
              !orderBuildPath(sim, pathContent, 0, 15, 15, &why));

        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        const bool built1 = orderBuildPath(sim, pathContent, 0, 7, 5, &why);
        br::applyBuiltTiles(sim, pathContent);
        runner.check("дорога: у здания построена за 50 золота",
              built1 &&
                  sim.pools[0].amount(0, moneyIdx) == moneyBefore - 50 &&
                  (pathContent.map.tile(7, 5)) == 7);

        const bool built2 = orderBuildPath(sim, pathContent, 0, 8, 5, &why);
        br::applyBuiltTiles(sim, pathContent);
        runner.check("дорога: продолжена от существующей дороги",
              built2 && (pathContent.map.tile(8, 5)) == 7);
    }

    // 23. Частокол: 100/75, лимит |dx|<5, тайл 66 и блокировка клетки.
    {
        Content wallContent = content;
        wallContent.map.width = 20;
        wallContent.map.height = 20;
        wallContent.map.tiles.assign(20 * 20, 1);
        wallContent.limits.valid = true;
        wallContent.limits.sides[0].wall = 1;

        SimState sim = initSim(wallContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        const int moneyIdx = wallContent.resources.moneyIndex;
        const int woodIdx = wallContent.resources.woodIndex;
        sim.pools[0].add(0, moneyIdx, 500);
        sim.pools[0].add(0, woodIdx, 500);

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 5;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);

        std::string why;
        runner.check("частокол: на расстоянии 5 от здания запрещён",
              !orderBuildWall(sim, wallContent, 0, 11, 5, &why));

        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        const int woodBefore = sim.pools[0].amount(0, woodIdx);
        const bool built = orderBuildWall(sim, wallContent, 0, 10, 5, &why);
        br::applyBuiltTiles(sim, wallContent);
        runner.check("частокол: построен за 100/75, клетка заблокирована",
              built &&
                  sim.pools[0].amount(0, moneyIdx) == moneyBefore - 100 &&
                  sim.pools[0].amount(0, woodIdx) == woodBefore - 75 &&
                  (wallContent.map.tile(10, 5)) == 66 &&
                  !sim.grid.free(10, 5));

        wallContent.limits.sides[0].wall = 0;
        runner.check("частокол: при hWALL=0 запрещён",
              !canPlaceWall(sim, wallContent, 0, 9, 5));
    }

    // 27. Ремонт срывается новым приказом движения.
    {
        SimState sim = initSim(content, simSeed);
        const int side = content.mission.human;
        int workerId = -1;
        int buildingId = -1;
        for (const UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                break;
            }
        }
        for (BuildingState& b : sim.buildings) {
            const BuildingInfo* info = content.rules.building(b.type);
            if (!b.alive || b.owner != side || !info || info->key == "mine")
                continue;
            b.hp = info->health / 2;
            buildingId = b.id;
            break;
        }
        if (workerId >= 0 && buildingId >= 0) {
            auto findWorker = [&]() -> UnitState* {
                for (UnitState& u : sim.units)
                    if (u.id == workerId) return &u;
                return nullptr;
            };
            sim.pools[0].add(0, content.resources.moneyIndex, 500);
            sim.pools[0].add(0, content.resources.woodIndex, 500);
            runner.check("ремонт: приказ на прерывание принят",
                  orderRepair(sim, content, workerId, buildingId));
            for (int i = 0; i < 10; ++i) stepSim(sim, content);

            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            int tx = -1;
            int ty = -1;
            if (w) {
                const int wx = w->x / kCellUnits;
                const int wy = w->y / kCellUnits;
                for (int r = 2; r <= 6 && tx < 0; ++r)
                    for (int dy = -r; dy <= r && tx < 0; ++dy)
                        for (int dx = -r; dx <= r; ++dx) {
                            if (!sim.grid.free(wx + dx, wy + dy)) continue;
                            tx = wx + dx;
                            ty = wy + dy;
                            break;
                        }
            }
            if (tx >= 0) {
                runner.check("ремонт: новый приказ движения принят",
                      orderMove(sim, workerId, tx, ty));
                runner.check("ремонт: приказ ремонта снят",
                      findWorker()->repairBuildingId < 0);
                for (int i = 0; i < 8; ++i) stepSim(sim, content);
                const UnitState* after = findWorker();
                runner.check("ремонт: рабочий больше не приклеен к зданию",
                      after && after->action != UnitAction::Repair);
            }
        }
    }

    // 28. Рубка: обход острова, район приказа и распределение группы.
    {
        Content fContent = content;
        fContent.map.width = 24;
        fContent.map.height = 24;
        fContent.map.tiles.assign(24 * 24, 1);

        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const int wx = 6 + dx;
                const int wy = 5 + dy;
                fContent.map.tiles[std::size_t(wy) * 24 +
                                   std::size_t(wx)] =
                    (dx == 0 && dy == 0) ? 63 : 56;
            }
        fContent.map.tiles[10 * 24 + 3] = 63;
        fContent.map.tiles[10 * 24 + 2] = 63;
        fContent.map.tiles[10 * 24 + 15] = 63;
        fContent.map.tiles[10 * 24 + 16] = 63;

        SimState sim = initSim(fContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 10;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                sim.grid.blocked[std::size_t(10 + dy) * 24 +
                                 std::size_t(5 + dx)] = 1;

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 6 * kCellUnits + kCellUnits / 2;
        w.y = 8 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        runner.check("лес: приказ рубить принят",
              orderHarvest(sim, fContent, w.id, false));
        const UnitState* worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        runner.check("лес: дерево на недоступном острове пропущено",
              worker && !(worker->harvestX == 6 && worker->harvestY == 5));

        runner.check("лес: приказ на рощу (15,10) принят",
              orderHarvestAt(sim, fContent, w.id, 15, 10, false));
        const int woodIdx = fContent.resources.woodIndex;
        const int woodStart = sim.pools[0].amount(0, woodIdx);
        for (int t = 0; t < 2000; ++t) {
            stepSim(sim, fContent);
            br::applyFelledTrees(sim, fContent);
            if (sim.pools[0].amount(0, woodIdx) > woodStart) break;
        }
        stepSim(sim, fContent);
        worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        runner.check("лес: рабочий вернулся в район приказа (16,10)",
              worker && worker->harvestX == 16 && worker->harvestY == 10);

        // Клик в глубь чащи: цель — доступная кромка, origin — центр.
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int fx = 19 + dx;
                const int fy = 19 + dy;
                fContent.map.tiles[std::size_t(fy) * 24 +
                                   std::size_t(fx)] =
                    (dx == 0 && dy == 0) ? 62 : 63;
                sim.grid.blocked[std::size_t(fy) * 24 +
                                 std::size_t(fx)] = 1;
            }
        const bool deepOk = orderHarvestAt(sim, fContent, w.id, 19, 19, false);
        worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        runner.check("лес: клик в глубь чащи перенаправлен на кромку",
              deepOk && worker && worker->harvestOriginX == 19 &&
                  worker->harvestOriginY == 19 &&
                  !(worker->harvestX == 19 && worker->harvestY == 19) &&
                  worker->action == UnitAction::Move && !worker->path.empty());

        // Два рабочих из группы получают разные деревья.
        UnitState w2;
        w2.id = sim.nextUnitId++;
        w2.type = 0;
        w2.owner = 0;
        w2.x = 7 * kCellUnits + kCellUnits / 2;
        w2.y = 8 * kCellUnits + kCellUnits / 2;
        w2.hp = 50;
        w2.alive = true;
        sim.units.push_back(w2);

        const std::vector<int> group{w.id, w2.id};
        const int assigned = orderGroupHarvestAt(sim, fContent, group, 19, 19);
        const UnitState* u1 = nullptr;
        const UnitState* u2 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        runner.check("лес: группа получила разные деревья",
              assigned == 2 && u1 && u2 &&
                  (u1->harvestX != u2->harvestX ||
                   u1->harvestY != u2->harvestY));

        orderStop(sim, w.id);
        orderStop(sim, w2.id);
        const int autoAssigned = orderGroupHarvest(sim, fContent, group, false);
        u1 = nullptr;
        u2 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        runner.check("лес: orderGroupHarvest распределил группу",
              autoAssigned == 2 && u1 && u2 && u1->harvestX >= 0 &&
                  u2->harvestX >= 0 &&
                  (u1->harvestX != u2->harvestX ||
                   u1->harvestY != u2->harvestY));

        // Проверка 6: групповой приказ на шахту.
        orderStop(sim, w.id);
        orderStop(sim, w2.id);
        int mineType = -1;
        for (const BuildingInfo& bi : fContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;
        if (mineType >= 0) {
            placeBuildingTiles(fContent.map, 78, 3, 12, 5);
            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 12;
            mineBld.cy = 5;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(5 + dy) * 24 +
                                     std::size_t(12 + dx)] = 1;

            const int mineAssigned =
                orderGroupHarvest(sim, fContent, group, true);
            u1 = nullptr;
            u2 = nullptr;
            for (const UnitState& u : sim.units) {
                if (u.id == w.id) u1 = &u;
                if (u.id == w2.id) u2 = &u;
            }
            runner.check("шахта: orderGroupHarvest отправил всю группу на рудник",
                  mineAssigned == 2 && u1 && u2 && u1->harvestMine &&
                      u1->harvestX == 12 && u1->harvestY == 5 &&
                      u2->harvestMine && u2->harvestX == 12 &&
                      u2->harvestY == 5);
        }
    }

    // 29. Позиционирование лесоруба: поворот к дереву, смена цели и fallback.
    {
        Content hContent = content;
        hContent.map.width = 16;
        hContent.map.height = 16;
        hContent.map.tiles.assign(16 * 16, 1);
        // Два дерева рядом: (10,8) и (10,9).
        hContent.map.tiles[8 * 16 + 10] = 61;
        hContent.map.tiles[9 * 16 + 10] = 63;

        SimState sim = initSim(hContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        // Два рабочих у дерева (10,8): у w1 задаём направление «вниз» (0),
        // чтобы проверить разворот на восток (2 — вправо, к (10,8)).
        UnitState w1;
        w1.id = sim.nextUnitId++;
        w1.type = 0;
        w1.owner = 0;
        w1.x = 9 * kCellUnits + kCellUnits / 2;
        w1.y = 8 * kCellUnits + kCellUnits / 2;
        w1.direction = 0;
        w1.hp = 50;
        w1.alive = true;
        sim.units.push_back(w1);

        UnitState w2;
        w2.id = sim.nextUnitId++;
        w2.type = 0;
        w2.owner = 0;
        w2.x = 9 * kCellUnits + kCellUnits / 2;
        w2.y = 7 * kCellUnits + kCellUnits / 2;
        w2.direction = 0;
        w2.hp = 50;
        w2.alive = true;
        sim.units.push_back(w2);

        orderHarvestAt(sim, hContent, w1.id, 10, 8, false);
        orderHarvestAt(sim, hContent, w2.id, 10, 8, false);
        for (int t = 0; t < 20; ++t) stepSim(sim, hContent);

        const UnitState* u1 = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w1.id) u1 = &u;
        runner.check("лес: рабочий повернулся лицом к дереву (направление восток)",
              u1 && u1->action == UnitAction::Harvest && u1->direction == 2);

        // Имитируем срубку (10,8): оба переходят на единственное оставшееся (10,9).
        sim.felledTrees.push_back(FelledTree{10, 8});
        br::applyFelledTrees(sim, hContent);

        for (int t = 0; t < 5; ++t) stepSim(sim, hContent);
        const UnitState* u2 = nullptr;
        u1 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w1.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        runner.check("лес: после срубки fallback на единственное занятое дерево",
              u1 && u2 && u1->harvestX == 10 && u1->harvestY == 9 &&
                  u2->harvestX == 10 && u2->harvestY == 9);

        // Добавляем второе свободное дерево (11,9): третий рабочий w3 должен
        // выбрать свободное (11,9), а не занятое (10,9).
        hContent.map.tiles[9 * 16 + 11] = 63;
        sim.grid.blocked[9 * 16 + 11] = 1;

        UnitState w3;
        w3.id = sim.nextUnitId++;
        w3.type = 0;
        w3.owner = 0;
        w3.x = 11 * kCellUnits + kCellUnits / 2;
        w3.y = 8 * kCellUnits + kCellUnits / 2;
        w3.hp = 50;
        w3.alive = true;
        sim.units.push_back(w3);

        orderHarvest(sim, hContent, w3.id, false);
        const UnitState* u3 = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w3.id) u3 = &u;
        runner.check("лес: при наличии свободного дерева оно выбрано вместо занятого",
              u3 && u3->harvestX == 11 && u3->harvestY == 9);
    }

    // 30. Выход рабочего из плотно окружённой шахты.
    {
        Content mineContent = content;
        mineContent.map.width = 20;
        mineContent.map.height = 20;
        mineContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mineContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mineContent.map, 78, 3, 10, 10);

            SimState sim = initSim(mineContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 10;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 10;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);

            // Блокируем саму шахту 3x3 и кольцо препятствий до радиуса 5,
            // оставляя свободный проход только на расстоянии 6 клеток.
            for (int dy = -5; dy <= 5; ++dy) {
                for (int dx = -5; dx <= 5; ++dx) {
                    const int gx = 10 + dx;
                    const int gy = 10 + dy;
                    sim.grid.blocked[std::size_t(gy) * 20 + std::size_t(gx)] =
                        1;
                }
            }

            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            w.harvestX = 10;
            w.harvestY = 10;
            w.harvestMine = true;
            w.harvestPhase = 1;
            w.harvestTimer = 1;
            w.inside = true;
            sim.units.push_back(w);

            // 1. Завершение цикла в шахте: рабочий выходит за кольцо радиуса 5.
            stepSim(sim, mineContent);
            const UnitState* afterMine = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == w.id) afterMine = &u;
            const int ax = afterMine ? afterMine->x / kCellUnits : 10;
            const int ay = afterMine ? afterMine->y / kCellUnits : 10;
            runner.check("шахта: рабочий вышел за кольцо препятствий (R > 5)",
                  afterMine && !afterMine->inside && sim.grid.free(ax, ay) &&
                      (std::abs(ax - 10) > 5 || std::abs(ay - 10) > 5));

            // 2. Отмена добычи (orderStop) внутри окружённой шахты.
            for (UnitState& u : sim.units)
                if (u.id == w.id) {
                    u.x = 10 * kCellUnits + kCellUnits / 2;
                    u.y = 10 * kCellUnits + kCellUnits / 2;
                    u.harvestX = 10;
                    u.harvestY = 10;
                    u.harvestMine = true;
                    u.harvestPhase = 1;
                    u.inside = true;
                }
            orderStop(sim, w.id);
            afterMine = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == w.id) afterMine = &u;
            const int sx = afterMine ? afterMine->x / kCellUnits : 10;
            const int sy = afterMine ? afterMine->y / kCellUnits : 10;
            runner.check("шахта: orderStop выводит рабочего за препятствия",
                  afterMine && !afterMine->inside && sim.grid.free(sx, sy));
        }
    }

    // 30.1. Выход из шахты не встаёт на клетку, занятую врагом.
    {
        Content mineContent = content;
        mineContent.map.width = 20;
        mineContent.map.height = 20;
        mineContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mineContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mineContent.map, 78, 3, 10, 10);

            SimState sim = initSim(mineContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 10;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 10;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);

            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            w.harvestX = 10;
            w.harvestY = 10;
            w.harvestMine = true;
            w.harvestPhase = 1;
            w.harvestTimer = 1;
            w.inside = true;
            sim.units.push_back(w);

            // Враги на всём ближайшем свободном кольце вокруг шахты.
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != 2) continue;
                    const int gx = 10 + dx;
                    const int gy = 10 + dy;
                    if (!sim.grid.free(gx, gy)) continue;
                    UnitState e;
                    e.id = sim.nextUnitId++;
                    e.type = 4;
                    e.owner = 1;
                    e.x = gx * kCellUnits + kCellUnits / 2;
                    e.y = gy * kCellUnits + kCellUnits / 2;
                    e.hp = 100;
                    e.alive = true;
                    sim.units.push_back(e);
                }
            }

            stepSim(sim, mineContent);

            const UnitState* afterMine = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == w.id) afterMine = &u;
            int wx = 10;
            int wy = 10;
            if (afterMine) {
                wx = afterMine->x / kCellUnits;
                wy = afterMine->y / kCellUnits;
            }
            bool onEnemy = false;
            for (const UnitState& e : sim.units) {
                if (!e.alive || e.inside || e.owner != 1) continue;
                if (e.x / kCellUnits == wx && e.y / kCellUnits == wy)
                    onEnemy = true;
            }
            runner.check("шахта: рабочий не выходит на клетку с врагом",
                         afterMine && !afterMine->inside && !onEnemy);
        }
    }

    // 31. Сглаживание маршрута, отказ ремонта и блокировка стройплощадки.
    {
        Content bContent = content;
        bContent.map.width = 20;
        bContent.map.height = 20;
        bContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(bContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        // 1. Сглаживание маршрута на открытом поле: из (2,2) в (12,6)
        // без препятствий должно остаться значительно меньше точек, чем 10.
        const std::vector<int> path = findPath(sim.grid, 2, 2, 12, 6);
        runner.check("путь: маршрут сглажен (меньше опорных точек)",
              !path.empty() && path.size() < 4);

        // 2. Ремонт: отказ на чужом здании, недострое и остановка при нехватке ресурсов.
        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 5 * kCellUnits + kCellUnits / 2;
        w.y = 5 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        BuildingState enemyBld;
        enemyBld.id = sim.nextBuildingId++;
        enemyBld.type = 0;
        enemyBld.owner = 1;
        enemyBld.cx = 8;
        enemyBld.cy = 5;
        enemyBld.size = 3;
        enemyBld.hp = 50;
        enemyBld.alive = true;
        sim.buildings.push_back(enemyBld);

        BuildingState unfinished;
        unfinished.id = sim.nextBuildingId++;
        unfinished.type = 0;
        unfinished.owner = 0;
        unfinished.cx = 8;
        unfinished.cy = 10;
        unfinished.size = 3;
        unfinished.hp = 50;
        unfinished.buildProgress = 40;
        unfinished.alive = true;
        sim.buildings.push_back(unfinished);

        BuildingState ownDamaged;
        ownDamaged.id = sim.nextBuildingId++;
        ownDamaged.type = 0;
        ownDamaged.owner = 0;
        ownDamaged.cx = 6;
        ownDamaged.cy = 5;
        ownDamaged.size = 3;
        ownDamaged.hp = 50;
        ownDamaged.alive = true;
        sim.buildings.push_back(ownDamaged);

        std::string why;
        runner.check("ремонт: чужое здание отклонено",
              !orderRepair(sim, bContent, w.id, enemyBld.id, &why));
        const bool resumed =
            orderRepair(sim, bContent, w.id, unfinished.id, &why);
        const UnitState* wResume = sim.findUnit(w.id);
        runner.check("стройка: недостроенное здание можно достроить",
              resumed && wResume && wResume->buildId == unfinished.id &&
                  wResume->buildTicksLeft == 40);
        orderStop(sim, w.id);

        // Даём ресурсов ровно на 2 тика ремонта (2 золота и 3 леса за тик = 4 и 6).
        const int moneyIdx = bContent.resources.moneyIndex;
        const int woodIdx = bContent.resources.woodIndex;
        const int curMoney = sim.pools[0].amount(0, moneyIdx);
        const int curWood = sim.pools[0].amount(0, woodIdx);
        if (curMoney > 0) {
            const std::pair<int, int> s[1] = {{moneyIdx, curMoney}};
            sim.pools[0].spend(0, s);
        }
        if (curWood > 0) {
            const std::pair<int, int> s[1] = {{woodIdx, curWood}};
            sim.pools[0].spend(0, s);
        }
        sim.pools[0].add(0, moneyIdx, 4);
        sim.pools[0].add(0, woodIdx, 6);

        runner.check("ремонт: приказ на своё здание принят",
              orderRepair(sim, bContent, w.id, ownDamaged.id, &why));
        for (int t = 0; t < 35; ++t) stepSim(sim, bContent);

        const UnitState* wAfter = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) wAfter = &u;
        const BuildingState* bAfter = nullptr;
        for (const BuildingState& b : sim.buildings)
            if (b.id == ownDamaged.id) bAfter = &b;

        runner.check("ремонт: восстановил 2 HP и остановился без ресурсов",
              bAfter && bAfter->hp == 52 && wAfter &&
                  wAfter->action == UnitAction::Idle &&
                  wAfter->repairBuildingId < 0);
    }

    // 32. Вместимость рудника: не более 2 крестьян внутри одновременно.
    {
        Content mineContent = content;
        mineContent.map.width = 20;
        mineContent.map.height = 20;
        mineContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mineContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mineContent.map, 78, 3, 10, 10);

            SimState sim = initSim(mineContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 10;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(10 + dy) * 20 +
                                     std::size_t(10 + dx)] = 1;

            // Ставим трёх рабочих прямо у входа в шахту (в пределах 2 клеток от центра).
            int ids[3] = {-1, -1, -1};
            for (int i = 0; i < 3; ++i) {
                UnitState w;
                w.id = sim.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.x = (8 + i) * kCellUnits + kCellUnits / 2;
                w.y = 8 * kCellUnits + kCellUnits / 2;
                w.hp = 50;
                w.alive = true;
                ids[i] = w.id;
                sim.units.push_back(w);
            }

            for (int id : ids) orderHarvestAt(sim, mineContent, id, 10, 10, true);
            for (int t = 0; t < 5; ++t) stepSim(sim, mineContent);

            int insideCount = 0;
            int waitingCount = 0;
            for (const UnitState& u : sim.units) {
                if (u.inside) ++insideCount;
                else if (u.harvestMine && u.harvestPhase == 0) ++waitingCount;
            }
            runner.check("шахта: внутри ровно 2 крестьянина, 3-й ждёт снаружи",
                  insideCount == 2 && waitingCount == 1);

            // Прокручиваем до выхода первых двух — 3-й должен зайти внутрь.
            for (int t = 0; t < mineContent.resources.mineTicks + 2; ++t)
                stepSim(sim, mineContent);

            bool thirdEntered = false;
            for (const UnitState& u : sim.units)
                if (u.id == ids[2] && u.inside) thirdEntered = true;
            runner.check("шахта: после выхода рабочего 3-й зашёл внутрь",
                  thirdEntered);

            // Групповой приказ на шахту издали: 3-й рабочий упирается в очередь
            // на подходе (в 3 клетках), ждёт выхода и затем заходит внутрь.
            for (int i = 0; i < 3; ++i) {
                orderStop(sim, ids[i]);
                if (UnitState* u = sim.findUnit(ids[i])) {
                    u->inside = false;
                    u->type = 0;
                    u->baseType = -1;
                    u->x = (4 + i) * kCellUnits + kCellUnits / 2;
                    u->y = 10 * kCellUnits + kCellUnits / 2;
                }
            }
            const std::vector<int> group3{ids[0], ids[1], ids[2]};
            orderGroupHarvest(sim, mineContent, group3, true);
            bool thirdEnteredFromAfar = false;
            for (int t = 0; t < mineContent.resources.mineTicks + 80; ++t) {
                stepSim(sim, mineContent);
                const UnitState* u3 = sim.findUnit(ids[2]);
                if (u3 && u3->inside) thirdEnteredFromAfar = true;
            }
            runner.check("шахта: 3-й рабочий из группы дождался очереди и зашёл",
                  thirdEnteredFromAfar);
        }
    }

    // 38. Плотно окружённый рудник: рабочий ждёт освобождения периметра и входит.
    {
        Content mContent = content;
        mContent.map.width = 20;
        mContent.map.height = 20;
        mContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mContent.map, 78, 3, 8, 10);

            SimState sim = initSim(mContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 8;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(10 + dy) * 20 +
                                     std::size_t(8 + dx)] = 1;

            // Плотно занимаем весь периметр r=2 вокруг шахты (8,10) солдатами.
            int blockerId = -1;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (std::abs(dx) != 2 && std::abs(dy) != 2) continue;
                    UnitState guard;
                    guard.id = sim.nextUnitId++;
                    guard.type = 4;
                    guard.owner = 0;
                    guard.x = (8 + dx) * kCellUnits + kCellUnits / 2;
                    guard.y = (10 + dy) * kCellUnits + kCellUnits / 2;
                    guard.hp = 70;
                    guard.alive = true;
                    if (dx == 2 && dy == 0) blockerId = guard.id;
                    sim.units.push_back(guard);
                }
            }

            // Отправляем рабочего на временно заблокированный рудник.
            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 13 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            const int wId = w.id;
            sim.units.push_back(w);

            orderHarvestAt(sim, mContent, wId, 8, 10, true);
            for (int t = 0; t < 30; ++t) stepSim(sim, mContent);

            // Освобождаем одну клетку периметра (10,10) — рабочий должен войти.
            if (UnitState* b = sim.findUnit(blockerId)) {
                b->x = 2 * kCellUnits + kCellUnits / 2;
                b->y = 2 * kCellUnits + kCellUnits / 2;
            }
            bool enteredAfterClear = false;
            for (int t = 0; t < 80; ++t) {
                stepSim(sim, mContent);
                const UnitState* lw = sim.findUnit(wId);
                if (lw && lw->inside) enteredAfterClear = true;
            }
            runner.check("рудник: после освобождения периметра рабочий зашёл в шахту",
                  enteredAfterClear);
        }
    }

    // 42. Выход рабочего из рудника со стороны входа (а не всегда сверху слева).
    {
        Content mContent = content;
        mContent.map.width = 20;
        mContent.map.height = 20;
        mContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mContent.map, 78, 3, 8, 8);
            SimState sim = initSim(mContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 8;
            mineBld.cy = 8;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(8 + dy) * 20 +
                                     std::size_t(8 + dx)] = 1;

            // Рабочий заходит снизу справа (10, 10) и должен выйти там же.
            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            const int wId = w.id;
            sim.units.push_back(w);

            orderHarvestAt(sim, mContent, wId, 8, 8, true);
            for (int t = 0; t < mContent.resources.mineTicks + 5; ++t)
                stepSim(sim, mContent);
            const UnitState* wAfter = sim.findUnit(wId);
            runner.check("рудник: рабочий вышел в точке входа (10,10)",
                  wAfter && !wAfter->inside &&
                      wAfter->x / kCellUnits == 10 &&
                      wAfter->y / kCellUnits == 10);
        }
    }

    // 43. Крестьянин с золотом: сохранение груза при orderMove, сдача и меню.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int moneyIdx = content.resources.moneyIndex;
        const int moneyBefore = sim.pools[side].amount(side, moneyIdx);

        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.baseType = u.type;
                u.type = 2;   // крестьянин с мешком золота
                u.carryKind = moneyIdx;
                u.carryAmount = 100;
                u.harvestMine = true;
                u.harvestPhase = 2;
                break;
            }
        }
        runner.check("груз: найден рабочий для проверки", workerId >= 0);
        if (workerId >= 0) {
            // Для шести слотов нужна лесопилка: страница «Постройки+» иначе скрыта.
            bool hasSawmill = false;
            for (const BuildingState& b : sim.buildings)
                if (b.alive && b.owner == side) {
                    const BuildingInfo* bi = content.rules.building(b.type);
                    if (bi && (bi->key == "sawmill" ||
                               bi->key == "sawmill_kungi"))
                        hasSawmill = true;
                }
            if (!hasSawmill) {
                for (const BuildingInfo& bi : content.rules.buildings)
                    if (bi.key == "sawmill") {
                        BuildingState saw;
                        saw.id = sim.nextBuildingId++;
                        saw.type = bi.id;
                        saw.owner = side;
                        saw.cx = 8;
                        saw.cy = 8;
                        saw.size = bi.size;
                        saw.hp = bi.health;
                        saw.buildProgress = 0;
                        saw.alive = true;
                        sim.buildings.push_back(saw);
                        break;
                    }
            }

            // Меню типа 2: 6 кнопок, включая Deliver (22) и DropCargo (23).
            const std::vector<CmdButton> btns =
                buildCommands(sim, content, {workerId}, -1, side);
            runner.check("меню крестьянина с золотом: 6 слотов, сдача, сброс и постройки",
                  btns.size() == 6 &&
                      btns[1].kind == CmdKind::Deliver && btns[1].enabled &&
                      btns[2].kind == CmdKind::DropCargo && btns[2].enabled &&
                      btns[3].kind == CmdKind::Page && btns[3].arg == 4 &&
                      btns[3].enabled);
            // Ремонт готового здания с золотом в руках запрещён.
            for (const BuildingState& b : sim.buildings) {
                if (b.alive && b.owner == side && b.type >= 0 &&
                    b.buildProgress == 0) {
                    std::string why;
                    runner.check("груз: ремонт с золотом в руках запрещён",
                          !orderRepair(sim, content, workerId, b.id, &why));
                    break;
                }
            }

            // Приказ идти не уничтожает золото в руках.
            orderMove(sim, workerId, 25, 25);
            const UnitState* w = sim.findUnit(workerId);
            runner.check("груз: при orderMove золото в руках сохранено",
                  w && w->type == 2 && w->carryAmount == 100 &&
                      w->harvestX < 0);

            // Отправка на склад с помощью orderDeliverCargo начисляет золото.
            runner.check("груз: orderDeliverCargo принят",
                  orderDeliverCargo(sim, content, workerId));
            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, content);
                if (sim.pools[side].amount(side, moneyIdx) > moneyBefore) break;
            }
            w = sim.findUnit(workerId);
            runner.check("груз: золото сдано на склад, вид вернулся в обычного рабочего",
                  sim.pools[side].amount(side, moneyIdx) == moneyBefore + 100 &&
                      w && w->type == 0 && w->carryAmount == 0);
        }
    }

    // 44. Совместная стройка и дубликаты при подходе издали.
    {
        Content coopContent = content;
        coopContent.map.width = 24;
        coopContent.map.height = 24;
        coopContent.map.tiles.assign(24 * 24, 1);

        int fortId = -1;
        int fortTile = -1;
        for (const BuildingInfo& bi : coopContent.rules.buildings) {
            if (bi.key == "fort") {
                fortId = bi.id;
                fortTile = bi.tile;
                break;
            }
        }

        if (fortId >= 0) {
            // Дорога рядом с площадкой (12, 12) для 3x3 здания.
            coopContent.map.tiles[12 * 24 + 14] = 7;

            SimState sim = initSim(coopContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.pools[0].add(0, coopContent.resources.moneyIndex, 10000);
            sim.pools[0].add(0, coopContent.resources.woodIndex, 10000);

            // Сценарий А: w1 начинает стройку, w2 подключается через orderRepair.
            UnitState w1;
            w1.id = sim.nextUnitId++;
            w1.type = 0;
            w1.owner = 0;
            w1.x = 10 * kCellUnits + kCellUnits / 2;
            w1.y = 12 * kCellUnits + kCellUnits / 2;
            w1.hp = 50;
            w1.alive = true;
            sim.units.push_back(w1);

            UnitState w2 = w1;
            w2.id = sim.nextUnitId++;
            w2.x = 9 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(w2);

            const bool started =
                orderBuild(sim, coopContent, w1.id, fortId, 12, 12);
            for (int t = 0; t < 20; ++t) {
                stepSim(sim, coopContent);
                br::applyNewBuildings(sim, coopContent);
            }

            const int bldId =
                sim.buildings.empty() ? -1 : sim.buildings.back().id;
            const bool joined =
                bldId >= 0 && orderRepair(sim, coopContent, w2.id, bldId);

            for (int t = 0; t < 2000; ++t) {
                stepSim(sim, coopContent);
                br::applyNewBuildings(sim, coopContent);
            }

            const BuildingState* bAfter = sim.findBuilding(bldId);
            const UnitState* u1 = sim.findUnit(w1.id);
            const UnitState* u2 = sim.findUnit(w2.id);
            const int centerTile = coopContent.map.tile(12, 12);

            runner.check("совместная стройка: оба рабочих приняли приказ",
                  started && joined);
            runner.check("совместная стройка: тайлы замка не откатились в стройплощадку",
                  bAfter && bAfter->buildProgress == 0 &&
                      centerTile == (fortTile) &&
                      u1 && u1->buildId < 0 && u1->action == UnitAction::Idle &&
                      u2 && u2->buildId < 0 && u2->action == UnitAction::Idle);

            // Сценарий Б: wFar идёт строить издали (buildId == -1), а в клетке
            // уже есть строящееся здание — дубликат BuildingState не создаётся.
            coopContent.map.tiles[5 * 24 + 7] = 7;
            UnitState wNear = w1;
            wNear.id = sim.nextUnitId++;
            wNear.x = 3 * kCellUnits + kCellUnits / 2;
            wNear.y = 5 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(wNear);

            UnitState wFar = w1;
            wFar.id = sim.nextUnitId++;
            wFar.x = 18 * kCellUnits + kCellUnits / 2;
            wFar.y = 18 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(wFar);

            const std::size_t bldCountBefore = sim.buildings.size();
            orderBuild(sim, coopContent, wFar.id, fortId, 5, 5);
            orderBuild(sim, coopContent, wNear.id, fortId, 5, 5);
            for (int t = 0; t < 2500; ++t) {
                stepSim(sim, coopContent);
                br::applyNewBuildings(sim, coopContent);
            }
            const UnitState* uFar = sim.findUnit(wFar.id);
            const int centerTileB = coopContent.map.tile(5, 5);
            runner.check("совместная стройка издали: дубликат здания не создан",
                  sim.buildings.size() == bldCountBefore + 1 &&
                      centerTileB == (fortTile) &&
                      uFar && uFar->buildId < 0 &&
                      uFar->action == UnitAction::Idle);
        }
    }

    // 45. Отмена стройки: 100% на досках, 80% на каркасе, рабочий свободен.
    {
        SimState sim = initSim(content, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        int fortId = -1;
        const BuildingInfo* fort = nullptr;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "fort") {
                fortId = bi.id;
                fort = &bi;
                break;
            }
        if (fortId >= 0 && fort) {
            const int side = 0;
            const int total =
                (fort->buildTicks > 0 ? fort->buildTicks : 100) *
                kBuildTimeScale;

            BuildingState boards;
            boards.id = sim.nextBuildingId++;
            boards.type = fortId;
            boards.owner = side;
            boards.cx = 12;
            boards.cy = 12;
            boards.size = 3;
            boards.hp = fort->health;
            boards.buildProgress = total;
            boards.alive = true;
            sim.buildings.push_back(boards);

            UnitState worker;
            worker.id = sim.nextUnitId++;
            worker.type = 0;
            worker.owner = side;
            worker.alive = true;
            worker.buildId = boards.id;
            worker.buildType = fortId;
            worker.buildTicksLeft = total;
            sim.units.push_back(worker);

            const int moneyBefore = sim.pools[side].amount(
                side, content.resources.moneyIndex);
            const int woodBefore = sim.pools[side].amount(
                side, content.resources.woodIndex);
            runner.check("отмена стройки: доски — принято",
                  cancelBuildingConstruction(sim, content, boards.id));
            const UnitState* released = sim.findUnit(worker.id);
            const bool markedCanceled =
                !sim.razedBuildings.empty() &&
                sim.razedBuildings.back().canceled;
            runner.check("отмена стройки: доски — возврат 100% и рабочий свободен",
                  sim.pools[side].amount(side, content.resources.moneyIndex) ==
                          moneyBefore + fort->costMoney &&
                      sim.pools[side].amount(side, content.resources.woodIndex) ==
                          woodBefore + fort->costWood &&
                      released && released->buildId < 0 &&
                      released->action == UnitAction::Idle &&
                      markedCanceled);

            BuildingState frame;
            frame.id = sim.nextBuildingId++;
            frame.type = fortId;
            frame.owner = side;
            frame.cx = 5;
            frame.cy = 5;
            frame.size = 3;
            frame.hp = fort->health;
            frame.buildProgress = total / 4;
            frame.alive = true;
            sim.buildings.push_back(frame);

            const int moneyBefore80 = sim.pools[side].amount(
                side, content.resources.moneyIndex);
            const int woodBefore80 = sim.pools[side].amount(
                side, content.resources.woodIndex);
            runner.check("отмена стройки: каркас — принято",
                  cancelBuildingConstruction(sim, content, frame.id));
            runner.check("отмена стройки: каркас — возврат 80%",
                  sim.pools[side].amount(side, content.resources.moneyIndex) ==
                          moneyBefore80 + (fort->costMoney * 80) / 100 &&
                      sim.pools[side].amount(side, content.resources.woodIndex) ==
                          woodBefore80 + (fort->costWood * 80) / 100);
        }
    }

    // 46. Достраивание недостроенного здания рабочим с грузом через orderRepair:
    // груз откладывается на стройке, здание достраивается, груз сдаётся на склад.
    {
        Content resumeContent = content;
        resumeContent.map.width = 20;
        resumeContent.map.height = 20;
        resumeContent.map.tiles.assign(20 * 20, 1);

        int hutId = -1;
        const BuildingInfo* hut = nullptr;
        for (const BuildingInfo& bi : resumeContent.rules.buildings) {
            if (bi.key == "hut") {
                hutId = bi.id;
                hut = &bi;
                break;
            }
        }
        if (hutId >= 0 && hut) {
            SimState sim = initSim(resumeContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            const int side = 0;
            const int moneyIdx = resumeContent.resources.moneyIndex;
            const int moneyBefore = sim.pools[side].amount(side, moneyIdx);

            // Склад для приёма золота после завершения достройки.
            BuildingState mainBld;
            mainBld.id = sim.nextBuildingId++;
            mainBld.type = 0;
            mainBld.owner = side;
            mainBld.cx = 4;
            mainBld.cy = 10;
            mainBld.size = 3;
            mainBld.hp = 200;
            mainBld.buildProgress = 0;
            mainBld.alive = true;
            sim.buildings.push_back(mainBld);

            // Недостроенная изба в (12, 10).
            BuildingState site;
            site.id = sim.nextBuildingId++;
            site.type = hutId;
            site.owner = side;
            site.cx = 12;
            site.cy = 10;
            site.size = 2;
            site.hp = hut->health;
            site.buildProgress = 30;
            site.alive = true;
            sim.buildings.push_back(site);

            // Крестьянин с мешком золота (тип 2).
            UnitState w;
            w.id = sim.nextUnitId++;
            w.baseType = 0;
            w.type = 2;
            w.owner = side;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            w.carryKind = moneyIdx;
            w.carryAmount = 100;
            w.harvestMine = true;
            w.harvestPhase = 2;
            sim.units.push_back(w);

            std::string why;
            const bool ok =
                orderRepair(sim, resumeContent, w.id, site.id, &why);
            runner.check("достройка с грузом: orderRepair принят", ok);

            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, resumeContent);
                br::applyNewBuildings(sim, resumeContent);
                if (sim.pools[side].amount(side, moneyIdx) > moneyBefore) break;
            }

            const BuildingState* siteAfter = sim.findBuilding(site.id);
            const UnitState* wAfter = sim.findUnit(w.id);
            runner.check("достройка с грузом: здание достроено и золото сдано",
                  siteAfter && siteAfter->buildProgress == 0 &&
                      sim.pools[side].amount(side, moneyIdx) ==
                          moneyBefore + 100 &&
                      wAfter && wAfter->type == 0 &&
                      wAfter->carryAmount == 0);
        }
    }

    // 52. Клик по ресурсу рабочим с грузом сохраняет груз.
    {
        SimState sim = initSim(content, simSeed);
        const int moneyIdx = content.resources.moneyIndex;
        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != 0) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.baseType = u.type;
                u.type = 2;
                u.carryKind = moneyIdx;
                u.carryAmount = 100;
                u.harvestMine = true;
                u.harvestPhase = 2;
                break;
            }
        }
        if (workerId >= 0 &&
            orderHarvest(sim, content, workerId, false)) {
            const UnitState* wu = sim.findUnit(workerId);
            const bool keptCargo = wu && wu->carryAmount == 100 &&
                                   wu->harvestPhase == 2 &&
                                   !wu->harvestMine;
            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, content);
                if (sim.pools[0].amount(0, moneyIdx) > moneyBefore) break;
            }
            runner.check("добыча: клик по лесу с золотом сначала сдаёт груз",
                  keptCargo &&
                      sim.pools[0].amount(0, moneyIdx) ==
                          moneyBefore + 100);
        }
    }

    // 61. Совместная стройка: 1-й бесплатный, помощники платные с убывающей
    // скоростью; бесплатная роль переходит при отводе основного.
    {
        Content hContent = content;
        hContent.map.width = 24;
        hContent.map.height = 24;
        hContent.map.tiles.assign(24 * 24, 1);
        hContent.map.units.clear();
        hContent.buildings.clear();

        int hutId = -1;
        for (const BuildingInfo& bi : hContent.rules.buildings)
            if (bi.key == "hut") {
                hutId = bi.id;
                break;
            }

        if (hutId >= 0) {
            hContent.map.tiles[12 * 24 + 13] = 7;

            SimState sim = initSim(hContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            const int moneyIdx = hContent.resources.moneyIndex;
            const int woodIdx = hContent.resources.woodIndex;
            sim.pools[0].add(0, moneyIdx, 20000);
            sim.pools[0].add(0, woodIdx, 20000);

            std::vector<int> wIds;
            const int offsets[6][2] = {
                {9, 12}, {10, 10}, {11, 10},
                {12, 10}, {13, 10}, {13, 11}};
            for (int i = 0; i < 6; ++i) {
                UnitState w;
                w.id = sim.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.x = offsets[i][0] * kCellUnits + kCellUnits / 2;
                w.y = offsets[i][1] * kCellUnits + kCellUnits / 2;
                w.hp = 50;
                w.alive = true;
                wIds.push_back(w.id);
                sim.units.push_back(w);
            }

            bool allOrdered = true;
            for (int id : wIds)
                allOrdered = allOrdered &&
                             orderBuild(sim, hContent, id, hutId, 12, 12);
            runner.check("стройка 6 рабочих: все приказы приняты", allOrdered);

            bool allMoving = true;
            for (int id : wIds) {
                const UnitState* u = sim.findUnit(id);
                if (!u || u->path.empty()) allMoving = false;
            }
            runner.check("стройка 6 рабочих: все сразу пошли к площадке",
                  allMoving);

            bool allSixEngaged = false;
            for (int t = 0; t < 400; ++t) {
                stepSim(sim, hContent);
                br::applyNewBuildings(sim, hContent);
                const UnitState* lead = sim.findUnit(wIds[0]);
                if (!lead || lead->buildId < 0) continue;
                int activeHelpers = 0;
                for (int i = 1; i < 6; ++i) {
                    const UnitState* h = sim.findUnit(wIds[i]);
                    if (h && h->repairBuildingId == lead->buildId &&
                        h->action == UnitAction::Repair) {
                        ++activeHelpers;
                    }
                }
                if (activeHelpers == 5) {
                    allSixEngaged = true;
                    break;
                }
            }
            runner.check("стройка 6 рабочих: 1-й строит, 5 помогают",
                  allSixEngaged);

            if (allSixEngaged && !sim.buildings.empty()) {
                while ((sim.tick % 10) != 1) stepSim(sim, hContent);
                sim.buildHelperFrac.clear();
                const int mBefore = sim.pools[0].amount(0, moneyIdx);
                const int wBefore = sim.pools[0].amount(0, woodIdx);
                const int pBefore = sim.buildings.back().buildProgress;
                for (int t = 0; t < 10; ++t) stepSim(sim, hContent);
                const int mSpent =
                    mBefore - sim.pools[0].amount(0, moneyIdx);
                const int wSpent =
                    wBefore - sim.pools[0].amount(0, woodIdx);
                const int pDelta =
                    pBefore - sim.buildings.back().buildProgress;
                runner.check("стройка 6 рабочих: 5 помощников платят 10/15",
                      mSpent == 10 && wSpent == 15);
                runner.check("стройка 6 рабочих: ускорение +11 за 10 тиков",
                      pDelta == 11);
            }

            orderMove(sim, wIds[0], 4, 4);
            const UnitState* u2 = sim.findUnit(wIds[1]);
            const UnitState* u3 = sim.findUnit(wIds[2]);
            runner.check("стройка 6 рабочих: роль перешла ко 2-му",
                  u2 && u2->buildId >= 0 && u2->repairBuildingId < 0 &&
                      u3 && u3->repairBuildingId >= 0);

            while ((sim.tick % 10) != 1) stepSim(sim, hContent);
            const int mBefore4 = sim.pools[0].amount(0, moneyIdx);
            const int wBefore4 = sim.pools[0].amount(0, woodIdx);
            for (int t = 0; t < 10; ++t) stepSim(sim, hContent);
            runner.check("стройка 6 рабочих: платят только 4 помощника 8/12",
                  (mBefore4 - sim.pools[0].amount(0, moneyIdx)) == 8 &&
                      (wBefore4 - sim.pools[0].amount(0, woodIdx)) == 12);

            for (int i = 2; i < 6; ++i)
                orderMove(sim, wIds[i], 4, 4 + i);
            const int mSolo = sim.pools[0].amount(0, moneyIdx);
            const int wSolo = sim.pools[0].amount(0, woodIdx);
            for (int t = 0; t < 2000; ++t) {
                stepSim(sim, hContent);
                br::applyNewBuildings(sim, hContent);
                if (!sim.buildings.empty() &&
                    sim.buildings.back().buildProgress == 0)
                    break;
            }
            runner.check("стройка 6 рабочих: последний достроил бесплатно",
                  !sim.buildings.empty() &&
                      sim.buildings.back().buildProgress == 0 &&
                      sim.pools[0].amount(0, moneyIdx) == mSolo &&
                      sim.pools[0].amount(0, woodIdx) == wSolo);
        }
    }

    // 62. Блокировка продвинутых построек до изучения development.
    {
        Content devContent = content;
        devContent.limits.valid = true;
        devContent.limits.sides[0].maxB1 = 2;
        devContent.limits.sides[0].maxB2 = 4;
        devContent.map.width = 16;
        devContent.map.height = 16;
        devContent.map.tiles.assign(16 * 16, 1);
        devContent.map.tiles[8 * 16 + 10] = 7;

        SimState sim = initSim(devContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.research[0].development = 0;
        sim.pools[0].add(0, devContent.resources.moneyIndex, 10000);
        sim.pools[0].add(0, devContent.resources.woodIndex, 10000);

        int sawId = -1;
        int stableId = -1;
        for (const BuildingInfo& bi : devContent.rules.buildings) {
            if (bi.key == "sawmill") sawId = bi.id;
            if (bi.key == "stable") stableId = bi.id;
        }
        if (sawId >= 0 && stableId >= 0) {
            BuildingState saw;
            saw.id = sim.nextBuildingId++;
            saw.type = sawId;
            saw.owner = 0;
            saw.cx = 4;
            saw.cy = 4;
            saw.size = 3;
            saw.hp = 200;
            saw.buildProgress = 0;
            saw.alive = true;
            sim.buildings.push_back(saw);

            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 6 * kCellUnits + kCellUnits / 2;
            w.y = 8 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            sim.units.push_back(w);

            UiContext ctx;
            ctx.cmdPage = 5;
            auto findStableBtn = [&]() -> CmdButton {
                for (const CmdButton& btn : buildCommands(
                         sim, devContent, {w.id}, -1, 0, nullptr, ctx))
                    if (btn.kind == CmdKind::Build &&
                        btn.arg == stableId)
                        return btn;
                return CmdButton{};
            };

            const CmdButton locked = findStableBtn();
            std::string why;
            const bool blockedBuild =
                !orderBuild(sim, devContent, w.id, stableId, 8, 8, &why);
            runner.check("развитие 0: кнопка конюшни в HUD заблокирована",
                  locked.kind == CmdKind::Build && !locked.enabled &&
                      locked.disabledReason.find("не изучено") !=
                          std::string::npos &&
                      blockedBuild);

            sim.research[0].development = 2;
            const CmdButton unlocked = findStableBtn();
            runner.check("развитие 2: кнопка конюшни в HUD разблокирована",
                  unlocked.kind == CmdKind::Build && unlocked.enabled);
        }
    }

    // 63. Групповая вырубка сохраняет груз, а недостроенные здания не принимают ресурсы.
    {
        Content ecContent = content;
        ecContent.map.width = 16;
        ecContent.map.height = 16;
        ecContent.map.tiles.assign(16 * 16, 1);
        ecContent.map.tiles[4 * 16 + 10] = 61;
        ecContent.map.tiles[4 * 16 + 11] = 63;

        SimState sim = initSim(ecContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        const int side = 0;
        const int woodIdx = ecContent.resources.woodIndex;
        const int woodBefore = sim.pools[side].amount(side, woodIdx);

        // Только недостроенное главное здание — принимать груз не должно.
        BuildingState unfinishedMain;
        unfinishedMain.id = sim.nextBuildingId++;
        unfinishedMain.type = 0;
        unfinishedMain.owner = side;
        unfinishedMain.cx = 3;
        unfinishedMain.cy = 4;
        unfinishedMain.size = 3;
        unfinishedMain.hp = 100;
        unfinishedMain.buildProgress = 120;
        unfinishedMain.alive = true;
        sim.buildings.push_back(unfinishedMain);

        UnitState uEmpty;
        uEmpty.id = sim.nextUnitId++;
        uEmpty.type = 0;
        uEmpty.owner = side;
        uEmpty.x = 7 * kCellUnits + kCellUnits / 2;
        uEmpty.y = 4 * kCellUnits + kCellUnits / 2;
        uEmpty.hp = 50;
        uEmpty.alive = true;
        sim.units.push_back(uEmpty);

        UnitState uLoaded;
        uLoaded.id = sim.nextUnitId++;
        uLoaded.baseType = 0;
        uLoaded.type = 1;
        uLoaded.owner = side;
        uLoaded.x = 7 * kCellUnits + kCellUnits / 2;
        uLoaded.y = 5 * kCellUnits + kCellUnits / 2;
        uLoaded.hp = 50;
        uLoaded.carryKind = woodIdx;
        uLoaded.carryAmount = 25;
        uLoaded.alive = true;
        sim.units.push_back(uLoaded);

        const std::vector<int> grp{uEmpty.id, uLoaded.id};
        const int started =
            orderGroupHarvestAt(sim, ecContent, grp, 10, 4);
        const UnitState* loadedAfter = sim.findUnit(uLoaded.id);
        runner.check("добыча: orderGroupHarvestAt сохраняет груз и ставит сдачу",
              started == 2 && loadedAfter &&
                  loadedAfter->carryAmount == 25 &&
                  loadedAfter->carryKind == woodIdx &&
                  loadedAfter->harvestPhase == 2 &&
                  loadedAfter->harvestX >= 0 &&
                  loadedAfter->action == UnitAction::Idle);

        // Достраиваем здание: рабочий с грузом сдаёт дерево и возвращается в лес.
        sim.buildings[0].buildProgress = 0;
        for (int t = 0; t < 400; ++t) {
            stepSim(sim, ecContent);
            if (sim.pools[side].amount(side, woodIdx) > woodBefore) break;
        }
        loadedAfter = sim.findUnit(uLoaded.id);
        runner.check("добыча: после завершения стройки груз сдан и рабочий идёт в лес",
              sim.pools[side].amount(side, woodIdx) == woodBefore + 25 &&
                  loadedAfter && loadedAfter->carryAmount == 0 &&
                  loadedAfter->harvestPhase == 0 &&
                  loadedAfter->harvestX >= 0);
    }

    // 64. Сохранение waypoints при отказе orderMove в заблокированную зону.
    {
        SimState s = initSim(content, simSeed);
        int workerId = -1;
        for (UnitState& u : s.units) {
            if (u.alive && u.owner == 0 && u.type == 0) {
                workerId = u.id;
                u.x = 4 * kCellUnits + kCellUnits / 2;
                u.y = 4 * kCellUnits + kCellUnits / 2;
                u.waypoints = {{5, 4}, {6, 4}};
                break;
            }
        }
        if (workerId >= 0) {
            for (int dy = -7; dy <= 7; ++dy)
                for (int dx = -7; dx <= 7; ++dx) {
                    const int bx = 20 + dx;
                    const int by = 20 + dy;
                    if (bx >= 0 && by >= 0 && bx < s.grid.width &&
                        by < s.grid.height)
                        s.grid.blocked[std::size_t(by) *
                                           std::size_t(s.grid.width) +
                                       std::size_t(bx)] = 1;
                }
            const bool accepted = orderMove(s, workerId, 20, 20);
            const UnitState* u = s.findUnit(workerId);
            runner.check("отказ orderMove в заблокированную зону", !accepted);
            runner.check("очередь waypoints сохранена при отказе",
                         u && u->waypoints.size() == 2 &&
                             u->waypoints[0] == std::make_pair(5, 4));
        }
    }

    // 64a. Множитель добычи ИИ: 100% — без бонуса, 150% — +50%,
    // запас шахты при этом не ускоряется (бонус начисляется при сдаче).
    {
        auto deposited = [&](int percent, int amount) -> int {
            Content tc = content;
            tc.map.width = 24;
            tc.map.height = 24;
            tc.map.tiles.assign(24 * 24, 1);
            SimState s = initSim(tc, simSeed);
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.units.clear();
            s.buildings.clear();
            const BuildingInfo* mainInfo =
                tc.rules.buildingByKey("main_kungi");
            if (!mainInfo) return -1;
            const int bId =
                debugBuildBuilding(s, tc, 1, mainInfo->id, 10, 10);
            if (bId < 0) return -1;

            const int moneyIdx = tc.resources.moneyIndex;
            if (moneyIdx < 0) return -1;
            const int before = s.pools[1].amount(1, moneyIdx);
            s.ai[1].harvestPercent = percent;

            UnitState w;
            w.id = s.nextUnitId++;
            w.type = 9;
            w.owner = 1;
            w.hp = 50;
            w.alive = true;
            w.action = UnitAction::Idle;
            w.x = 15 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.harvestMine = true;
            w.harvestPhase = 2;
            w.carryKind = moneyIdx;
            w.carryAmount = amount;
            w.harvestX = -1;
            w.harvestY = -1;
            w.aiRole = AiRole::Miner;
            s.units.push_back(w);
            s.rebuildOccupancy();

            for (int t = 0; t < 400; ++t) {
                stepSim(s, tc);
                if (s.pools[1].amount(1, moneyIdx) > before) break;
            }
            return s.pools[1].amount(1, moneyIdx) - before;
        };

        runner.check("ИИ: добыча 100% зачисляет 100",
                     deposited(100, 100) == 100);
        runner.check("ИИ: добыча 150% зачисляет 150",
                     deposited(150, 100) == 150);
        runner.check("ИИ: 150% и 25 единиц — округление до 38",
                     deposited(150, 25) == 38);
    }

    // 64b. Ремонт ИИ платный: без ресурсов HP не растёт, с ресурсами — растёт.
    {
        Content tc = content;
        tc.map.width = 24;
        tc.map.height = 24;
        tc.map.tiles.assign(24 * 24, 1);
        SimState s = initSim(tc, simSeed);
        s.aiEnabled = 0;
        s.playerSide = 0;
        s.units.clear();
        s.buildings.clear();
        const BuildingInfo* mainInfo = tc.rules.buildingByKey("main_kungi");
        const int moneyIdx = tc.resources.moneyIndex;
        const int woodIdx = tc.resources.woodIndex;
        if (mainInfo && moneyIdx >= 0 && woodIdx >= 0) {
            const int bId =
                debugBuildBuilding(s, tc, 1, mainInfo->id, 10, 10);
            BuildingState* bld = s.findBuilding(bId);
            if (bld) bld->hp = std::max(1, mainInfo->health - 20);
            const int hpStart = bld ? bld->hp : 0;

            // Обнуляем ресурсы ИИ, чтобы ремонт не мог оплатиться.
            for (int kind : {moneyIdx, woodIdx}) {
                const int have = s.pools[1].amount(1, kind);
                if (have > 0) s.pools[1].add(1, kind, -have);
            }

            UnitState w;
            w.id = s.nextUnitId++;
            w.type = 9;
            w.owner = 1;
            w.hp = 50;
            w.alive = true;
            w.action = UnitAction::Idle;
            w.x = 15 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            s.units.push_back(w);
            s.rebuildOccupancy();
            orderRepair(s, tc, w.id, bId);
            for (int t = 0; t < 120; ++t) stepSim(s, tc);
            const UnitState* afterNoMoney = s.findUnit(w.id);
            const BuildingState* bNoMoney = s.findBuilding(bId);
            runner.check("ремонт ИИ без ресурсов не тратит HP вверх",
                         afterNoMoney && bNoMoney &&
                             bNoMoney->hp == hpStart);

            s.pools[1].add(1, moneyIdx, 2000);
            s.pools[1].add(1, woodIdx, 2000);
            orderRepair(s, tc, w.id, bId);
            for (int t = 0; t < 200; ++t) stepSim(s, tc);
            const BuildingState* bPaid = s.findBuilding(bId);
            runner.check("ремонт ИИ с ресурсами поднимает HP",
                         bPaid && bPaid->hp > hpStart);
        }
    }

    // 64c. Автопочинка и автодобыча леса простаивающего крестьянина.
    {
        Content tc = content;
        tc.map.width = 24;
        tc.map.height = 24;
        tc.map.tiles.assign(24 * 24, 1);
        SimState s = initSim(tc, simSeed);
        s.aiEnabled = 0;
        s.playerSide = 0;
        s.units.clear();
        s.buildings.clear();
        const int moneyIdx = tc.resources.moneyIndex;
        const int woodIdx = tc.resources.woodIndex;
        const BuildingInfo* hut = tc.rules.buildingByKey("hut");
        if (hut && moneyIdx >= 0 && woodIdx >= 0) {
            const int bId = debugBuildBuilding(s, tc, 0, hut->id, 12, 12);
            BuildingState* b = s.findBuilding(bId);
            if (b) b->hp = std::max(1, hut->health - 20);
            UnitState w;
            w.id = s.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.hp = 50;
            w.alive = true;
            w.action = UnitAction::Idle;
            w.x = 15 * kCellUnits + kCellUnits / 2;
            w.y = 12 * kCellUnits + kCellUnits / 2;
            s.units.push_back(w);
            s.rebuildOccupancy();
            const int workerId = w.id;
            s.tick = (8 - (workerId & 7)) & 7;

            s.peasantAutoRepair = true;
            s.peasantRepairRadius = 10;
            // Без резерва автопочинка не должна тратить ресурсы.
            for (int kind : {moneyIdx, woodIdx}) {
                const int have = s.pools[0].amount(0, kind);
                if (have > 0) s.pools[0].add(0, kind, -have);
            }
            s.pools[0].add(0, moneyIdx, 100);
            s.pools[0].add(0, woodIdx, 50);
            updatePlayerWorkerAuto(s, tc, nullptr);
            const UnitState* noRes = s.findUnit(workerId);
            runner.check("автопочинка: без резерва ресурсов не чинит",
                         noRes && noRes->repairBuildingId < 0);

            s.pools[0].add(0, moneyIdx, 200);
            s.pools[0].add(0, woodIdx, 200);
            if (UnitState* uw = s.findUnit(workerId)) uw->timer = 0;
            updatePlayerWorkerAuto(s, tc, nullptr);
            const UnitState* repaired = s.findUnit(workerId);
            runner.check("автопочинка: чинит здание в радиусе",
                         repaired && repaired->repairBuildingId == bId);

            // Лес: отдельная карта без повреждённых зданий.
            Content forest = content;
            forest.map.width = 24;
            forest.map.height = 24;
            forest.map.tiles.assign(24 * 24, 1);
            forest.map.tiles[8 * 24 + 4] = 62;
            SimState fs = initSim(forest, simSeed);
            fs.aiEnabled = 0;
            fs.playerSide = 0;
            fs.units.clear();
            fs.buildings.clear();
            fs.peasantAutoWood = true;
            fs.peasantWoodRadius = 10;
            UnitState fw;
            fw.id = fs.nextUnitId++;
            fw.type = 0;
            fw.owner = 0;
            fw.hp = 50;
            fw.alive = true;
            fw.action = UnitAction::Idle;
            fw.x = 10 * kCellUnits + kCellUnits / 2;
            fw.y = 8 * kCellUnits + kCellUnits / 2;
            fs.units.push_back(fw);
            fs.rebuildOccupancy();
            fs.tick = (8 - (fw.id & 7)) & 7;
            updatePlayerWorkerAuto(fs, forest, nullptr);
            const UnitState* chopping = fs.findUnit(fw.id);
            runner.check("автодобыча: идёт к лесу в радиусе",
                         chopping && chopping->harvestX >= 0);
        }
    }

    // 65. Сериализация дробного прогресса помощников стройки.
    {
        SimState s = initSim(content, simSeed);
        s.buildHelperFrac.clear();
        s.buildHelperFrac.emplace_back(42, 750);
        const std::string tmpSave =
            testTempPath("test_build_helper_frac_tmp.json");
        TempPathGuard guard(tmpSave, false);
        auto saveR = data::saveGame(s, content, tmpSave);
        runner.check("сохранение buildHelperFrac без ошибок",
                     saveR.has_value());
        if (saveR) {
            SimState loaded;
            Content loadedContent = content;
            auto loadR = data::loadGame(loaded, loadedContent, tmpSave);
            runner.check("загрузка buildHelperFrac без ошибок",
                         loadR.has_value());
            bool found = false;
            for (const auto& kv : loaded.buildHelperFrac) {
                if (kv.first == 42 && kv.second == 750) found = true;
            }
            runner.check("buildHelperFrac восстановлен точно (42 -> 750)",
                         found);
        }
    }

}

}  // namespace br
