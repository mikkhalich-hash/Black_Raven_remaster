#include "game/core_tests_internal.h"
#include "game/test_temp.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/sim.h"
#include "core/sim_internal.h"
#include "core/building_access.h"
#include "core/group.h"
#include "data/savegame.h"
#include "render/world_view.h"
#include "ui/debug_menu.h"
#include "ui/hud.h"

namespace br {

void runCoreProductionTests(Content& content, std::uint32_t simSeed,
                             CoreTestRunner& runner) {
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
            runner.check("orderMove в заблокированную зону идёт к ближайшей клетке",
                         accepted);
            runner.check("новая достижимая цель сбрасывает старую очередь waypoints",
                         u && u->waypoints.empty());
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

    // 66. Стройка: оплата в момент закладки стройматериалов; уход
    // строителя не отменяет уже заложенную площадку и не возвращает ресурсы.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 24;
        flat.map.tiles.assign(24 * 24, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        int hutId = -1;
        const BuildingInfo* hut = nullptr;
        for (const BuildingInfo& bi : flat.rules.buildings) {
            if (bi.key == "hut") {
                hutId = bi.id;
                hut = &bi;
                break;
            }
        }
        runner.check("стройка: изба найдена для проверки перенаправления",
                     hutId >= 0 && hut);
        if (hut) {
            // Дорога у площадки (центр 12,12, изба 2x2).
            auto resetMap = [&]() {
                flat.map.tiles.assign(24 * 24, 1);
                flat.map.tiles[11 * 24 + 13] = 7;
                flat.map.units.clear();
                flat.buildings.clear();
            };
            resetMap();
            auto makeSim = [&]() {
                SimState s = initSim(flat, simSeed);
                s.units.clear();
                s.buildings.clear();
                s.aiEnabled = 0;
                s.playerSide = 0;
                s.pools[0].add(0, flat.resources.moneyIndex, 2000);
                s.pools[0].add(0, flat.resources.woodIndex, 2000);
                s.rebuildOccupancy();
                return s;
            };
            auto addWorker = [&](SimState& s, int x, int y) {
                UnitState w;
                w.id = s.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.hp = 100;
                w.alive = true;
                w.action = UnitAction::Idle;
                w.x = x * kCellUnits + kCellUnits / 2;
                w.y = y * kCellUnits + kCellUnits / 2;
                s.units.push_back(w);
                s.rebuildOccupancy();
                return w.id;
            };
            const int moneyIdx = flat.resources.moneyIndex;
            const int woodIdx = flat.resources.woodIndex;

            // 66а. Один крестьянин, перенаправление до подхода: оплаты ещё
            // не было, поэтому и возвращать нечего.
            {
                SimState s = makeSim();
                const int workerId = addWorker(s, 4, 12);
                const int moneyBefore = s.pools[0].amount(0, moneyIdx);
                const int woodBefore = s.pools[0].amount(0, woodIdx);
                const bool ordered =
                    orderBuild(s, flat, workerId, hutId, 12, 12);
                const UnitState* wOrdered = s.findUnit(workerId);
                runner.check("стройка: приказ до подхода не списывает деньги и лес",
                             ordered && wOrdered &&
                                 wOrdered->buildType == hutId &&
                                 wOrdered->buildCostPending &&
                                 s.buildings.empty() &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
                const bool moved =
                    orderMove(s, workerId, 4, 20, true, &flat);
                const UnitState* w = s.findUnit(workerId);
                runner.check("стройка: перенаправление до подхода не меняет ресурсы",
                             moved && s.buildings.empty() && w &&
                                 w->buildType < 0 && w->buildId < 0 &&
                                 !w->buildCostPending &&
                                 w->buildSiteX < 0 && w->buildSiteY < 0 &&
                                 w->targetX == 4 && w->targetY == 20 &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
                const bool movedAgain =
                    orderMove(s, workerId, 5, 20, true, &flat);
                runner.check("стройка: повторное перенаправление не меняет ресурсы",
                             movedAgain &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
            }

            // 66б. Групповой приказ до подхода тоже не списывает ресурсы.
            {
                SimState s = makeSim();
                const int workerId = addWorker(s, 4, 12);
                const int moneyBefore = s.pools[0].amount(0, moneyIdx);
                const int woodBefore = s.pools[0].amount(0, woodIdx);
                const bool ordered =
                    orderBuild(s, flat, workerId, hutId, 12, 12);
                const int given =
                    orderGroupMove(s, flat, {workerId}, 4, 20);
                const UnitState* w = s.findUnit(workerId);
                runner.check("стройка: групповой приказ до подхода не списывает ресурсы",
                             ordered && given == 1 && w && w->buildType < 0 &&
                                 !w->buildCostPending &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
            }

            // 66в. Основной и помощник заказали стройку до подхода. Основной
            // уходит — помощник принимает заказ и оплачивает его при закладке.
            {
                resetMap();
                SimState s = makeSim();
                const int mainId = addWorker(s, 4, 12);
                const int helperId = addWorker(s, 5, 12);
                const int moneyBefore = s.pools[0].amount(0, moneyIdx);
                const int woodBefore = s.pools[0].amount(0, woodIdx);
                const bool mainOrdered =
                    orderBuild(s, flat, mainId, hutId, 12, 12);
                const bool helperOrdered =
                    orderBuild(s, flat, helperId, hutId, 12, 12);
                const UnitState* mainOrderedW = s.findUnit(mainId);
                const UnitState* helperOrderedW = s.findUnit(helperId);
                runner.check("стройка: основной и помощник до подхода приняли приказ без оплаты",
                             mainOrdered && helperOrdered &&
                                 mainOrderedW && mainOrderedW->buildCostPending &&
                                 helperOrderedW && helperOrderedW->buildCostPending &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
                const bool moved =
                    orderMove(s, mainId, 4, 20, true, &flat);
                const UnitState* mainW = s.findUnit(mainId);
                const UnitState* helperW = s.findUnit(helperId);
                runner.check("стройка: уход основного передал заказ помощнику до оплаты",
                             moved && mainW && mainW->buildType < 0 &&
                                 !mainW->buildCostPending &&
                                 helperW && helperW->buildType == hutId &&
                                 helperW->buildId < 0 &&
                                 helperW->buildSiteX == 12 &&
                                 helperW->buildSiteY == 12 &&
                                 helperW->buildCostPending &&
                                 s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == woodBefore);
                bool built = false;
                for (int t = 0; t < 5000 && !built; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    for (const BuildingState& b : s.buildings) {
                        if (b.alive && b.owner == 0 && b.type == hutId &&
                            b.buildProgress == 0) {
                            built = true;
                            break;
                        }
                    }
                }
                // В тик достижения нуля рабочий ещё держит Build; очистка
                // заказа происходит на следующем тике (как в updateBuild).
                if (built) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                }
                const UnitState* helperAfter = s.findUnit(helperId);
                runner.check("стройка: заказ, переданный помощнику, достроен с одной оплатой",
                             built &&
                                 s.pools[0].amount(0, moneyIdx) ==
                                     moneyBefore - hut->costMoney &&
                                 s.pools[0].amount(0, woodIdx) ==
                                     woodBefore - hut->costWood &&
                                 helperAfter && helperAfter->buildType < 0 &&
                                 !helperAfter->buildCostPending);
            }

            // 66г. К приходу на площадку не хватает леса: площадка не
            // создаётся, рабочий останавливается, деньги не списываются.
            {
                resetMap();
                SimState s = makeSim();
                const int workerId = addWorker(s, 10, 12);
                const int moneyBefore = s.pools[0].amount(0, moneyIdx);
                const int woodBefore = s.pools[0].amount(0, woodIdx);
                const bool ordered =
                    orderBuild(s, flat, workerId, hutId, 12, 12);
                const std::pair<int, int> drainWood[1] = {
                    {woodIdx, woodBefore}};
                const bool drained =
                    s.pools[0].spend(0, drainWood) == SpendResult::Ok;
                bool stopped = false;
                for (int t = 0; t < 200 && !stopped; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    const UnitState* cur = s.findUnit(workerId);
                    if (cur && cur->buildType < 0) stopped = true;
                }
                const UnitState* w = s.findUnit(workerId);
                runner.check("стройка: при нехватке леса на подходе рабочий остановился без площадки",
                             ordered && drained && stopped &&
                                 s.buildings.empty() && w &&
                                 w->action == UnitAction::Idle &&
                                 w->buildType < 0 && w->buildId < 0 &&
                                 w->buildSiteX < 0 && w->buildSiteY < 0 &&
                                 !w->buildCostPending);
                runner.check("стройка: неудачная закладка не списала деньги и не вернула лес",
                             s.pools[0].amount(0, moneyIdx) == moneyBefore &&
                                 s.pools[0].amount(0, woodIdx) == 0);
            }

            // 66д. Материалы уже заложены, последний строитель уходит:
            // площадка и списанные ресурсы остаются, другой крестьянин
            // достраивает её без второй оплаты.
            {
                resetMap();
                SimState s = makeSim();
                const int workerId = addWorker(s, 10, 12);
                const int moneyBefore = s.pools[0].amount(0, moneyIdx);
                const int woodBefore = s.pools[0].amount(0, woodIdx);
                const bool ordered =
                    orderBuild(s, flat, workerId, hutId, 12, 12);
                int siteId = -1;
                for (int t = 0; t < 120 && siteId < 0; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    for (const BuildingState& b : s.buildings)
                        if (b.alive && b.owner == 0 &&
                            b.buildProgress > 0)
                            siteId = b.id;
                }
                const BuildingState* siteBefore = s.findBuilding(siteId);
                const int progressBefore =
                    siteBefore ? siteBefore->buildProgress : -1;
                const int moneyPaid = s.pools[0].amount(0, moneyIdx);
                const int woodPaid = s.pools[0].amount(0, woodIdx);
                const UnitState* workerBefore = s.findUnit(workerId);
                runner.check("стройка: стоимость списана один раз при закладке площадки",
                             ordered && siteBefore && siteBefore->alive &&
                                 progressBefore > 0 &&
                                 moneyPaid == moneyBefore - hut->costMoney &&
                                 woodPaid == woodBefore - hut->costWood &&
                                 workerBefore &&
                                 workerBefore->buildId == siteId &&
                                 !workerBefore->buildCostPending);
                const bool moved =
                    orderMove(s, workerId, 4, 20, true, &flat);
                const BuildingState* site = s.findBuilding(siteId);
                const UnitState* w = s.findUnit(workerId);
                runner.check("стройка: уход последнего строителя оставил площадку и не вернул ресурсы",
                             moved && site && site->alive && !site->canceled &&
                                 site->buildProgress == progressBefore &&
                                 s.pools[0].amount(0, moneyIdx) == moneyPaid &&
                                 s.pools[0].amount(0, woodIdx) == woodPaid &&
                                 w && w->buildType < 0 && w->buildId < 0 &&
                                 !w->buildCostPending);
                for (int t = 0; t < 25; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                }
                const BuildingState* siteStill = s.findBuilding(siteId);
                runner.check("стройка: оставленная площадка сохраняется без строителя",
                             siteStill && siteStill->alive &&
                                 !siteStill->canceled &&
                                 siteStill->buildProgress == progressBefore &&
                                 s.pools[0].amount(0, moneyIdx) == moneyPaid &&
                                 s.pools[0].amount(0, woodIdx) == woodPaid);
                const int secondId = addWorker(s, 10, 11);
                std::string why;
                const bool resumed =
                    orderRepair(s, flat, secondId, siteId, &why);
                const UnitState* w2 = s.findUnit(secondId);
                runner.check("стройка: другой крестьянин принял оставленную площадку",
                             resumed && w2 && w2->buildType == hutId &&
                                 w2->buildId == siteId &&
                                 w2->buildTicksLeft == progressBefore);
                bool built = false;
                for (int t = 0; t < 5000 && !built; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    const BuildingState* cur = s.findBuilding(siteId);
                    if (cur && cur->alive && cur->buildProgress == 0)
                        built = true;
                }
                if (built) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                }
                const BuildingState* siteAfter = s.findBuilding(siteId);
                const UnitState* w2After = s.findUnit(secondId);
                runner.check("стройка: оставленную площадку достроил другой крестьянин без второй оплаты",
                             built && siteAfter && siteAfter->alive &&
                                 s.pools[0].amount(0, moneyIdx) == moneyPaid &&
                                 s.pools[0].amount(0, woodIdx) == woodPaid &&
                                 w2After && w2After->buildType < 0 &&
                                 !w2After->buildCostPending);
            }
        }
    }

    // 67. 2×2-здания: дистанция стройки/ремонта/доступа считается от
    // блока (footprint), а не от якоря. Рабочий через клетку не строит,
    // а подходит вплотную со всех четырёх сторон.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 24;
        flat.map.tiles.assign(24 * 24, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        int hutId = -1;
        const BuildingInfo* hut = nullptr;
        for (const BuildingInfo& bi : flat.rules.buildings) {
            if (bi.key == "hut") {
                hutId = bi.id;
                hut = &bi;
                break;
            }
        }
        runner.check("стройка: изба найдена для проверки дистанции 2×2",
                     hutId >= 0 && hut);
        if (hut) {
            // Изба в (12,12): footprint (11..12, 11..12).
            auto resetMap = [&]() {
                flat.map.tiles.assign(24 * 24, 1);
                flat.map.tiles[11 * 24 + 13] = 7;  // дорога у площадки
                flat.map.units.clear();
                flat.buildings.clear();
            };
            resetMap();
            auto makeSim = [&]() {
                SimState s = initSim(flat, simSeed);
                s.units.clear();
                s.buildings.clear();
                s.aiEnabled = 0;
                s.playerSide = 0;
                s.pools[0].add(0, flat.resources.moneyIndex, 2000);
                s.pools[0].add(0, flat.resources.woodIndex, 2000);
                s.rebuildOccupancy();
                return s;
            };
            auto addWorker = [&](SimState& s, int x, int y) {
                UnitState w;
                w.id = s.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.hp = 100;
                w.alive = true;
                w.action = UnitAction::Idle;
                w.x = x * kCellUnits + kCellUnits / 2;
                w.y = y * kCellUnits + kCellUnits / 2;
                s.units.push_back(w);
                s.rebuildOccupancy();
                return w.id;
            };

            // 67а. Геометрия: вплотную = дистанция 1 до блока, через
            // клетку = 2, якорь (12,12) сам внутри блока; для 3×3
            // прежнее кольцо r=2 от центра не меняется.
            runner.check(
                "стройка: дистанция до 2×2-блока считается от footprint",
                buildingFootprintDistance(12, 12, 2, 13, 12) == 1 &&
                    buildingFootprintDistance(12, 12, 2, 14, 12) == 2 &&
                    buildingFootprintDistance(12, 12, 2, 12, 13) == 1 &&
                    buildingFootprintDistance(12, 12, 2, 12, 14) == 2 &&
                    buildingFootprintDistance(12, 12, 2, 11, 11) == 0 &&
                    buildingFootprintDistance(12, 12, 3, 14, 12) == 1 &&
                    buildingFootprintDistance(12, 12, 3, 15, 12) == 2);

            // 67б. Кольцо подхода с востока и юга — соседние клетки блока.
            {
                SimState s = makeSim();
                BuildingState site;
                site.alive = true;
                site.cx = 12;
                site.cy = 12;
                site.size = 2;
                BuildingAccess acc;
                const int eastId = addWorker(s, 14, 12);
                const bool east =
                    findBuildingAccess(s, site, eastId,
                                       BuildingUse::Construction, nullptr, false,
                                       0, -1, -1, acc) &&
                    buildingFootprintDistance(12, 12, 2, acc.x, acc.y) == 1;
                s.units.clear();
                s.rebuildOccupancy();
                const int southId = addWorker(s, 12, 14);
                const bool south =
                    findBuildingAccess(s, site, southId,
                                       BuildingUse::Construction, nullptr, false,
                                       0, -1, -1, acc) &&
                    buildingFootprintDistance(12, 12, 2, acc.x, acc.y) == 1;
                runner.check(
                    "доступ: к 2×2 с востока и юга — клетка вплотную",
                    east && south);
            }

            // 67в. Стройка избы с клетки «через одну» с каждой стороны:
            // здание закладывается только когда рабочий уже вплотную.
            const int gaps[4][2] = {
                {14, 11},  // восток
                {9, 11},   // запад
                {11, 9},   // север
                {11, 14},  // юг
            };
            bool allAdjacent = true;
            bool allBuilt = true;
            for (int i = 0; i < 4; ++i) {
                resetMap();
                SimState s = makeSim();
                const int wid = addWorker(s, gaps[i][0], gaps[i][1]);
                const bool ordered = orderBuild(s, flat, wid, hutId, 12, 12);
                bool started = false;
                int firstTick = -1;
                bool adjacentAtStart = false;
                for (int t = 0; t < 1200 && !started; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    if (!s.buildings.empty()) {
                        const UnitState* w = s.findUnit(wid);
                        adjacentAtStart =
                            w && buildingFootprintDistance(
                                     12, 12, 2, w->x / kCellUnits,
                                     w->y / kCellUnits) == 1;
                        started = true;
                        firstTick = t;
                    }
                }
                bool finished = false;
                for (int t = firstTick + 1; started && t < 1200; ++t) {
                    stepSim(s, flat);
                    applyNewBuildings(s, flat);
                    if (!s.buildings.empty() &&
                        s.buildings.back().buildProgress == 0) {
                        finished = true;
                        break;
                    }
                }
                if (!ordered || !started || !adjacentAtStart) allAdjacent = false;
                if (!finished) allBuilt = false;
            }
            runner.check(
                "стройка: изба с клетки через одну — рабочий подходит вплотную",
                allAdjacent);
            runner.check("стройка: изба, начатая с клетки через одну, достроена",
                         allBuilt);

            // 67г. Ремонт готовой избы: с клетки через клетку с востока
            // рабочий сначала подходит к блоку, и HP растёт уже вплотную.
            {
                resetMap();
                SimState s = makeSim();
                BuildingState h;
                h.id = s.nextBuildingId++;
                h.type = hutId;
                h.owner = 0;
                h.cx = 12;
                h.cy = 12;
                h.size = 2;
                h.hp = hut->health - 40;
                h.buildProgress = 0;
                h.alive = true;
                s.buildings.push_back(h);
                for (int y = 11; y <= 12; ++y)
                    for (int x = 11; x <= 12; ++x)
                        s.grid.blocked[std::size_t(y) * 24 +
                                       std::size_t(x)] = 1;
                s.pools[0].add(0, flat.resources.moneyIndex, 2000);
                s.pools[0].add(0, flat.resources.woodIndex, 2000);
                const int wid = addWorker(s, 14, 11);
                const bool ordered = orderRepair(s, flat, wid, h.id);
                const int hpBefore = h.hp;
                bool repairedAdjacent = false;
                for (int t = 0; t < 400; ++t) {
                    stepSim(s, flat);
                    const BuildingState* b = s.findBuilding(h.id);
                    const UnitState* w = s.findUnit(wid);
                    if (b && b->hp > hpBefore) {
                        repairedAdjacent =
                            w && buildingFootprintDistance(
                                     12, 12, 2, w->x / kCellUnits,
                                     w->y / kCellUnits) == 1;
                        break;
                    }
                }
                runner.check(
                    "ремонт: изба с клетки через одну чинится только вплотную",
                    ordered && repairedAdjacent);
            }
        }
    }
}

}  // namespace br
