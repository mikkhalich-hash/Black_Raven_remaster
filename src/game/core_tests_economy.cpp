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
        for (int y = 1; y < localContent.map.height - 1 && fy < 0; ++y)
            for (int x = 1; x < localContent.map.width - 1; ++x) {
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

    // 14а. Рабочий закончил рубку, когда склада нет: остаётся с грузом в
    // ожидании (не в Harvest — иначе спрайт «марширует»), а после постройки
    // лесопилки сдаёт груз. Проверяем крестьянина и ИИ-пеона.
    {
        for (int side = 0; side < 2; ++side) {
            Content flat = content;
            flat.map.width = 16;
            flat.map.height = 16;
            flat.map.tiles.assign(16 * 16, 1);
            flat.map.tiles[5 * 16 + 7] = 62;   // дерево в (7,5)
            flat.map.units.clear();
            flat.map.triggers.clear();
            flat.map.zones.clear();
            flat.buildings.clear();

            SimState sim = initSim(
                flat, simSeed + 0x14A0u + std::uint32_t(side));
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 0;
            sim.playerSide = 0;

            UnitState worker;
            worker.id = sim.nextUnitId++;
            worker.type = (side == 0) ? 0 : 9;
            worker.owner = side;
            worker.x = 6 * kCellUnits + kCellUnits / 2;
            worker.y = 5 * kCellUnits + kCellUnits / 2;
            worker.hp = 50;
            worker.alive = true;
            sim.units.push_back(worker);
            sim.rebuildOccupancy();

            const int workerId = worker.id;
            const int woodIdx = flat.resources.woodIndex;
            const int woodBefore = sim.pools[side].amount(side, woodIdx);
            const bool ordered =
                orderHarvestAt(sim, flat, workerId, 7, 5, false);
            for (int t = 0; t < 600; ++t) {
                stepSim(sim, flat);
                applyFelledTrees(sim, flat);
                const UnitState* cur = sim.findUnit(workerId);
                if (cur && cur->carryAmount > 0) break;
            }
            const UnitState* cur = sim.findUnit(workerId);
            const std::string who = (side == 0) ? "крестьянин" : "пеон";
            runner.check(
                "добыча: без склада " + who +
                    " закончил рубку и ждёт с грузом",
                ordered && cur &&
                    cur->carryAmount == flat.resources.woodPerTrip &&
                    cur->harvestPhase == 2 &&
                    cur->action == UnitAction::Idle &&
                    !cur->movedThisTick && cur->harvestX == 7 &&
                    cur->harvestY == 5);

            const int px = cur ? cur->x : 0;
            const int py = cur ? cur->y : 0;
            bool stayed = true;
            for (int t = 0; t < 60; ++t) {
                stepSim(sim, flat);
                applyFelledTrees(sim, flat);
                const UnitState* now = sim.findUnit(workerId);
                if (!now || now->action != UnitAction::Idle ||
                    now->harvestPhase != 2 || now->carryAmount <= 0 ||
                    now->x != px || now->y != py || !now->path.empty() ||
                    now->targetX >= 0 || now->targetY >= 0) {
                    stayed = false;
                    break;
                }
            }
            runner.check(
                "добыча: без склада " + who +
                    " стоит с грузом, а не марширует",
                stayed);

            const int sawmillId = debugBuildBuilding(
                sim, flat, side, (side == 0) ? 2 : 12, 11, 10);
            bool delivered = false;
            for (int t = 0; t < 400; ++t) {
                stepSim(sim, flat);
                applyFelledTrees(sim, flat);
                if (sim.pools[side].amount(side, woodIdx) > woodBefore) {
                    delivered = true;
                    break;
                }
            }
            const UnitState* after = sim.findUnit(workerId);
            runner.check(
                "добыча: без склада " + who +
                    " сдал груз после постройки лесопилки",
                sawmillId >= 0 && delivered && after &&
                    after->carryAmount == 0);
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

    // 20б. Вариант 2: ручная рубка двери не прерывается одной близостью
    // врага, но прямое попадание по рабочему снова разрешает панику.
    {
        Content cave = content;
        cave.levelFile.valid = true;
        cave.levelFile.mapType = br::MapType::Underground;
        cave.map.width = 24;
        cave.map.height = 24;
        cave.map.tiles.assign(24 * 24, 1);
        cave.map.tiles[6 * 24 + 8] = 61;

        auto makeCaveSim = [&](int workerHp) {
            SimState s = initSim(cave, simSeed + 25000u);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            s.felledTrees.clear();
            UnitState w;
            w.id = s.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 7 * kCellUnits + kCellUnits / 2;
            w.y = 6 * kCellUnits + kCellUnits / 2;
            w.hp = workerHp;
            w.alive = true;
            s.units.push_back(w);
            s.rebuildOccupancy();
            return s;
        };

        // Враг в 5 клетках, но не достаёт: ручная рубка должна дойти до конца.
        SimState safe = makeCaveSim(50);
        const int workerId = safe.units.front().id;
        UnitState watcher;
        watcher.id = safe.nextUnitId++;
        watcher.type = 13;
        watcher.owner = 1;
        watcher.x = 8 * kCellUnits + kCellUnits / 2;
        watcher.y = 9 * kCellUnits + kCellUnits / 2;
        watcher.hp = 70;
        watcher.alive = true;
        watcher.stance = UnitStance::Hold;
        safe.units.push_back(watcher);
        safe.rebuildOccupancy();
        const int safeOrder =
            orderGroupHarvestAt(safe, cave, {workerId}, 8, 6);
        for (int t = 0; t < 70; ++t) {
            stepSim(safe, cave);
            br::applyFelledTrees(safe, cave);
        }
        const UnitState* safeWorker = safe.findUnit(workerId);
        runner.check(
            "работа: ручная рубка двери не прерывается врагом в 5 клетках",
            safeOrder == 1 && cave.map.tile(8, 6) == 6 &&
                safeWorker && safeWorker->hp == 50);

        // Тот же ручной приказ, но враг реально бьёт рабочего: паника
        // должна отменить Harvest (и дверь остаётся целой).
        cave.map.tiles[6 * 24 + 8] = 61;
        SimState hit = makeCaveSim(500);
        const int hitWorkerId = hit.units.front().id;
        const int hitOrder =
            orderGroupHarvestAt(hit, cave, {hitWorkerId}, 8, 6);
        bool reachedHarvest = false;
        for (int t = 0; t < 30 && !reachedHarvest; ++t) {
            stepSim(hit, cave);
            const UnitState* w = hit.findUnit(hitWorkerId);
            reachedHarvest = w && w->harvestPhase == 1;
        }
        if (reachedHarvest) {
            const UnitState* w = hit.findUnit(hitWorkerId);
            const int wx = w->x / kCellUnits;
            const int wy = w->y / kCellUnits;
            int ex = -1;
            int ey = -1;
            const int dxs[8] = {0, 1, 1, 1, 0, -1, -1, -1};
            const int dys[8] = {1, 1, 0, -1, -1, -1, 0, 1};
            for (int d = 0; d < 8 && ex < 0; ++d) {
                const int nx = wx + dxs[d];
                const int ny = wy + dys[d];
                if (nx < 1 || ny < 1 || nx >= 23 || ny >= 23) continue;
                if (!hit.grid.free(nx, ny) || cave.map.tile(nx, ny) == 61)
                    continue;
                bool occupied = false;
                for (const UnitState& other : hit.units)
                    if (other.alive && other.x / kCellUnits == nx &&
                        other.y / kCellUnits == ny)
                        occupied = true;
                if (!occupied) {
                    ex = nx;
                    ey = ny;
                }
            }
            if (ex >= 0) {
                UnitState attacker;
                attacker.id = hit.nextUnitId++;
                attacker.type = 13;
                attacker.owner = 1;
                attacker.x = ex * kCellUnits + kCellUnits / 2;
                attacker.y = ey * kCellUnits + kCellUnits / 2;
                attacker.hp = 70;
                attacker.alive = true;
                attacker.stance = UnitStance::Hold;
                hit.units.push_back(attacker);
                hit.rebuildOccupancy();
            }
        }
        for (int t = 0; t < 30; ++t) {
            stepSim(hit, cave);
            br::applyFelledTrees(hit, cave);
        }
        const UnitState* hitWorker = hit.findUnit(hitWorkerId);
        runner.check(
            "работа: попадание по рабочему отменяет ручную рубку паникой",
            hitOrder == 1 && reachedHarvest && hitWorker &&
                hitWorker->hp < 500 && hitWorker->harvestX < 0 &&
                hitWorker->action != UnitAction::Harvest &&
                cave.map.tile(8, 6) == 61);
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

    // 43+ Стройка, груз, роли и автодействия — core_tests_production.cpp.
    // 43а. «Отнести золото» возвращает в запомненный рудник, даже если
    // паника успела очистить harvestX/Y; старый сейв без памяти ищет
    // ближайший действующий рудник.
    {
        Content goldContent = content;
        goldContent.map.width = 20;
        goldContent.map.height = 20;
        goldContent.map.tiles.assign(20 * 20, 1);
        int mineType = -1;
        for (const BuildingInfo& bi : goldContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;
        const BuildingInfo* mainInfo =
            goldContent.rules.buildingByKey("main");
        if (mineType >= 0 && mainInfo) {
            placeBuildingTiles(goldContent.map, 78, 3, 8, 8);
            auto makeGoldSim = [&]() {
                SimState s = initSim(goldContent, simSeed + 27000u);
                s.units.clear();
                s.buildings.clear();
                s.aiEnabled = 0;
                s.playerSide = 0;
                s.outcome = MissionOutcome::None;
                s.peasantMineSearch = 1;
                BuildingState mine;
                mine.id = s.nextBuildingId++;
                mine.type = mineType;
                mine.owner = 2;
                mine.cx = 8;
                mine.cy = 8;
                mine.size = 3;
                mine.hp = 1000;
                mine.stock = 50;
                mine.alive = true;
                s.buildings.push_back(mine);
                BuildingState mainB;
                mainB.id = s.nextBuildingId++;
                mainB.type = mainInfo->id;
                mainB.owner = 0;
                mainB.cx = 12;
                mainB.cy = 4;
                mainB.size = 3;
                mainB.hp = mainInfo->health;
                mainB.alive = true;
                s.buildings.push_back(mainB);
                UnitState w;
                w.id = s.nextUnitId++;
                w.type = 2;
                w.baseType = 0;
                w.owner = 0;
                w.x = 14 * kCellUnits + kCellUnits / 2;
                w.y = 5 * kCellUnits + kCellUnits / 2;
                w.hp = 60;
                w.alive = true;
                w.action = UnitAction::Idle;
                w.carryKind = goldContent.resources.moneyIndex;
                w.carryAmount = goldContent.resources.moneyPerTrip;
                w.harvestMine = true;
                w.harvestX = -1;
                w.harvestY = -1;
                w.harvestPhase = 0;
                s.units.push_back(w);
                s.rebuildOccupancy();
                return s;
            };

            SimState remembered = makeGoldSim();
            const int remId = remembered.units.front().id;
            remembered.units.front().cargoMineX = 8;
            remembered.units.front().cargoMineY = 8;
            const bool remOrder =
                orderDeliverCargo(remembered, goldContent, remId);
            UnitState* remW = remembered.findUnit(remId);
            const bool remRestored =
                remW && remW->harvestX == 8 && remW->harvestY == 8;
            bool remReturned = false;
            for (int t = 0; t < 500 && remOrder; ++t) {
                stepSim(remembered, goldContent);
                remW = remembered.findUnit(remId);
                if (remW && remW->inside) remReturned = true;
            }
            runner.check(
                "золото: доставка возвращает рабочего в запомненный рудник",
                remOrder && remRestored && remReturned);

            SimState legacy = makeGoldSim();
            const int oldId = legacy.units.front().id;
            const bool oldOrder =
                orderDeliverCargo(legacy, goldContent, oldId);
            bool oldReturned = false;
            for (int t = 0; t < 500 && oldOrder; ++t) {
                stepSim(legacy, goldContent);
                UnitState* ow = legacy.findUnit(oldId);
                if (ow && ow->inside) oldReturned = true;
            }
            runner.check(
                "золото: старый сейв без памяти идёт в ближайший рудник",
                oldOrder && oldReturned);

            // 43г. Разведение остановившихся юнитов в одной клетке не должно
            // отменять добычу или доставку: иначе груз остаётся в руках без
            // harvest-цикла, и крестьянин замирает у склада/рудника.
            auto addLowerIdCompanion = [&](SimState& s, UnitState carrier,
                                           int newCarrierId) {
                const int companionId = s.units.front().id;
                const int carrierX = carrier.x;
                const int carrierY = carrier.y;
                carrier.id = newCarrierId;
                UnitState companion;
                companion.id = companionId;
                companion.type = 0;
                companion.owner = 0;
                companion.x = carrierX;
                companion.y = carrierY;
                companion.hp = 50;
                companion.alive = true;
                companion.action = UnitAction::Idle;
                s.units.clear();
                s.units.push_back(carrier);
                s.units.push_back(companion);
                s.rebuildOccupancy();
            };

            {
                SimState overlap = makeGoldSim();
                UnitState carrier = overlap.units.front();
                const int carrierId = overlap.nextUnitId++;
                carrier.type = 2;
                carrier.baseType = 0;
                carrier.harvestPhase = 2;
                carrier.harvestX = 8;
                carrier.harvestY = 8;
                carrier.harvestMine = true;
                carrier.harvestManual = true;
                carrier.cargoMineX = 8;
                carrier.cargoMineY = 8;
                carrier.carryKind = goldContent.resources.moneyIndex;
                carrier.carryAmount = goldContent.resources.moneyPerTrip;
                carrier.action = UnitAction::Idle;
                addLowerIdCompanion(overlap, carrier, carrierId);
                const int goldBefore = overlap.pools[0].amount(
                    0, goldContent.resources.moneyIndex);
                resolveRestingOverlaps(overlap);
                const UnitState* moved = overlap.findUnit(carrierId);
                const bool preserved =
                    moved && moved->harvestPhase == 2 &&
                    moved->harvestX == 8 && moved->harvestY == 8 &&
                    isCarryingCargo(*moved) && moved->action == UnitAction::Move;
                for (int t = 0; t < 600; ++t)
                    stepSim(overlap, goldContent);
                const int goldAfter = overlap.pools[0].amount(
                    0, goldContent.resources.moneyIndex);
                runner.check(
                    "золото: разведение остановившихся не отменяет доставку с грузом",
                    preserved && goldAfter > goldBefore);
            }

            {
                // Точный сценарий из быстрого сейва: цель-клетка склада занята
                // другим юнитом, и подход перенаправляется на соседнюю клетку.
                SimState blocked = makeGoldSim();
                UnitState carrier = blocked.units.front();
                const int carrierId = blocked.nextUnitId++;
                carrier.type = 2;
                carrier.baseType = 0;
                carrier.harvestPhase = 2;
                carrier.harvestX = 8;
                carrier.harvestY = 8;
                carrier.harvestMine = true;
                carrier.harvestManual = true;
                carrier.cargoMineX = 8;
                carrier.cargoMineY = 8;
                carrier.carryKind = goldContent.resources.moneyIndex;
                carrier.carryAmount = goldContent.resources.moneyPerTrip;
                carrier.action = UnitAction::Move;
                carrier.targetX = 14;
                carrier.targetY = 5;
                carrier.path.clear();
                carrier.pathIndex = 0;
                addLowerIdCompanion(blocked, carrier, carrierId);
                const int goldBefore = blocked.pools[0].amount(
                    0, goldContent.resources.moneyIndex);
                stepSim(blocked, goldContent);
                for (int t = 0; t < 600; ++t)
                    stepSim(blocked, goldContent);
                const int goldAfter = blocked.pools[0].amount(
                    0, goldContent.resources.moneyIndex);
                runner.check(
                    "золото: занятая клетка склада не отменяет доставку при перенаправлении",
                    goldAfter > goldBefore);
            }

            {
                SimState overlap = makeGoldSim();
                UnitState miner = overlap.units.front();
                const int minerId = overlap.nextUnitId++;
                miner.type = 0;
                miner.baseType = -1;
                miner.carryKind = -1;
                miner.carryAmount = 0;
                miner.cargoMineX = -1;
                miner.cargoMineY = -1;
                miner.harvestPhase = 0;
                miner.harvestX = 8;
                miner.harvestY = 8;
                miner.harvestMine = true;
                miner.harvestManual = true;
                miner.action = UnitAction::Idle;
                addLowerIdCompanion(overlap, miner, minerId);
                resolveRestingOverlaps(overlap);
                const UnitState* moved = overlap.findUnit(minerId);
                const bool preserved =
                    moved && moved->harvestPhase == 0 &&
                    moved->harvestX == 8 && moved->harvestY == 8 &&
                    moved->action == UnitAction::Move;
                bool enteredMine = false;
                for (int t = 0; t < 600 && !enteredMine; ++t) {
                    stepSim(overlap, goldContent);
                    const UnitState* w = overlap.findUnit(minerId);
                    if (w && w->inside) enteredMine = true;
                }
                runner.check(
                    "добыча: разведение остановившихся у рудника сохраняет путь",
                    preserved && enteredMine);
            }
        }
    }

    // 43б. Типизированная очередь Ctrl+ПКМ: два ремонта по порядку и
    // последняя точка-рудник, после которой рабочий начинает добычу.
    {
        Content queueContent = content;
        queueContent.map.width = 20;
        queueContent.map.height = 20;
        queueContent.map.tiles.assign(20 * 20, 1);
        int mineType = -1;
        for (const BuildingInfo& bi : queueContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;
        placeBuildingTiles(queueContent.map, 78, 3, 12, 10);
        if (mineType >= 0) {
            auto makeQueueSim = [&]() {
                SimState s = initSim(queueContent, simSeed + 27100u);
                s.units.clear();
                s.buildings.clear();
                s.aiEnabled = 0;
                s.playerSide = 0;
                s.outcome = MissionOutcome::None;
                UnitState w;
                w.id = s.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.x = 5 * kCellUnits + kCellUnits / 2;
                w.y = 5 * kCellUnits + kCellUnits / 2;
                w.hp = 50;
                w.alive = true;
                s.units.push_back(w);
                s.rebuildOccupancy();
                return s;
            };

            SimState rep = makeQueueSim();
            const int wid = rep.units.front().id;
            const BuildingInfo* mainInfo =
                queueContent.rules.buildingByKey("main");
            BuildingState b1;
            b1.id = rep.nextBuildingId++;
            b1.type = mainInfo ? mainInfo->id : 0;
            b1.owner = 0;
            b1.cx = 8;
            b1.cy = 5;
            b1.size = 3;
            b1.hp = 195;
            b1.alive = true;
            rep.buildings.push_back(b1);
            BuildingState b2 = b1;
            b2.id = rep.nextBuildingId++;
            b2.cx = 8;
            b2.cy = 10;
            b2.hp = 196;
            rep.buildings.push_back(b2);
            rep.rebuildOccupancy();
            const bool firstRepair =
                queueRepairOrder(rep, queueContent, wid, b1.id);
            stepSim(rep, queueContent);
            const bool secondRepairQueued =
                queueRepairOrder(rep, queueContent, wid, b2.id);
            const UnitState* rw = rep.findUnit(wid);
            const bool queuedTyped =
                rw && !rw->waypoints.empty() &&
                rw->waypoints.back().kind == QueuedOrder::Repair &&
                rw->waypoints.back().buildingId == b2.id;
            bool queueSaved = false;
            {
                const std::string qpath =
                    testTempPath("ctest_typed_queue.json");
                if (data::saveGame(rep, queueContent, qpath)) {
                    SimState restored;
                    Content restoredContent = queueContent;
                    const auto loaded =
                        data::loadGame(restored, restoredContent, qpath);
                    const UnitState* qw = restored.findUnit(wid);
                    queueSaved = loaded && qw && qw->waypoints.size() == 1 &&
                                 qw->waypoints[0].kind ==
                                     QueuedOrder::Repair &&
                                 qw->waypoints[0].buildingId == b2.id;
                }
                std::remove(qpath.c_str());
            }
            for (int t = 0; t < 800; ++t) stepSim(rep, queueContent);
            const BuildingState* rb1 = rep.findBuilding(b1.id);
            const BuildingState* rb2 = rep.findBuilding(b2.id);
            const UnitState* rwEnd = rep.findUnit(wid);
            runner.check(
                "очередь Ctrl: рабочий чинит два здания по порядку",
                firstRepair && secondRepairQueued && queuedTyped &&
                    queueSaved &&
                    rb1 && rb1->hp == mainInfo->health && rb2 &&
                    rb2->hp == mainInfo->health && rwEnd &&
                    rwEnd->waypoints.empty());

            // Последняя точка — рудник: после точки движения начинается
            // добыча именно в выбранном руднике.
            SimState mineRoute = makeQueueSim();
            const int mwid = mineRoute.units.front().id;
            BuildingState mine;
            mine.id = mineRoute.nextBuildingId++;
            mine.type = mineType;
            mine.owner = 2;
            mine.cx = 12;
            mine.cy = 10;
            mine.size = 3;
            mine.hp = 1000;
            mine.stock = 20;
            mine.alive = true;
            mineRoute.buildings.push_back(mine);
            mineRoute.rebuildOccupancy();
            const bool moveStart =
                orderMove(mineRoute, mwid, 7, 5, true);
            const bool mineQueued = queueHarvestMineOrder(
                mineRoute, queueContent, mwid, 12, 10);
            bool reachedMine = false;
            for (int t = 0; t < 800; ++t) {
                stepSim(mineRoute, queueContent);
                const UnitState* mw = mineRoute.findUnit(mwid);
                if (mw && mw->inside) reachedMine = true;
            }
            const UnitState* mwEnd = mineRoute.findUnit(mwid);
            runner.check(
                "очередь Ctrl: последняя точка-рудник запускает добычу",
                moveStart && mineQueued && reachedMine && mwEnd &&
                    mwEnd->harvestMine && mwEnd->harvestX == 12 &&
                    mwEnd->harvestY == 10);
        }
    }

    runCoreProductionTests(content, simSeed, runner);

}

}  // namespace br
