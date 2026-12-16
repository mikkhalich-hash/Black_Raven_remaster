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
    // 71. Строй при встрече с врагом: коридоры шириной 1..5 и открытое поле.
    {
        struct Scenario {
            Content content;
            SimState sim;
            std::vector<int> ids;
            std::vector<int> front;
            std::vector<int> back;
            int enemy = -1;
            int enemyX = 0;
            int enemyY = 0;
            int destX = 0;
            int destY = 0;
            int y0 = 0;
            int y1 = 0;
            bool open = false;
        };
        const std::vector<int> frontTypes{4, 4, 8, 13};
        const std::vector<int> backTypes{3, 12, 6, 7};

        auto build = [&](bool open, int width, bool withEnemy) {
            Scenario out;
            out.open = open;
            Content tc = content;
            if (open) {
                tc.map.width = 32;
                tc.map.height = 20;
                tc.map.tiles.assign(32 * 20, 1);
                out.y0 = 8;
                out.y1 = 8;
            } else {
                tc.map.width = 64;
                tc.map.height = 24;
                tc.map.tiles.assign(64 * 24, 1);
                out.y0 = 10;
                out.y1 = 10 + width - 1;
                for (int x = 8; x <= 55; ++x) {
                    tc.map.tiles[(out.y0 - 1) * 64 + x] = 66;
                    tc.map.tiles[(out.y1 + 1) * 64 + x] = 66;
                }
            }
            out.content = tc;
            out.sim = initSim(out.content, simSeed);
            out.sim.aiEnabled = 0;
            out.sim.playerSide = 0;
            out.sim.units.clear();
            out.sim.buildings.clear();
            const int placeWidth = open ? 1 : width;
            const int startX = open ? 4 : 12;
            auto add = [&](int type, int owner, int cx, int cy, int hp,
                           UnitStance stance = UnitStance::Normal) {
                UnitState u;
                u.id = out.sim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.x = cx * kCellUnits + kCellUnits / 2;
                u.y = cy * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.alive = true;
                u.stance = stance;
                u.mana = 100000;
                out.sim.units.push_back(u);
                return u.id;
            };
            for (std::size_t i = 0; i < backTypes.size(); ++i) {
                const int cx = startX + int(i) / placeWidth;
                const int cy = out.y0 + int(i) % placeWidth;
                const int id = add(backTypes[i], 0, cx, cy, 500);
                out.ids.push_back(id);
                out.back.push_back(id);
            }
            const int frontStartCol =
                (int(backTypes.size()) + placeWidth - 1) / placeWidth;
            for (std::size_t i = 0; i < frontTypes.size(); ++i) {
                const int cx = startX + frontStartCol + int(i) / placeWidth;
                const int cy = out.y0 + int(i) % placeWidth;
                const int id = add(frontTypes[i], 0, cx, cy, 500);
                out.ids.push_back(id);
                out.front.push_back(id);
            }
            const int centerY = (out.y0 + out.y1) / 2;
            out.enemy = -1;
            if (withEnemy) {
                out.enemyX = open ? 20 : 35;
                out.enemyY = centerY;
                out.enemy = add(13, 1, out.enemyX, out.enemyY, 5000,
                                UnitStance::MoveOnly);
            }
            if (open) {
                out.destX = 26;
                out.destY = centerY;
            } else {
                out.destX = 50;
                out.destY = centerY;
            }
            out.sim.rebuildOccupancy();
            return out;
        };

        auto avgX = [](const SimState& sim, const std::vector<int>& ids) {
            double sum = 0.0;
            int n = 0;
            for (int id : ids) {
                const UnitState* u = sim.findUnit(id);
                if (!u) continue;
                sum += u->x / kCellUnits;
                ++n;
            }
            return n > 0 ? sum / n : 0.0;
        };
        auto uniqueCells = [](const SimState& sim,
                              const std::vector<int>& ids) {
            std::vector<std::pair<int, int>> cells;
            for (int id : ids) {
                const UnitState* u = sim.findUnit(id);
                if (!u) continue;
                const std::pair<int, int> c{u->x / kCellUnits,
                                             u->y / kCellUnits};
                for (const auto& old : cells)
                    if (old == c) return false;
                cells.push_back(c);
            }
            return true;
        };

        auto runMovement = [&](bool open, int width) {
            Scenario sc = build(open, width, false);
            const int given =
                orderGroupMove(sc.sim, sc.content, sc.ids, sc.destX, sc.destY);
            for (int t = 0; t < 2400; ++t) stepSim(sc.sim, sc.content);
            bool ok = given == int(sc.ids.size());
            bool inBounds = true;
            bool groupOk = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) {
                    ok = false;
                    continue;
                }
                if (!open && (u->y / kCellUnits < sc.y0 ||
                              u->y / kCellUnits > sc.y1))
                    inBounds = false;
                if (!u->groupMove || u->squadId < 0) groupOk = false;
                if (u->action == UnitAction::Move) ok = false;
            }
            if (!uniqueCells(sc.sim, sc.ids)) ok = false;
            if (!open) {
                runner.check(
                    "строй без врага: коридор " + std::to_string(width),
                    ok && inBounds && groupOk);
            } else {
                runner.check("строй без врага: открытое поле",
                             ok && groupOk);
            }
        };

        auto runContact = [&](bool open, int width, bool attack) {
            Scenario sc = build(open, width, true);
            const int given =
                attack ? orderGroupAttack(sc.sim, sc.content, sc.ids,
                                          sc.enemy)
                       : orderGroupMove(sc.sim, sc.content, sc.ids, sc.destX,
                                        sc.destY);
            for (int t = 0; t < 800; ++t) stepSim(sc.sim, sc.content);
            bool ok = given == int(sc.ids.size());
            bool inBounds = true;
            bool noBeyond = true;
            bool groupOk = true;
            bool holdOk = true;
            bool targetOk = true;
            int alive = 0;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) {
                    if (!attack) ok = false;
                    continue;
                }
                ++alive;
                if (!open && (u->y / kCellUnits < sc.y0 ||
                              u->y / kCellUnits > sc.y1))
                    inBounds = false;
                if (u->x / kCellUnits > sc.enemyX) noBeyond = false;
                if (!u->groupMove || u->squadId < 0) groupOk = false;
                if (!u->formationHold) holdOk = false;
                if (u->targetId != sc.enemy) {
                    targetOk = false;
                }
            }
            const UnitState* foe = sc.sim.findUnit(sc.enemy);
            const bool enemyHit = foe && foe->hp < 5000;
            const double frontAvg = avgX(sc.sim, sc.front);
            const double backAvg = avgX(sc.sim, sc.back);
            const bool distinct = uniqueCells(sc.sim, sc.ids);
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            const std::string mode =
                attack ? std::string("атака") : std::string("движение");
            if (attack) {
                runner.check("контакт (" + where + ", " + mode +
                                 "): все бойцы держат указанную цель",
                             ok && alive > 0 && targetOk);
            } else {
                runner.check("контакт (" + where + ", " + mode +
                                 "): строй не ушёл в обход",
                             ok && inBounds && noBeyond && distinct);
                runner.check("контакт (" + where + ", " + mode +
                                 "): formation сохранён, фронт впереди",
                             groupOk && holdOk && frontAvg > backAvg + 0.5);
            }
            runner.check("контакт (" + where + ", " + mode +
                             "): враг получил урон",
                         enemyHit);
        };

        for (int width = 1; width <= 5; ++width) {
            if (shard < 0 || shard == 0) runMovement(false, width);
            if (width == 4) {
                if (shard < 0 || shard == 1)
                    runContact(false, width, false);
            } else if (shard < 0 || shard == 0) {
                runContact(false, width, false);
            }
            if (shard < 0 || shard == 0)
                runContact(false, width, true);
        }
        if (shard < 0 || shard == 0) {
            runMovement(true, 1);
            runContact(true, 1, false);
            runContact(true, 1, true);
        }

        // 71.1. После контакта первый же новый приказ снова двигает строй.
        auto runUnfreeze = [&](bool open, int width) {
            Scenario sc = build(open, width, true);
            const int given1 = orderGroupMove(
                sc.sim, sc.content, sc.ids, sc.destX, sc.destY);
            for (int t = 0; t < 800; ++t) stepSim(sc.sim, sc.content);
            bool frozen = true;
            int oldSquad = -1;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) continue;
                if (!u->formationHold) frozen = false;
                if (oldSquad < 0) oldSquad = u->squadId;
            }
            std::vector<std::pair<int, int>> oldCells;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                oldCells.emplace_back(u->x / kCellUnits,
                                      u->y / kCellUnits);
            }
            const int newX = open ? 4 : 16;
            const int newY = sc.destY;
            const int given2 =
                orderGroupMove(sc.sim, sc.content, sc.ids, newX, newY);
            for (int t = 0; t < 2400; ++t) stepSim(sc.sim, sc.content);
            bool movedAll = true;
            bool inBounds = true;
            bool groupOk = true;
            bool unique = true;
            bool idle = true;
            int newSquad = -1;
            for (std::size_t i = 0; i < sc.ids.size(); ++i) {
                const UnitState* u = sc.sim.findUnit(sc.ids[i]);
                if (!u || !u->alive) {
                    movedAll = false;
                    continue;
                }
                if (std::pair<int, int>{u->x / kCellUnits,
                                         u->y / kCellUnits} == oldCells[i])
                    movedAll = false;
                if (!open && (u->y / kCellUnits < sc.y0 ||
                              u->y / kCellUnits > sc.y1))
                    inBounds = false;
                if (!u->groupMove || u->squadId < 0) groupOk = false;
                if (newSquad < 0) newSquad = u->squadId;
                else if (newSquad != u->squadId) groupOk = false;
                if (u->action == UnitAction::Move) idle = false;
            }
            if (!uniqueCells(sc.sim, sc.ids)) unique = false;
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            runner.check("после контакта (" + where +
                             "): первый приказ сдвигает весь строй",
                         given1 == int(sc.ids.size()) && frozen &&
                             given2 == int(sc.ids.size()) && movedAll &&
                             inBounds && groupOk && unique && idle &&
                             newSquad >= 0 && newSquad != oldSquad);
        };
        for (int width = 1; width <= 5; ++width) {
            if (width == 4) {
                if (shard < 0 || shard == 2)
                    runUnfreeze(false, width);
            } else if (shard < 0 || shard == 0) {
                runUnfreeze(false, width);
            }
        }
        if (shard < 0 || shard == 0) runUnfreeze(true, 1);

        // 71.2. При гибели передних задние подтягиваются к линии фронта.
        auto runFrontLoss = [&](bool open, int width, bool allFront,
                                bool attack) {
            Scenario sc = build(open, width, true);
            if (UnitState* foe = sc.sim.findUnit(sc.enemy)) foe->hp = 2000000;
            auto pinEnemy = [&]() {
                UnitState* foe = sc.sim.findUnit(sc.enemy);
                if (!foe || !foe->alive) return;
                foe->x = sc.enemyX * kCellUnits + kCellUnits / 2;
                foe->y = sc.enemyY * kCellUnits + kCellUnits / 2;
                foe->targetX = -1;
                foe->targetY = -1;
                foe->targetId = -1;
                foe->path.clear();
                foe->pathIndex = 0;
                foe->action = UnitAction::Idle;
                sc.sim.rebuildOccupancy();
            };
            const int given =
                attack ? orderGroupAttack(sc.sim, sc.content, sc.ids, sc.enemy)
                       : orderGroupMove(sc.sim, sc.content, sc.ids, sc.destX,
                                        sc.destY);
            for (int t = 0; t < 800; ++t) {
                stepSim(sc.sim, sc.content);
                pinEnemy();
            }
            std::vector<int> kill;
            if (allFront) kill = sc.front;
            else if (!sc.front.empty()) kill = {sc.front.front()};
            std::vector<int> survivors;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) continue;
                if (std::find(kill.begin(), kill.end(), id) != kill.end())
                    continue;
                survivors.push_back(id);
            }
            auto sumDistance = [&]() {
                double sum = 0.0;
                for (int id : survivors) {
                    const UnitState* u = sc.sim.findUnit(id);
                    if (!u) continue;
                    const int d = std::max(
                        std::abs(u->x / kCellUnits - sc.enemyX),
                        std::abs(u->y / kCellUnits - sc.enemyY));
                    sum += d;
                }
                return sum;
            };
            const double beforeDist = sumDistance();
            for (int id : kill) {
                UnitState* u = sc.sim.findUnit(id);
                if (!u) continue;
                u->alive = false;
                u->hp = 0;
                u->action = UnitAction::Dead;
                u->targetId = -1;
                u->path.clear();
            }
            sc.sim.rebuildOccupancy();
            for (int t = 0; t < 1200; ++t) {
                stepSim(sc.sim, sc.content);
                pinEnemy();
            }
            const double afterDist = sumDistance();
            bool inBounds = true;
            bool noBeyond = true;
            bool groupOk = true;
            bool unique = true;
            for (int id : survivors) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) {
                    groupOk = false;
                    continue;
                }
                if (!open && (u->y / kCellUnits < sc.y0 ||
                              u->y / kCellUnits > sc.y1))
                    inBounds = false;
                if (u->x / kCellUnits > sc.enemyX) noBeyond = false;
                if (!u->groupMove || u->squadId < 0) groupOk = false;
            }
            if (!uniqueCells(sc.sim, survivors)) unique = false;
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            const std::string mode =
                (allFront ? std::string("все передние")
                          : std::string("один передний")) +
                (attack ? std::string(" / атака") : std::string());
            runner.check("потери (" + where + ", " + mode +
                             "): задние подтягиваются вперёд",
                         given == int(sc.ids.size()) &&
                             afterDist < beforeDist - 0.5 &&
                             inBounds && noBeyond && groupOk && unique);
        };
        for (int width = 1; width <= 5; ++width) {
            if (width == 3) {
                if (shard < 0 || shard == 3)
                    runFrontLoss(false, width, true, false);
            } else if (width == 5) {
                if (shard < 0 || shard == 4)
                    runFrontLoss(false, width, true, false);
            } else if (shard < 0 || shard == 0) {
                runFrontLoss(false, width, true, false);
            }
        }
        if (shard < 0 || shard == 0) {
            runFrontLoss(true, 1, true, false);
            runFrontLoss(false, 1, false, false);
            runFrontLoss(true, 1, false, false);
        }
        if (shard > 0) return;

        // 71.3. Препятствие на карте: строй обходит стену и доходит до
        // точки, а не встаёт перед ней; недостижимая цель даёт fallback.
        auto buildWall = [&](int gapY, int destX, int destY) {
            Scenario out;
            out.open = true;
            Content tc = content;
            tc.map.width = 48;
            tc.map.height = 24;
            tc.map.tiles.assign(48 * 24, 1);
            for (int y = 0; y < 24; ++y)
                if (y != gapY) tc.map.tiles[y * 48 + 20] = 66;
            out.content = tc;
            out.sim = initSim(out.content, simSeed);
            out.sim.aiEnabled = 0;
            out.sim.playerSide = 0;
            out.sim.units.clear();
            out.sim.buildings.clear();
            auto add = [&](int type, int cx, int cy) {
                UnitState u;
                u.id = out.sim.nextUnitId++;
                u.type = type;
                u.owner = 0;
                u.x = cx * kCellUnits + kCellUnits / 2;
                u.y = cy * kCellUnits + kCellUnits / 2;
                u.hp = 500;
                u.alive = true;
                out.sim.units.push_back(u);
                return u.id;
            };
            for (std::size_t i = 0; i < backTypes.size(); ++i) {
                const int id = add(backTypes[i], 4 + int(i), 12);
                out.ids.push_back(id);
                out.back.push_back(id);
            }
            for (std::size_t i = 0; i < frontTypes.size(); ++i) {
                const int id = add(frontTypes[i],
                                   4 + int(backTypes.size()) + int(i), 12);
                out.ids.push_back(id);
                out.front.push_back(id);
            }
            out.destX = destX;
            out.destY = destY;
            out.sim.rebuildOccupancy();
            return out;
        };
        auto runWall = [&](int gapY, bool reachable, const char* label) {
            Scenario sc = buildWall(gapY, 36, 12);
            const int given =
                orderGroupMove(sc.sim, sc.content, sc.ids, sc.destX, sc.destY);
            for (int t = 0; t < 2200; ++t) stepSim(sc.sim, sc.content);
            bool ok = given == int(sc.ids.size());
            bool sideOk = true;
            bool idle = true;
            bool groupOk = true;
            bool unique = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) {
                    ok = false;
                    continue;
                }
                const int cx = u->x / kCellUnits;
                const int cy = u->y / kCellUnits;
                if (reachable) {
                    if (cx <= 20) sideOk = false;
                } else {
                    if (cx >= 20) sideOk = false;
                }
                if (cy < 0 || cy >= 24) sideOk = false;
                if (u->action == UnitAction::Move) idle = false;
                if (!u->groupMove || u->squadId < 0) groupOk = false;
            }
            if (!uniqueCells(sc.sim, sc.ids)) unique = false;
            const bool frontOk =
                !reachable ||
                avgX(sc.sim, sc.front) > avgX(sc.sim, sc.back) + 0.5;
            runner.check(std::string(label) + ": строй дошёл/остановился верно",
                         ok && sideOk && idle && groupOk && unique &&
                             frontOk);
        };
        runWall(2, true, "стена с длинным обходом");
        runWall(12, true, "стена с проёмом");
        runWall(-1, false, "стена без проёма");

        // 71.4. Явная групповая атака: все идут на цель без слотов.
        auto runAttackConverge = [&](bool open, int width) {
            Scenario sc = build(open, width, true);
            UnitState* foe = sc.sim.findUnit(sc.enemy);
            if (foe) foe->hp = 2000000;
            auto pin = [&]() {
                UnitState* f = sc.sim.findUnit(sc.enemy);
                if (!f || !f->alive) return;
                f->x = sc.enemyX * kCellUnits + kCellUnits / 2;
                f->y = sc.enemyY * kCellUnits + kCellUnits / 2;
                f->targetX = -1;
                f->targetY = -1;
                f->targetId = -1;
                f->path.clear();
                f->pathIndex = 0;
                f->action = UnitAction::Idle;
                sc.sim.rebuildOccupancy();
            };
            const int given = orderGroupAttack(
                sc.sim, sc.content, sc.ids, sc.enemy);
            bool targetOk = true;
            bool noFormation = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u) continue;
                if (u->targetId != sc.enemy) targetOk = false;
                if (u->groupMove || u->formationHold) noFormation = false;
            }
            for (int t = 0; t < 1200; ++t) {
                stepSim(sc.sim, sc.content);
                pin();
            }
            bool stillTarget = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) {
                    stillTarget = false;
                    continue;
                }
                if (u->targetId != sc.enemy) {
                    stillTarget = false;
                }
            }
            const UnitState* after = sc.sim.findUnit(sc.enemy);
            const bool enemyHit = after && after->hp < 2000000;
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            runner.check("атака (" + where +
                             "): все бойцы идут на указанную цель без слотов",
                         given == int(sc.ids.size()) && targetOk &&
                             noFormation && stillTarget && enemyHit);
        };
        for (int width = 1; width <= 5; ++width)
            runAttackConverge(false, width);
        runAttackConverge(true, 1);

        // 71.5. Явная цель удерживается до гибели, затем выбирается новая.
        auto runAttackNearest = [&](bool open, int width) {
            Scenario sc = build(open, width, true);
            auto addEnemy = [&](int cx, int cy) {
                UnitState e;
                e.id = sc.sim.nextUnitId++;
                e.type = 13;
                e.owner = 1;
                e.x = cx * kCellUnits + kCellUnits / 2;
                e.y = cy * kCellUnits + kCellUnits / 2;
                e.hp = 2000000;
                e.alive = true;
                e.stance = UnitStance::MoveOnly;
                sc.sim.units.push_back(e);
                sc.sim.rebuildOccupancy();
                return e.id;
            };
            const int nearY = open ? sc.enemyY - 2 : sc.enemyY;
            const int nearEnemy =
                addEnemy(sc.enemyX - 3, nearY);
            if (UnitState* far = sc.sim.findUnit(sc.enemy))
                far->hp = 2000000;
            auto pin = [&](int skipId) {
                for (int id : {sc.enemy, nearEnemy}) {
                    if (id == skipId) continue;
                    UnitState* f = sc.sim.findUnit(id);
                    if (!f || !f->alive) continue;
                    const int cx = (id == sc.enemy) ? sc.enemyX
                                                    : sc.enemyX - 3;
                    const int cy = (id == sc.enemy) ? sc.enemyY : nearY;
                    f->x = cx * kCellUnits + kCellUnits / 2;
                    f->y = cy * kCellUnits + kCellUnits / 2;
                    f->targetX = -1;
                    f->targetY = -1;
                    f->targetId = -1;
                    f->path.clear();
                    f->pathIndex = 0;
                    f->action = UnitAction::Idle;
                }
                sc.sim.rebuildOccupancy();
            };
            const int given = orderGroupAttack(
                sc.sim, sc.content, sc.ids, sc.enemy);
            for (int t = 0; t < 1000; ++t) {
                stepSim(sc.sim, sc.content);
                pin(-1);
            }
            int nearCount = 0;
            int farCount = 0;
            int aliveCount = 0;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) continue;
                ++aliveCount;
                if (u->targetId == nearEnemy) ++nearCount;
                else if (u->targetId == sc.enemy) ++farCount;
            }
            const bool primaryStillPreferred = farCount > 0;
            const bool allTargeted =
                nearCount + farCount == aliveCount;
            if (UnitState* killed = sc.sim.findUnit(sc.enemy)) {
                killed->alive = false;
                killed->hp = 0;
                killed->action = UnitAction::Dead;
                killed->path.clear();
            }
            sc.sim.rebuildOccupancy();
            for (int t = 0; t < 200; ++t) {
                stepSim(sc.sim, sc.content);
                pin(sc.enemy);
            }
            int nearAfter = 0;
            bool deadTarget = false;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) continue;
                if (u->targetId == nearEnemy) ++nearAfter;
                if (u->targetId == sc.enemy) deadTarget = true;
            }
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            runner.check("атака (" + where +
                             "): явная цель приоритетна, затем перевыбор",
                         given == int(sc.ids.size()) && primaryStillPreferred &&
                             allTargeted &&
                             nearAfter > 0 && !deadTarget);
        };
        runAttackNearest(false, 3);
        runAttackNearest(true, 1);

        // 71.5а. Длинный отряд в одноклеточном проходе: явная цель не
        // должна теряться из-за расстояния.
        auto runAttackLongCorridor = [&]() {
            Scenario sc = build(false, 1, true);
            for (int i = 0; i < 8; ++i) {
                UnitState extra;
                extra.id = sc.sim.nextUnitId++;
                extra.type = 4;
                extra.owner = 0;
                extra.x = (4 + i) * kCellUnits + kCellUnits / 2;
                extra.y = 10 * kCellUnits + kCellUnits / 2;
                extra.hp = 500;
                extra.alive = true;
                extra.stance = UnitStance::Normal;
                sc.ids.push_back(extra.id);
                sc.sim.units.push_back(extra);
            }
            sc.sim.rebuildOccupancy();
            UnitState* foe = sc.sim.findUnit(sc.enemy);
            if (foe) foe->hp = 2000000;
            auto pin = [&]() {
                UnitState* f = sc.sim.findUnit(sc.enemy);
                if (!f || !f->alive) return;
                f->x = sc.enemyX * kCellUnits + kCellUnits / 2;
                f->y = sc.enemyY * kCellUnits + kCellUnits / 2;
                f->targetX = -1;
                f->targetY = -1;
                f->targetId = -1;
                f->path.clear();
                f->pathIndex = 0;
                f->action = UnitAction::Idle;
                sc.sim.rebuildOccupancy();
            };
            const int given =
                orderGroupAttack(sc.sim, sc.content, sc.ids, sc.enemy);
            for (int t = 0; t < 2400; ++t) {
                stepSim(sc.sim, sc.content);
                pin();
            }
            int alive = 0;
            int targeting = 0;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive) continue;
                ++alive;
                if (u->targetId == sc.enemy) ++targeting;
            }
            const UnitState* after = sc.sim.findUnit(sc.enemy);
            const bool hit = after && after->hp < 2000000;
            runner.check(
                "атака (длинный строй в коридоре): цель не теряется",
                given == int(sc.ids.size()) && alive == 16 &&
                    targeting == alive && hit);
        };
        runAttackLongCorridor();

        // 71.5б. Достижимость цели проверяется отдельно для каждого
        // участника: передний может атаковать, задний отделён союзником.
        auto runMemberReachability = [&]() {
            Scenario sc = build(false, 1, true);
            if (sc.front.size() < 2) return;
            const int rearId = sc.front[0];
            const int frontId = sc.front[1];
            for (int id : sc.ids) {
                if (id == rearId || id == frontId) continue;
                UnitState* u = sc.sim.findUnit(id);
                if (!u) continue;
                u->alive = false;
                u->hp = 0;
                u->action = UnitAction::Dead;
            }
            UnitState* rear = sc.sim.findUnit(rearId);
            UnitState* front = sc.sim.findUnit(frontId);
            UnitState* foe = sc.sim.findUnit(sc.enemy);
            if (!rear || !front || !foe) return;
            rear->x = 8 * kCellUnits + kCellUnits / 2;
            rear->y = 10 * kCellUnits + kCellUnits / 2;
            front->x = 10 * kCellUnits + kCellUnits / 2;
            front->y = 10 * kCellUnits + kCellUnits / 2;
            foe->x = 11 * kCellUnits + kCellUnits / 2;
            foe->y = 10 * kCellUnits + kCellUnits / 2;
            foe->hp = 2000000;
            foe->action = UnitAction::Idle;
            foe->targetId = -1;
            UnitState ally;
            ally.id = sc.sim.nextUnitId++;
            ally.type = 3;
            ally.owner = 0;
            ally.x = 9 * kCellUnits + kCellUnits / 2;
            ally.y = 10 * kCellUnits + kCellUnits / 2;
            ally.hp = 500;
            ally.alive = true;
            ally.action = UnitAction::Idle;
            sc.sim.units.push_back(ally);
            UnitState fallback;
            fallback.id = sc.sim.nextUnitId++;
            fallback.type = 13;
            fallback.owner = 1;
            fallback.x = 7 * kCellUnits + kCellUnits / 2;
            fallback.y = 10 * kCellUnits + kCellUnits / 2;
            fallback.hp = 2000000;
            fallback.alive = true;
            fallback.action = UnitAction::Idle;
            fallback.stance = UnitStance::MoveOnly;
            sc.sim.units.push_back(fallback);
            // Замкнуть коридор по краям карты: иначе к цели можно обойти
            // с противоположного конца и проверка «задний не достаёт» не
            // проверяет позиционную достижимость.
            for (int x = 0; x < sc.sim.grid.width; ++x) {
                if (9 < sc.sim.grid.height)
                    sc.sim.grid.blocked[std::size_t(9) *
                                             std::size_t(sc.sim.grid.width) +
                                         std::size_t(x)] = 1;
                if (11 < sc.sim.grid.height)
                    sc.sim.grid.blocked[std::size_t(11) *
                                             std::size_t(sc.sim.grid.width) +
                                         std::size_t(x)] = 1;
            }
            rear = sc.sim.findUnit(rearId);
            front = sc.sim.findUnit(frontId);
            if (!rear || !front) return;
            for (UnitState* u : {rear, front}) {
                u->groupMove = true;
                u->squadId = 99;
                u->formationHold = true;
                u->formationAnchorX = 10;
                u->formationAnchorY = 10;
                u->formationSlotX = u == front ? 10 : 8;
                u->formationSlotY = 10;
                u->targetId = sc.enemy;
                u->formationTargetId = sc.enemy;
                u->targetReachTargetId = -1;
                u->targetReachState = 0;
                u->action = UnitAction::Idle;
                u->path.clear();
                u->pathIndex = 0;
            }
            sc.sim.rebuildOccupancy();
            for (int t = 0; t < 2; ++t) {
                stepSim(sc.sim, sc.content);
                if (UnitState* f = sc.sim.findUnit(sc.enemy)) {
                    f->x = 11 * kCellUnits + kCellUnits / 2;
                    f->y = 10 * kCellUnits + kCellUnits / 2;
                }
                sc.sim.rebuildOccupancy();
            }
            rear = sc.sim.findUnit(rearId);
            front = sc.sim.findUnit(frontId);
            runner.check(
                "атака: достижимость цели считается для каждого участника",
                rear && front && front->targetReachState == 1 &&
                    rear->targetReachState != 1 &&
                    rear->targetId == fallback.id &&
                    front->targetId == sc.enemy &&
                    rear->formationTargetId == sc.enemy &&
                    front->formationTargetId == sc.enemy);
            if (front) {
                const int beforeHp =
                    sc.sim.findUnit(sc.enemy)
                        ? sc.sim.findUnit(sc.enemy)->hp
                        : 0;
                front->action = UnitAction::Move;
                front->formationSlotX = 12;
                front->formationSlotY = 10;
                front->targetId = sc.enemy;
                for (int t = 0; t < 5; ++t) {
                    stepSim(sc.sim, sc.content);
                    if (UnitState* f = sc.sim.findUnit(sc.enemy)) {
                        f->x = 11 * kCellUnits + kCellUnits / 2;
                        f->y = 10 * kCellUnits + kCellUnits / 2;
                    }
                    sc.sim.rebuildOccupancy();
                }
                const UnitState* after = sc.sim.findUnit(sc.enemy);
                runner.check(
                    "атака: недостижимый слот не мешает бить из радиуса",
                    after && after->hp < beforeHp);
            }
        };
        runMemberReachability();

        // 71.6. Последняя точка движения сохраняется как якорь и после
        // появления врага: отряд не разбегается и атакует ближайшую цель.
        auto runAttackAnchor = [&](bool open, int width) {
            Scenario sc = build(open, width, false);
            const int given =
                orderGroupMove(sc.sim, sc.content, sc.ids, sc.destX,
                               sc.destY);
            for (int t = 0; t < 2400; ++t) stepSim(sc.sim, sc.content);
            bool slotOk = true;
            bool groupOk = true;
            int anchorX = -1;
            int anchorY = -1;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive || u->formationSlotX < 0) {
                    slotOk = false;
                    continue;
                }
                if (u->x / kCellUnits != u->formationSlotX ||
                    u->y / kCellUnits != u->formationSlotY)
                    slotOk = false;
                if (anchorX < 0) {
                    anchorX = u->formationAnchorX;
                    anchorY = u->formationAnchorY;
                } else if (anchorX != u->formationAnchorX ||
                           anchorY != u->formationAnchorY) {
                    groupOk = false;
                }
                if (!u->groupMove || !u->formationHold || u->squadId < 0)
                    groupOk = false;
            }
            // Свободная клетка рядом с передним бойцом.
            int enemyX = -1;
            int enemyY = -1;
            int bestD = 1 << 30;
            for (int y = 0; y < sc.sim.grid.height; ++y) {
                for (int x = 0; x < sc.sim.grid.width; ++x) {
                    if (!sc.sim.grid.free(x, y)) continue;
                    bool occupied = false;
                    for (const UnitState& u : sc.sim.units)
                        if (u.alive && u.x / kCellUnits == x &&
                            u.y / kCellUnits == y) {
                            occupied = true;
                            break;
                        }
                    if (occupied) continue;
                    int d = 1 << 30;
                    for (int fid : sc.front) {
                        const UnitState* f = sc.sim.findUnit(fid);
                        if (!f || !f->alive) continue;
                        const int dd = std::max(
                            std::abs(f->x / kCellUnits - x),
                            std::abs(f->y / kCellUnits - y));
                        if (dd < d) d = dd;
                    }
                    if (d < bestD) {
                        bestD = d;
                        enemyX = x;
                        enemyY = y;
                    }
                }
            }
            if (enemyX < 0 || bestD > 6) {
                runner.check("атака: свободная клетка рядом со строем найдена",
                             false);
                return;
            }
            UnitState enemyUnit;
            enemyUnit.id = sc.sim.nextUnitId++;
            enemyUnit.type = 13;
            enemyUnit.owner = 1;
            enemyUnit.x =
                enemyX * kCellUnits + kCellUnits / 2;
            enemyUnit.y =
                enemyY * kCellUnits + kCellUnits / 2;
            enemyUnit.hp = 2000000;
            enemyUnit.alive = true;
            enemyUnit.stance = UnitStance::MoveOnly;
            const int enemyId = enemyUnit.id;
            sc.sim.units.push_back(enemyUnit);
            sc.sim.rebuildOccupancy();
            std::vector<std::pair<int, int>> before;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                before.emplace_back(u ? u->x / kCellUnits : -1,
                                    u ? u->y / kCellUnits : -1);
            }
            for (int t = 0; t < 200; ++t) {
                stepSim(sc.sim, sc.content);
                UnitState* e = sc.sim.findUnit(enemyId);
                if (e && e->alive) {
                    e->x = enemyX * kCellUnits + kCellUnits / 2;
                    e->y = enemyY * kCellUnits + kCellUnits / 2;
                    e->targetX = -1;
                    e->targetY = -1;
                    e->targetId = -1;
                    e->path.clear();
                    e->action = UnitAction::Idle;
                }
                sc.sim.rebuildOccupancy();
            }
            bool stayed = true;
            int targetCount = 0;
            for (std::size_t i = 0; i < sc.ids.size(); ++i) {
                const UnitState* u = sc.sim.findUnit(sc.ids[i]);
                if (!u || !u->alive) {
                    stayed = false;
                    continue;
                }
                if (u->x / kCellUnits != before[i].first ||
                    u->y / kCellUnits != before[i].second)
                    stayed = false;
                if (u->targetId == enemyId) ++targetCount;
                if (u->formationAnchorX != anchorX ||
                    u->formationAnchorY != anchorY)
                    groupOk = false;
            }
            const UnitState* after = sc.sim.findUnit(enemyId);
            const bool enemyHit = after && after->hp < 2000000;
            const std::string where =
                open ? std::string("открытое поле")
                     : ("коридор " + std::to_string(width));
            runner.check("атака (" + where +
                             "): якорь последнего движения сохранён",
                         given == int(sc.ids.size()) && slotOk && groupOk &&
                             stayed && targetCount > 0 && enemyHit);
        };
        runAttackAnchor(false, 1);
        runAttackAnchor(true, 1);

        // 71.7. Групповая атака здания: строй стягивается к периметру.
        auto runAttackBuilding = [&]() {
            Scenario sc = build(true, 1, false);
            const int buildingId = sc.sim.nextBuildingId++;
            BuildingState bld;
            bld.id = buildingId;
            bld.type = 0;
            bld.owner = 1;
            bld.cx = 20;
            bld.cy = 8;
            bld.size = 2;
            bld.hp = 500;
            bld.alive = true;
            sc.sim.buildings.push_back(bld);
            for (int y = 8; y < 10; ++y)
                for (int x = 20; x < 22; ++x)
                    sc.sim.grid.blocked[
                        std::size_t(y) * std::size_t(sc.sim.grid.width) +
                        std::size_t(x)] = 1;
            sc.sim.rebuildOccupancy();
            const int given = orderGroupAttackBuilding(
                sc.sim, sc.content, sc.ids, buildingId);
            for (int t = 0; t < 2400; ++t)
                stepSim(sc.sim, sc.content);
            bool slotsOk = true;
            bool groupOk = true;
            bool backInRange = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || !u->alive || u->formationSlotX < 0 ||
                    u->formationSlotY < 0) {
                    slotsOk = false;
                    continue;
                }
                if (!u->groupMove || !u->formationHold || u->squadId < 0)
                    groupOk = false;
            }
            for (int id : sc.back) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u || u->formationSlotX < 0 || u->formationSlotY < 0) {
                    backInRange = false;
                    continue;
                }
                const int x0 = bld.cx - 1;
                const int y0 = bld.cy - 1;
                const int x1 = (bld.size >= 3) ? (bld.cx + 1) : bld.cx;
                const int y1 = (bld.size >= 3) ? (bld.cy + 1) : bld.cy;
                const int dx = (u->formationSlotX < x0)
                                   ? (x0 - u->formationSlotX)
                                   : (u->formationSlotX > x1
                                          ? (u->formationSlotX - x1)
                                          : 0);
                const int dy = (u->formationSlotY < y0)
                                   ? (y0 - u->formationSlotY)
                                   : (u->formationSlotY > y1
                                          ? (u->formationSlotY - y1)
                                          : 0);
                if (std::max(dx, dy) >
                    attackRangeCells(sc.content, u->type))
                    backInRange = false;
            }
            const BuildingState* after = sc.sim.findBuilding(buildingId);
            const bool damaged = after && after->hp < 500;
            const bool unique = uniqueCells(sc.sim, sc.ids);
            runner.check("атака здания: отряд стянулся и бьёт",
                         given == int(sc.ids.size()) && slotsOk &&
                             groupOk && backInRange && damaged && unique);
        };
        runAttackBuilding();

        // 71.8. Временный стоящий союзник в одноклеточном коридоре: отряд
        // один раз смещает подход и не возвращается к исходной точке.
        auto runTemporaryAlly = [&]() {
            Scenario sc = build(false, 1, false);
            const int allyId = sc.sim.nextUnitId++;
            UnitState ally;
            ally.id = allyId;
            ally.type = 4;
            ally.owner = 0;
            ally.x = 25 * kCellUnits + kCellUnits / 2;
            ally.y = 10 * kCellUnits + kCellUnits / 2;
            ally.hp = 500;
            ally.alive = true;
            sc.sim.units.push_back(ally);
            sc.sim.rebuildOccupancy();
            orderGroupMove(sc.sim, sc.content, sc.ids, 50, 10);
            for (int t = 0; t < 200; ++t) stepSim(sc.sim, sc.content);
            int anchorX = -1;
            for (int id : sc.ids)
                if (const UnitState* u = sc.sim.findUnit(id))
                    if (u->formationAnchorX >= 0) {
                        anchorX = u->formationAnchorX;
                        break;
                    }
            const bool shifted = anchorX >= 0 && anchorX < 25;
            if (UnitState* a = sc.sim.findUnit(allyId)) a->alive = false;
            for (int t = 0; t < 200; ++t) stepSim(sc.sim, sc.content);
            int anchorAfter = -1;
            for (int id : sc.ids)
                if (const UnitState* u = sc.sim.findUnit(id))
                    if (u->formationAnchorX >= 0) {
                        anchorAfter = u->formationAnchorX;
                        break;
                    }
            runner.check("временный союзник: подход смещён и не восстановлен",
                         shifted && anchorAfter == anchorX);
        };
        runTemporaryAlly();

        // 71.9. «Идти» без реакции: враг не фиксирует строй, отряд обходит
        // его и продолжает движение к точке.
        auto runMoveOnly = [&]() {
            Scenario sc = build(true, 1, false);
            const int foeId = sc.sim.nextUnitId++;
            UnitState foe;
            foe.id = foeId;
            foe.type = 13;
            foe.owner = 1;
            foe.x = 20 * kCellUnits + kCellUnits / 2;
            foe.y = 8 * kCellUnits + kCellUnits / 2;
            foe.hp = 5000;
            foe.alive = true;
            foe.stance = UnitStance::Hold;
            sc.sim.units.push_back(foe);
            for (int id : sc.ids)
                if (UnitState* u = sc.sim.findUnit(id)) {
                    u->stance = UnitStance::MoveOnly;
                    u->revertMoveOnlyOnArrive = false;
                }
            sc.sim.rebuildOccupancy();
            orderGroupMove(sc.sim, sc.content, sc.ids, 26, 8);
            for (int t = 0; t < 1200; ++t) stepSim(sc.sim, sc.content);
            bool noTarget = true;
            bool groupOk = true;
            for (int id : sc.ids) {
                const UnitState* u = sc.sim.findUnit(id);
                if (!u) continue;
                if (u->targetId >= 0 || u->targetBuildingId >= 0)
                    noTarget = false;
                if (!u->alive || !u->groupMove) groupOk = false;
            }
            const UnitState* foeAfter = sc.sim.findUnit(foeId);
            const double x = avgX(sc.sim, sc.ids);
            runner.check("режим «идти»: враг игнорируется, отряд дошёл",
                         noTarget && groupOk && foeAfter &&
                             foeAfter->hp == 5000 && x > 20.0);
        };
        runMoveOnly();

        // 71.9a. Синхронизация скорости: по умолчанию выключена, при
        // включении быстрые юниты не отрываются от медленных.
        auto runSpeedSync = [&]() {
            Scenario off = build(false, 1, false);
            Scenario on = build(false, 1, false);
            on.sim.squadSpeedSync = true;
            on.sim.squadMaxStretch = 6;
            orderGroupMove(off.sim, off.content, off.ids, 50, 10);
            orderGroupMove(on.sim, on.content, on.ids, 50, 10);
            for (int t = 0; t < 60; ++t) {
                stepSim(off.sim, off.content);
                stepSim(on.sim, on.content);
            }
            const double xOff = avgX(off.sim, off.ids);
            const double xOn = avgX(on.sim, on.ids);
            runner.check("группа: синхронизация скорости замедляет марш",
                         xOn < xOff);
            // «Идти» исключён из синхронизации: движение не меняется.
            Scenario offMove = build(false, 1, false);
            Scenario onMove = build(false, 1, false);
            onMove.sim.squadSpeedSync = true;
            onMove.sim.squadMaxStretch = 6;
            for (int id : offMove.ids)
                if (UnitState* u = offMove.sim.findUnit(id))
                    u->stance = UnitStance::MoveOnly;
            for (int id : onMove.ids)
                if (UnitState* u = onMove.sim.findUnit(id))
                    u->stance = UnitStance::MoveOnly;
            orderGroupMove(offMove.sim, offMove.content, offMove.ids, 50, 10);
            orderGroupMove(onMove.sim, onMove.content, onMove.ids, 50, 10);
            for (int t = 0; t < 40; ++t) {
                stepSim(offMove.sim, offMove.content);
                stepSim(onMove.sim, onMove.content);
            }
            runner.check("группа: синхронизация не действует в режиме «идти»",
                         std::abs(avgX(offMove.sim, offMove.ids) -
                                  avgX(onMove.sim, onMove.ids)) < 0.01);
        };
        runSpeedSync();

        // 71.9b. Yielding: пехотинец выше приоритетом, чем катапульта,
        // проходит вперёд в одноклеточном коридоре.
        auto runYielding = [&]() {
            Scenario sc = build(false, 1, false);
            sc.sim.units.clear();
            sc.sim.buildings.clear();
            auto add = [&](int type, int cx, int hp) {
                UnitState u;
                u.id = sc.sim.nextUnitId++;
                u.type = type;
                u.owner = 0;
                u.x = cx * kCellUnits + kCellUnits / 2;
                u.y = 10 * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.alive = true;
                sc.sim.units.push_back(u);
                return u.id;
            };
            const int cat = add(7, 10, 200);
            const int melee = add(4, 8, 500);
            sc.sim.rebuildOccupancy();
            orderGroupMove(sc.sim, sc.content, {cat}, 30, 10);
            orderGroupMove(sc.sim, sc.content, {melee}, 32, 10);
            for (int t = 0; t < 120; ++t) stepSim(sc.sim, sc.content);
            const UnitState* c = sc.sim.findUnit(cat);
            const UnitState* m = sc.sim.findUnit(melee);
            runner.check("yielding: ближний обгоняет катапульту в проходе",
                         c && m && m->x / kCellUnits > c->x / kCellUnits);
        };
        runYielding();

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
        // 71.11. Диагональные углы зданий 2x2 и 3x3 поражаются из текущей
        // клетки, без перестановки в назначенный слот.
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
}

}  // namespace br
