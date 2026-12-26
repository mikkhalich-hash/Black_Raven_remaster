#include "game/core_tests_internal.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "core/group.h"
#include "core/sim.h"
#include "core/sim_ai.h"
#include "core/sim_internal.h"
#include "render/world_view.h"
#include "ui/hud.h"
#include "ui/ui_config.h"

namespace br {

void runCoreSquadTests(Content& content, std::uint32_t simSeed,
                       CoreTestRunner& runner, int shard) {
        (void)shard;
        // 71.10. Катапульта: безопасный прицел, ручной принудительный
        // выстрел, Guard-лимит и Hold.
        auto flatSim = [&](SimState& sim) {
            Content flat = content;
            flat.map.width = 24;
            flat.map.height = 20;
            flat.map.tiles.assign(24 * 20, 1);
            sim = initSim(flat, simSeed);
            sim.aiEnabled = 0;
            sim.playerSide = 0;
            sim.units.clear();
            sim.buildings.clear();
            return flat;
        };
        auto addUnit = [](SimState& sim, int type, int owner, int cx,
                          int cy, int hp, UnitStance stance) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = cx * kCellUnits + kCellUnits / 2;
            u.y = cy * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.alive = true;
            u.stance = stance;
            sim.units.push_back(u);
            return u.id;
        };

        {
            SimState sim;
            Content flat = flatSim(sim);
            const int cat = addUnit(sim, 7, 0, 5, 10, 200,
                                    UnitStance::Normal);
            const int foe = addUnit(sim, 13, 1, 12, 10, 500,
                                    UnitStance::MoveOnly);
            const int ally = addUnit(sim, 4, 0, 12, 11, 100,
                                     UnitStance::MoveOnly);
            sim.rebuildOccupancy();
            orderAttack(sim, cat, foe);
            for (int t = 0; t < 180; ++t) stepSim(sim, flat);
            const UnitState* f = sim.findUnit(foe);
            const UnitState* a = sim.findUnit(ally);
            runner.check("катапульта: по умолчанию стреляет рядом без своих",
                         f && f->hp < 500 && a && a->hp == 100);
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            sim.siegeBehavior = 2;
            const int cat = addUnit(sim, 7, 0, 5, 10, 200,
                                    UnitStance::Normal);
            const int foe = addUnit(sim, 13, 1, 12, 10, 500,
                                    UnitStance::MoveOnly);
            const int ally = addUnit(sim, 4, 0, 12, 11, 100,
                                     UnitStance::MoveOnly);
            sim.rebuildOccupancy();
            orderAttack(sim, cat, foe, true);
            for (int t = 0; t < 180; ++t) stepSim(sim, flat);
            const UnitState* a = sim.findUnit(ally);
            runner.check("катапульта: ручная атака игнорирует режим и своих",
                         a && (a->hp < 100 || !a->alive));
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            const int cat = addUnit(sim, 7, 0, 5, 10, 200,
                                    UnitStance::Guard);
            if (UnitState* u = sim.findUnit(cat)) {
                u->guardX = 5;
                u->guardY = 10;
            }
            const int foe = addUnit(sim, 13, 1, 13, 10, 500,
                                    UnitStance::MoveOnly);
            const int other = addUnit(sim, 13, 1, 15, 10, 500,
                                      UnitStance::MoveOnly);
            for (int y = 9; y <= 11; ++y)
                for (int x = 12; x <= 14; ++x) {
                    if (x == 13 && y == 10) continue;
                    addUnit(sim, 4, 0, x, y, 200, UnitStance::MoveOnly);
                }
            sim.rebuildOccupancy();
            orderAttack(sim, cat, foe);
            for (int t = 0; t < 240; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const UnitState* f = sim.findUnit(other);
            runner.check("катапульта: Guard отходит в пределах 5 клеток",
                         c && c->x / kCellUnits > 5 &&
                             std::abs(c->x / kCellUnits - 5) <= 5 &&
                             f && f->hp < 500);
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            const int cat = addUnit(sim, 7, 0, 5, 10, 200,
                                    UnitStance::Hold);
            const int foe = addUnit(sim, 13, 1, 14, 10, 500,
                                    UnitStance::Hold);
            sim.rebuildOccupancy();
            orderAttack(sim, cat, foe);
            for (int t = 0; t < 180; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const UnitState* f = sim.findUnit(foe);
            runner.check("катапульта: Hold не двигается",
                         c && c->x / kCellUnits == 5 &&
                             c->y / kCellUnits == 10 && f && f->hp == 500);
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            const int cat = addUnit(sim, 7, 0, 4, 10, 200,
                                    UnitStance::Normal);
            const int foe = addUnit(sim, 13, 1, 16, 10, 500,
                                    UnitStance::Hold);
            sim.rebuildOccupancy();
            orderAttack(sim, cat, foe, true);
            for (int t = 0; t < 500; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const UnitState* f = sim.findUnit(foe);
            runner.check("катапульта: ручной приказ по юниту вне дальности — подход и выстрел",
                         c && c->x / kCellUnits > 4 &&
                             (!f || f->hp < 500));
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            const int archer = addUnit(sim, 3, 0, 3, 10, 100,
                                       UnitStance::Normal);
            const int foe = addUnit(sim, 13, 1, 15, 10, 500,
                                    UnitStance::Hold);
            sim.rebuildOccupancy();
            orderAttack(sim, archer, foe, true);
            for (int t = 0; t < 600; ++t) stepSim(sim, flat);
            const UnitState* a = sim.findUnit(archer);
            const UnitState* f = sim.findUnit(foe);
            runner.check("лучник: ручной приказ по юниту вне дальности — подход и выстрел",
                         a && a->x / kCellUnits > 3 &&
                             (!f || f->hp < 500));
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            const int cat = addUnit(sim, 7, 0, 3, 10, 200,
                                    UnitStance::Normal);
            const int archer = addUnit(sim, 3, 0, 3, 14, 100,
                                       UnitStance::Normal);
            const int foe = addUnit(sim, 13, 1, 16, 12, 500,
                                    UnitStance::Hold);
            sim.rebuildOccupancy();
            orderGroupAttack(sim, flat, std::vector<int>{cat, archer},
                             foe, true);
            for (int t = 0; t < 600; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const UnitState* a = sim.findUnit(archer);
            const UnitState* f = sim.findUnit(foe);
            runner.check("смешанная группа: катапульта и лучник атакуют цель вне дальности",
                         c && c->x / kCellUnits > 3 && a &&
                             (a->x != 3 * kCellUnits + kCellUnits / 2 ||
                              a->y != 14 * kCellUnits + kCellUnits / 2) &&
                             (!f || f->hp < 500));
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            BuildingState bld;
            bld.id = sim.nextBuildingId++;
            bld.type = 0;
            bld.owner = 1;
            bld.cx = 9;
            bld.cy = 10;
            bld.size = 2;
            bld.hp = 500;
            bld.alive = true;
            sim.buildings.push_back(bld);
            const int cat = addUnit(sim, 7, 0, 7, 10, 200,
                                    UnitStance::Normal);
            sim.rebuildOccupancy();
            orderAttackBuilding(sim, cat, bld.id);
            for (int t = 0; t < 500; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const BuildingState* b = sim.findBuilding(bld.id);
            runner.check("катапульта: по зданию в мёртвой зоне отходит и стреляет",
                         c && c->x / kCellUnits < 7 && b && b->hp < 500);
        }
        {
            SimState sim;
            Content flat = flatSim(sim);
            BuildingState bld;
            bld.id = sim.nextBuildingId++;
            bld.type = 0;
            bld.owner = 1;
            bld.cx = 16;
            bld.cy = 10;
            bld.size = 2;
            bld.hp = 500;
            bld.alive = true;
            sim.buildings.push_back(bld);
            const int cat = addUnit(sim, 7, 0, 4, 10, 200,
                                    UnitStance::Normal);
            sim.rebuildOccupancy();
            orderAttackBuilding(sim, cat, bld.id);
            for (int t = 0; t < 500; ++t) stepSim(sim, flat);
            const UnitState* c = sim.findUnit(cat);
            const BuildingState* b = sim.findBuilding(bld.id);
            runner.check("катапульта: по зданию вне дальности подходит и стреляет",
                         c && c->x / kCellUnits > 4 && b && b->hp < 500);
        }
        // 71.11. Диагональные углы зданий 2x2 и 3x3 поражаются из текущей
        // клетки, без перестановки.
        for (int size : {2, 3}) {
            Content bcontent = content;
            bcontent.map.width = 32;
            bcontent.map.height = 20;
            bcontent.map.tiles.assign(32 * 20, 1);
            SimState sim = initSim(bcontent, simSeed);
            sim.aiEnabled = 0;
            sim.playerSide = 0;
            sim.units.clear();
            sim.buildings.clear();
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = 0;
            b.owner = 1;
            b.cx = 20;
            b.cy = 10;
            b.size = size;
            b.hp = 500;
            b.alive = true;
            sim.buildings.push_back(b);
            const int x0 = 20 - 1;
            const int y0 = 10 - 1;
            const int x1 = (size >= 3) ? 21 : 20;
            const int y1 = (size >= 3) ? 11 : 10;
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    sim.grid.blocked[
                        std::size_t(y) * std::size_t(sim.grid.width) +
                        std::size_t(x)] = 1;
            const std::pair<int, int> corners[4] = {
                {x0 - 1, y0 - 1}, {x1 + 1, y0 - 1},
                {x0 - 1, y1 + 1}, {x1 + 1, y1 + 1}};
            const int bid = b.id;
            for (auto [cx, cy] : corners) {
                const int id = sim.nextUnitId++;
                UnitState u;
                u.id = id;
                u.type = 4;
                u.owner = 0;
                u.x = cx * kCellUnits + kCellUnits / 2;
                u.y = cy * kCellUnits + kCellUnits / 2;
                u.hp = 500;
                u.alive = true;
                sim.units.push_back(u);
                orderAttackBuilding(sim, id, bid);
            }
            sim.rebuildOccupancy();
            for (int t = 0; t < 150; ++t) stepSim(sim, bcontent);
            const BuildingState* after = sim.findBuilding(bid);
            runner.check(size == 2
                             ? "здание 2x2: все диагональные углы в бою"
                             : "здание 3x3: все диагональные углы в бою",
                         after && after->hp < 500);
        }
}

}  // namespace br
