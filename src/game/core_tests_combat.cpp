#include "game/core_tests_internal.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/group.h"
#include "core/path.h"
#include "core/sim.h"
#include "core/sim_ai.h"
#include "core/sim_internal.h"
#include "render/world_view.h"
#include "data/game_content.h"
#include "ui/hud.h"
#include "ui/ui_config.h"

namespace br {

void runCoreCombatTests(Content& content, std::uint32_t simSeed,
                        CoreTestRunner& runner) {
    // 8. HELPme и ZAMENA.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        UnitState* guard = nullptr;
        UnitState* recruit = nullptr;
        int attacker = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == 0 && attacker < 0) attacker = u.id;
            if (u.owner == 1 && u.type == 13) {
                if (!guard) guard = &u;
                else if (!recruit) recruit = &u;
            }
        }
        runner.check("ИИ: есть охранник, новобранец и цель",
              guard && recruit && attacker >= 0);
        if (guard && recruit && attacker >= 0) {
            guard->aiRole = AiRole::Guard;
            guard->homeX = 20;
            guard->homeY = 20;
            guard->x = 20 * kCellUnits;
            guard->y = 20 * kCellUnits;
            recruit->aiRole = AiRole::WaveRecruit;
            recruit->x = 40 * kCellUnits;
            recruit->y = 40 * kCellUnits;
            // levTYP == 1: охрана поднимается в атаку и ставит замену.
            triggerHelpMe(sim, 1, 20, 20, attacker, 6, 1);
            runner.check("ИИ: охранник перешёл в атаку",
                  guard->aiRole == AiRole::Attacker &&
                      guard->targetId == attacker);
            runner.check("ИИ: новобранец занял пост",
                  recruit->aiRole == AiRole::Guard &&
                      recruit->homeX == 20 && recruit->homeY == 20);

            // P3.1: без levTYP охранник остаётся Guard (после боя вернётся
            // домой), подмены на посту нет.
            guard->aiRole = AiRole::Guard;
            guard->targetId = -1;
            guard->targetBuildingId = -1;
            guard->action = UnitAction::Idle;
            recruit->aiRole = AiRole::WaveRecruit;
            recruit->homeX = -1;
            recruit->homeY = -1;
            triggerHelpMe(sim, 1, 20, 20, attacker, 6, 0);
            runner.check("ИИ: без levTYP охрана остаётся на посту",
                  guard->aiRole == AiRole::Guard &&
                      guard->targetId == attacker &&
                      recruit->aiRole == AiRole::WaveRecruit);
        }
    }

    // 12. Своё здание можно атаковать, шахту — нельзя.
    {
        SimState sim = initSim(content, simSeed);
        int ownBuilding = -1;
        int mine = -1;
        for (const BuildingState& b : sim.buildings) {
            if (!b.alive) continue;
            if (b.owner == content.mission.human && ownBuilding < 0)
                ownBuilding = b.id;
            if (b.type == 255) mine = b.id;
        }
        int attacker = -1;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == content.mission.human) {
                attacker = u.id;
                break;
            }
        runner.check("своё здание: есть цель и юнит",
              ownBuilding >= 0 && attacker >= 0);
        if (ownBuilding >= 0 && attacker >= 0)
            runner.check("своё здание: приказ атаки принят",
                  orderAttackBuilding(sim, attacker, ownBuilding));
        if (mine >= 0 && attacker >= 0)
            runner.check("шахта: атака запрещена",
                  !orderAttackBuilding(sim, attacker, mine));
    }

    // 13. Принудительная атака своих — только через force=true.
    {
        SimState sim = initSim(content, simSeed);
        int a = -1;
        int b = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != content.mission.human) continue;
            if (a < 0) {
                u.type = 4;
                a = u.id;
            } else if (b < 0) {
                b = u.id;
                break;
            }
        }
        runner.check("атака: есть два своих юнита", a >= 0 && b >= 0);
        if (a >= 0 && b >= 0) {
            runner.check("атака: без force своих бить нельзя",
                  !orderAttack(sim, a, b, false));
            runner.check("атака: с force=true своих бить можно",
                  orderAttack(sim, a, b, true));
        }
    }

    // 24. Катапульта разрушает частокол в зоне 3x3; проверяем не только
    // распространённый тайл 66, но и другие секции забора (67/68).
    {
        Content catContent = content;
        catContent.map.width = 20;
        catContent.map.height = 20;
        catContent.map.tiles.assign(20 * 20, 1);
        catContent.map.tiles[10 * 20 + 10] = 68;
        catContent.map.tiles[10 * 20 + 11] = 67;

        SimState sim = initSim(catContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState cat;
        cat.id = sim.nextUnitId++;
        cat.type = 7;
        cat.owner = 0;
        cat.x = 6 * kCellUnits + kCellUnits / 2;
        cat.y = 10 * kCellUnits + kCellUnits / 2;
        cat.hp = 200;
        cat.alive = true;
        sim.units.push_back(cat);

        UnitState foe;
        foe.id = sim.nextUnitId++;
        foe.type = 13;
        foe.owner = 1;
        foe.x = 10 * kCellUnits + kCellUnits / 2;
        foe.y = 10 * kCellUnits + kCellUnits / 2;
        foe.hp = 200;
        foe.alive = true;
        foe.inside = true;
        sim.units.push_back(foe);

        orderAttack(sim, cat.id, foe.id);
        for (int t = 0; t < 120; ++t) {
            stepSim(sim, catContent);
            br::applyRazedWalls(sim, catContent);
            if ((catContent.map.tile(10, 10)) == 1) break;
        }

        runner.check("катапульта: частокол в эпицентре разрушен и проходим",
              (catContent.map.tile(10, 10)) == 1 &&
                  sim.grid.free(10, 10));
        runner.check("катапульта: соседняя секция получила 1 удар",
              (catContent.map.tile(11, 10)) == 67 &&
                  !sim.grid.free(11, 10));
    }

    // 25. Огонь катапульты по площади/частоколу (orderAttackArea).
    {
        Content areaContent = content;
        areaContent.map.width = 20;
        areaContent.map.height = 20;
        areaContent.map.tiles.assign(20 * 20, 1);
        areaContent.map.tiles[10 * 20 + 12] = 66;

        SimState sim = initSim(areaContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState cat;
        cat.id = sim.nextUnitId++;
        cat.type = 7;
        cat.owner = 0;
        cat.x = 6 * kCellUnits + kCellUnits / 2;
        cat.y = 10 * kCellUnits + kCellUnits / 2;
        cat.hp = 200;
        cat.alive = true;
        sim.units.push_back(cat);

        const bool ordered = orderAttackArea(sim, areaContent, cat.id, 12, 10);
        runner.check("катапульта: приказ огня по клетке (12,10) принят", ordered);

        for (int t = 0; t < 120; ++t) {
            stepSim(sim, areaContent);
            br::applyRazedWalls(sim, areaContent);
            if ((areaContent.map.tile(12, 10)) == 1) break;
        }

        runner.check("катапульта: частокол снесён огнём по площади",
              (areaContent.map.tile(12, 10)) == 1 &&
                  sim.grid.free(12, 10));
    }

    // 25.1. Сплеш катапульты по зданию задевает соседнего врага.
    {
        Content sc = content;
        sc.map.width = 20;
        sc.map.height = 20;
        sc.map.tiles.assign(20 * 20, 1);
        placeBuildingTiles(sc.map, 78, 2, 10, 10);

        SimState sim = initSim(sc, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        BuildingState bld;
        bld.id = sim.nextBuildingId++;
        bld.type = 0;
        bld.owner = 1;
        bld.cx = 10;
        bld.cy = 10;
        bld.size = 2;
        bld.hp = 500;
        bld.alive = true;
        sim.buildings.push_back(bld);

        UnitState cat;
        cat.id = sim.nextUnitId++;
        cat.type = 7;
        cat.owner = 0;
        cat.x = 6 * kCellUnits + kCellUnits / 2;
        cat.y = 10 * kCellUnits + kCellUnits / 2;
        cat.hp = 200;
        cat.alive = true;
        sim.units.push_back(cat);

        UnitState foe;
        foe.id = sim.nextUnitId++;
        // Не рабочий: рабочий теперь убегает от катапульты, и проверка
        // сплеша по зданию перестала бы видеть его в зоне поражения.
        foe.type = 13;
        foe.owner = 1;
        foe.x = 11 * kCellUnits + kCellUnits / 2;
        foe.y = 10 * kCellUnits + kCellUnits / 2;
        foe.hp = 200;
        foe.alive = true;
        // Стоит на месте: иначе воин погонит катапульту и выйдет из зоны
        // сплеша, а проверка перестанет быть про сплеш.
        foe.stance = UnitStance::Hold;
        sim.units.push_back(foe);

        orderAttackBuilding(sim, cat.id, bld.id);
        for (int t = 0; t < 120; ++t) stepSim(sim, sc);

        const BuildingState* afterB = sim.findBuilding(bld.id);
        const UnitState* afterF = sim.findUnit(foe.id);
        runner.check("катапульта: сплеш по зданию задевает соседнего врага",
                     afterB && afterB->alive && afterB->hp < 500 &&
                         afterF && afterF->hp < 200);
    }

    // 25.1b. Катапульта по зданиям: прямой урон — два слагаемых по ≈19 HP,
    // а площадной/соседний урон считается один раз на здание и с делителем 8.
    {
        const BuildingInfo* hutInfo = content.rules.buildingByKey("hut");
        const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
        if (hutInfo && mainInfo) {
            auto addCatapult = [&](SimState& sim, int cx, int cy) {
                UnitState cat;
                cat.id = sim.nextUnitId++;
                cat.type = 7;
                cat.owner = 0;
                cat.x = cx * kCellUnits + kCellUnits / 2;
                cat.y = cy * kCellUnits + kCellUnits / 2;
                cat.hp = 200;
                cat.alive = true;
                sim.units.push_back(cat);
                return cat.id;
            };
            auto addBuilding = [&](SimState& sim, const BuildingInfo& info,
                                   int cx, int cy, int hp) {
                BuildingState b;
                b.id = sim.nextBuildingId++;
                b.type = info.id;
                b.owner = 1;
                b.cx = cx;
                b.cy = cy;
                b.size = info.size;
                b.hp = hp;
                b.alive = true;
                sim.buildings.push_back(b);
                return b.id;
            };
            auto freshContent = [&]() {
                Content c = content;
                c.map.width = 20;
                c.map.height = 20;
                c.map.tiles.assign(20 * 20, 1);
                return c;
            };

            {
                Content c = freshContent();
                placeBuildingTiles(c.map, 78, hutInfo->size, 12, 12);
                SimState sim = initSim(c, simSeed);
                sim.units.clear();
                sim.buildings.clear();
                sim.aiEnabled = 0;
                const int bld = addBuilding(sim, *hutInfo, 12, 12,
                                            hutInfo->health);
                const int cat = addCatapult(sim, 6, 12);
                sim.rebuildOccupancy();
                orderAttackBuilding(sim, cat, bld);
                const int before = hutInfo->health;
                for (int t = 0; t < 240; ++t) {
                    stepSim(sim, c);
                    const BuildingState* b = sim.findBuilding(bld);
                    if (!b || b->hp != before) break;
                }
                const BuildingState* after = sim.findBuilding(bld);
                const int dealt = before - (after ? after->hp : 0);
                runner.check("катапульта: прямое попадание в избу снимает 18–20 HP и не убивает её",
                             after && after->alive && dealt >= 18 &&
                                 dealt <= 20);
            }

            {
                Content c = freshContent();
                placeBuildingTiles(c.map, 78, mainInfo->size, 12, 12);
                SimState sim = initSim(c, simSeed);
                sim.units.clear();
                sim.buildings.clear();
                sim.aiEnabled = 0;
                const int bld = addBuilding(sim, *mainInfo, 12, 12,
                                            mainInfo->health);
                const int cat = addCatapult(sim, 6, 12);
                sim.rebuildOccupancy();
                const int before = mainInfo->health;
                const bool ordered =
                    orderAttackArea(sim, c, cat, 14, 12, true);
                for (int t = 0; t < 300 && ordered; ++t) {
                    stepSim(sim, c);
                    const BuildingState* b = sim.findBuilding(bld);
                    if (!b || b->hp != before) break;
                }
                const BuildingState* after = sim.findBuilding(bld);
                const int dealt = before - (after ? after->hp : 0);
                runner.check("катапульта: огонь по площади рядом с главным домом бьёт его один раз на 9–10 HP",
                             ordered && after && after->alive &&
                                 dealt >= 9 && dealt <= 10);
            }

            {
                Content c = freshContent();
                placeBuildingTiles(c.map, 78, hutInfo->size, 12, 12);
                placeBuildingTiles(c.map, 78, mainInfo->size, 14, 13);
                SimState sim = initSim(c, simSeed);
                sim.units.clear();
                sim.buildings.clear();
                sim.aiEnabled = 0;
                const int primary = addBuilding(sim, *hutInfo, 12, 12,
                                                hutInfo->health);
                const int neighbour = addBuilding(sim, *mainInfo, 14, 13,
                                                  mainInfo->health);
                const int cat = addCatapult(sim, 6, 12);
                sim.rebuildOccupancy();
                orderAttackBuilding(sim, cat, primary);
                const int primaryBefore = hutInfo->health;
                const int neighbourBefore = mainInfo->health;
                for (int t = 0; t < 240; ++t) {
                    stepSim(sim, c);
                    const BuildingState* b = sim.findBuilding(primary);
                    if (!b || b->hp != primaryBefore) break;
                }
                const BuildingState* bp = sim.findBuilding(primary);
                const BuildingState* bn = sim.findBuilding(neighbour);
                const int primaryDealt =
                    primaryBefore - (bp ? bp->hp : 0);
                const int neighbourDealt =
                    neighbourBefore - (bn ? bn->hp : 0);
                runner.check("катапульта: соседнее здание при сплеше получает один удар 2–3 HP",
                             bp && bp->alive && primaryDealt >= 18 &&
                                 primaryDealt <= 20 && bn && bn->alive &&
                                 neighbourDealt >= 2 &&
                                 neighbourDealt <= 3);
            }
        }
    }

    // 25.1a. Рабочий убегает от врага и прячется за своим бойцом.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 0;
        sim.units.clear();
        sim.buildings.clear();

        int cx = -1;
        int cy = -1;
        for (int y = 6; y < sim.grid.height - 8 && cx < 0; ++y) {
            for (int x = 6; x < sim.grid.width - 8; ++x) {
                bool free = true;
                for (int dy = -3; dy <= 3 && free; ++dy)
                    for (int dx = -2; dx <= 2; ++dx)
                        if (!sim.grid.free(x + dx, y + dy)) {
                            free = false;
                            break;
                        }
                if (free) {
                    cx = x;
                    cy = y;
                    break;
                }
            }
        }
        runner.check("паника рабочего: найдено свободное место", cx >= 0);
        if (cx >= 0) {
            UnitState worker;
            worker.id = sim.nextUnitId++;
            worker.type = 0;
            worker.owner = 0;
            worker.x = cx * kCellUnits + kCellUnits / 2;
            worker.y = cy * kCellUnits + kCellUnits / 2;
            worker.hp = 50;
            worker.alive = true;
            const int workerId = worker.id;

            UnitState ally;
            ally.id = sim.nextUnitId++;
            ally.type = 4;
            ally.owner = 0;
            ally.x = worker.x;
            ally.y = (cy - 2) * kCellUnits + kCellUnits / 2;
            ally.hp = 70;
            ally.alive = true;

            UnitState foe;
            foe.id = sim.nextUnitId++;
            foe.type = 13;
            foe.owner = 1;
            foe.x = worker.x;
            foe.y = (cy + 3) * kCellUnits + kCellUnits / 2;
            foe.hp = 70;
            foe.alive = true;

            sim.units.push_back(worker);
            sim.units.push_back(ally);
            sim.units.push_back(foe);
            sim.rebuildOccupancy();

            for (int t = 0; t < 4; ++t) stepSim(sim, content);
            const UnitState* w = sim.findUnit(workerId);
            const bool fleeing = w && w->action == UnitAction::Move &&
                                 w->targetId < 0 && w->targetX >= 0 &&
                                 w->targetY >= 0;
            const int enemyY = cy + 3;
            const bool behind = fleeing &&
                                std::abs(w->targetY - cy) >= 1 &&
                                w->targetY < cy &&
                                std::abs(w->targetY - enemyY) >
                                    std::abs((cy - 2) - enemyY);
            runner.check("паника рабочего: убегает, а не атакует", fleeing);
            runner.check("паника рабочего: цель за спиной союзника", behind);

            // Явный приказ атаки рабочий выполняет: 1 урона за удар
            // (у мечника 3, то есть ближайшее целое к 40%). Это намеренное
            // отступление порта от оригинала (там FORCE рабочих = 0);
            // автоатаки у рабочего по-прежнему нет.
            if (UnitState* w = sim.findUnit(workerId)) {
                w->action = UnitAction::Idle;
                w->targetId = -1;
                w->targetBuildingId = -1;
                w->hp = 500;
                w->x = cx * kCellUnits + kCellUnits / 2;
                w->y = cy * kCellUnits + kCellUnits / 2;
            }
            UnitState* foeNow = sim.findUnit(foe.id);
            if (foeNow) {
                foeNow->x = (cx + 1) * kCellUnits + kCellUnits / 2;
                foeNow->y = cy * kCellUnits + kCellUnits / 2;
                foeNow->hp = 200;
                foeNow->stance = UnitStance::Hold;
                sim.rebuildOccupancy();
                const bool ordered = orderAttack(sim, workerId, foeNow->id);
                for (int t = 0; t < 30; ++t) stepSim(sim, content);
                const UnitState* afterFoe = sim.findUnit(foe.id);
                runner.check("рабочий: явный приказ атаки наносит урон",
                             ordered && afterFoe && afterFoe->hp < 200);
            }
        }
    }

    // 25.2. Повторный приказ по той же цели не сбрасывает перезарядку.
    {
        SimState sim = initSim(content, simSeed);
        sim.units.clear();

        UnitState a;
        a.id = sim.nextUnitId++;
        a.type = 4;
        a.owner = 0;
        a.x = 5 * kCellUnits + kCellUnits / 2;
        a.y = 5 * kCellUnits + kCellUnits / 2;
        a.hp = 100;
        a.alive = true;

        UnitState t;
        t.id = sim.nextUnitId++;
        t.type = 4;
        t.owner = 1;
        t.x = 7 * kCellUnits + kCellUnits / 2;
        t.y = 5 * kCellUnits + kCellUnits / 2;
        t.hp = 100;
        t.alive = true;

        UnitState t2 = t;
        t2.id = sim.nextUnitId++;
        sim.units.push_back(a);
        sim.units.push_back(t);
        sim.units.push_back(t2);

        orderAttack(sim, a.id, t.id);
        UnitState* at = sim.findUnit(a.id);
        at->action = UnitAction::Attack;
        at->attackPhase = 1;
        at->attackTicksLeft = 7;

        orderAttack(sim, a.id, t.id);
        const bool kept =
            at->attackPhase == 1 && at->attackTicksLeft == 7;
        orderAttack(sim, a.id, t2.id);
        const bool reset =
            at->attackPhase == 0 && at->attackTicksLeft == 0;

        runner.check("бой: спам приказа по той же цели не сбрасывает удар",
                     kept);
        runner.check("бой: смена цели сбрасывает фазу удара", reset);
    }

    // 39. Каденция ударов воина и наследование бонуса «Клинка» для героев.
    {
        Content cContent = content;
        // Тест каденции не должен зависеть от карты, которую могли изменить
        // предыдущие секции аудита: даём ему ровное проходимое поле.
        cContent.map.width = 32;
        cContent.map.height = 20;
        cContent.map.tiles.assign(32 * 20, 1);
        for (UnitStats& us : cContent.rules.units) {
            if (us.id == 4) {
                us.attack = 3;
                us.strikeTicks = 3;
                us.afterStrikeTicks = 4;
            }
        }
        SimState sim = initSim(cContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState hero;
        hero.id = sim.nextUnitId++;
        hero.type = 22;
        hero.owner = 0;
        hero.alive = true;
        sim.research[0].blade = 2;
        runner.check("бой: безоружный герой (Князь) не получает атаку от Клинка",
              effectiveForce(sim, cContent, hero) == 0);
        for (UnitStats& us : cContent.rules.units)
            if (us.id == 22) us.attack = 8;
        runner.check("бой: вооружённый герой сохраняет базовую силу и бонус Клинка",
              effectiveForce(sim, cContent, hero) >= 10);

        UnitState warrior;
        warrior.id = sim.nextUnitId++;
        warrior.type = 4;
        warrior.owner = 0;
        warrior.x = 5 * kCellUnits + kCellUnits / 2;
        warrior.y = 5 * kCellUnits + kCellUnits / 2;
        warrior.hp = 100;
        warrior.alive = true;
        sim.units.push_back(warrior);

        UnitState dummy;
        dummy.id = sim.nextUnitId++;
        dummy.type = 4;
        dummy.owner = 1;
        dummy.x = 6 * kCellUnits + kCellUnits / 2;
        dummy.y = 5 * kCellUnits + kCellUnits / 2;
        dummy.hp = 500;
        dummy.defense = 0;
        dummy.alive = true;
        sim.units.push_back(dummy);

        orderAttack(sim, warrior.id, dummy.id);
        // S=3, R=4 → оригинальный цикл S+R+2 = 9 тиков; первый удар на
        // тике 5, затем 14 и 23. Раньше тест принимал и период 7, и 8, и 9:
        // проверялся только суммарный урон, а не точное число атак.
        int attackEvents = 0;
        int previousPhase = 0;
        for (int t = 0; t < 28; ++t) {
            stepSim(sim, cContent);
            const UnitState* wNow = sim.findUnit(warrior.id);
            if (wNow && wNow->attackPhase == 2 && previousPhase != 2)
                ++attackEvents;
            if (wNow) previousPhase = wNow->attackPhase;
        }
        const UnitState* dAfter = sim.findUnit(dummy.id);
        runner.check("бой: цикл воина S=3/R=4 — 3 удара за 28 тиков (9 тиков)",
              attackEvents == 3 && dAfter && dAfter->hp < 500);
    }

    // 49б. Отсечение невыданных id и приоритет штурма здания.
    {
        SimState idSim = initSim(content, simSeed);
        runner.check("sim: findUnit/findBuilding отсекают невыданные id",
              idSim.findUnit(-1) == nullptr &&
                  idSim.findUnit(idSim.nextUnitId + 100) == nullptr &&
                  idSim.findBuilding(-1) == nullptr &&
                  idSim.findBuilding(idSim.nextBuildingId + 100) == nullptr);

        SimState siegeSim = initSim(content, simSeed);
        siegeSim.aiEnabled = 1;
        siegeSim.playerSide = 0;
        siegeSim.units.clear();
        siegeSim.buildings.clear();

        BuildingState targetBld;
        targetBld.id = siegeSim.nextBuildingId++;
        targetBld.type = 0;
        targetBld.owner = 0;
        targetBld.cx = 15;
        targetBld.cy = 10;
        targetBld.size = 3;
        targetBld.hp = 200;
        targetBld.alive = true;
        siegeSim.buildings.push_back(targetBld);

        UnitState attacker;
        attacker.id = siegeSim.nextUnitId++;
        attacker.type = 13;
        attacker.owner = 1;
        attacker.x = 8 * kCellUnits + kCellUnits / 2;
        attacker.y = 10 * kCellUnits + kCellUnits / 2;
        attacker.hp = 100;
        attacker.alive = true;
        siegeSim.units.push_back(attacker);

        UnitState passerby;
        passerby.id = siegeSim.nextUnitId++;
        passerby.type = 0;
        passerby.owner = 0;
        passerby.x = 10 * kCellUnits + kCellUnits / 2;
        passerby.y = 11 * kCellUnits + kCellUnits / 2;
        passerby.hp = 50;
        passerby.alive = true;
        siegeSim.units.push_back(passerby);

        orderAttackBuilding(siegeSim, attacker.id, targetBld.id);
        for (int t = 0; t < 15; ++t) stepSim(siegeSim, content);
        const UnitState* attAfter = siegeSim.findUnit(attacker.id);
        runner.check("ИИ: воин на штурме здания не срывается на рабочего",
              attAfter && attAfter->targetBuildingId == targetBld.id &&
                  attAfter->targetId < 0);
    }

    // 50. Гибель рабочего сбрасывает состояние стройки/добычи; viewport.
    {
        SimState ds = initSim(content, simSeed);
        ds.units.clear();
        UnitState w;
        w.id = ds.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 8 * kCellUnits + kCellUnits / 2;
        w.y = 10 * kCellUnits + kCellUnits / 2;
        w.hp = 1;
        w.alive = true;
        w.buildType = 5;
        w.buildId = 7;
        w.buildTicksLeft = 10;
        w.repairBuildingId = 8;
        w.harvestX = 9;
        const int wId = w.id;
        ds.units.push_back(w);
        UnitState killer;
        killer.id = ds.nextUnitId++;
        killer.type = 13;
        killer.owner = 1;
        killer.x = 8 * kCellUnits + kCellUnits / 2;
        killer.y = 9 * kCellUnits + kCellUnits / 2;
        killer.hp = 100;
        killer.alive = true;
        ds.units.push_back(killer);
        ds.rebuildOccupancy();
        orderAttack(ds, killer.id, wId);
        for (int t = 0; t < 100; ++t) {
            stepSim(ds, content);
            const UnitState* cur = ds.findUnit(wId);
            if (cur && !cur->alive) break;
        }
        const UnitState* dead = ds.findUnit(wId);
        runner.check("смерть строителя: поля стройки и добычи сброшены",
              dead && !dead->alive && dead->buildId < 0 &&
                  dead->buildType < 0 && dead->repairBuildingId < 0 &&
                  dead->harvestX < 0 && !dead->inside);

        const SDL_FRect vp = gameViewportRect(kWidth, kHeight);
        runner.check("hud: gameViewportRect согласован с панелью",
              vp.x == 0.0f && vp.y == 0.0f &&
                  vp.w == std::max(64.0f, panelFrame(kWidth, kHeight).x) &&
                  vp.h == std::max(64.0f,
                                   float(kHeight - gUi.bottom.height)));
    }

    // 53. Скорости HvTHs/HvTDs/HvThor: орто, диагональ и неконные юниты.
    {
        Content spdContent = content;
        spdContent.map.width = 16;
        spdContent.map.height = 16;
        spdContent.map.tiles.assign(16 * 16, 1);

        SimState sim = initSim(spdContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        auto makeUnit = [&](int type, int owner) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.alive = true;
            return u;
        };

        UnitState knight = makeUnit(8, 0);
        UnitState grunver = makeUnit(17, 1);
        UnitState worker = makeUnit(0, 0);
        UnitState kungWar = makeUnit(13, 1);
        UnitState spider = makeUnit(18, 1);
        UnitState scorpion = makeUnit(20, 1);
        UnitState demon = makeUnit(25, 1);
        UnitState wallEater = makeUnit(26, 1);
        UnitState catapult = makeUnit(7, 0);
        UnitState star = makeUnit(21, 1);

        const int expKnightOrtho[4] = {2, 3, 3, 4};
        const int expKnightDiag[4] = {2, 2, 3, 4};
        const int expGrunverOrtho[4] = {3, 3, 3, 4};
        const int expGrunverDiag[4] = {2, 2, 3, 4};

        bool cavalryOk = true;
        bool nonCavalryOk = true;
        for (int lvl = 0; lvl <= 3; ++lvl) {
            sim.research[0].horse = lvl;
            sim.research[1].horse = lvl;
            if (effectiveSpeed(sim, spdContent, knight) !=
                    expKnightOrtho[lvl] ||
                effectiveDiagSpeed(sim, spdContent, knight) !=
                    expKnightDiag[lvl] ||
                effectiveSpeed(sim, spdContent, grunver) !=
                    expGrunverOrtho[lvl] ||
                effectiveDiagSpeed(sim, spdContent, grunver) !=
                    expGrunverDiag[lvl]) {
                cavalryOk = false;
            }
            for (const UnitState& fast : {spider, scorpion, demon, wallEater}) {
                if (effectiveSpeed(sim, spdContent, fast) != 3 ||
                    effectiveDiagSpeed(sim, spdContent, fast) != 2)
                    nonCavalryOk = false;
            }
            for (const UnitState& foot : {worker, kungWar}) {
                if (effectiveSpeed(sim, spdContent, foot) != 2 ||
                    effectiveDiagSpeed(sim, spdContent, foot) != 2)
                    nonCavalryOk = false;
            }
            for (const UnitState& slow : {catapult, star}) {
                if (effectiveSpeed(sim, spdContent, slow) != 1 ||
                    effectiveDiagSpeed(sim, spdContent, slow) != 1)
                    nonCavalryOk = false;
            }
        }
        runner.check("скорость: HvThor для всадника (8) и грюнвера (17)",
              cavalryOk);
        runner.check("скорость: быстрые 3/2, пехота 2/2 и медленные 1/1",
              nonCavalryOk);

        auto checkStepPx = [&](UnitState& proto, int horseLvl,
                               int expOrtho, int expDiag) {
            sim.units.clear();
            sim.rebuildOccupancy();
            sim.research[proto.owner & 1].horse = horseLvl;
            proto.x = 4 * kCellUnits + kCellUnits / 2;
            proto.y = 4 * kCellUnits + kCellUnits / 2;
            proto.action = UnitAction::Idle;
            sim.units.push_back(proto);
            sim.rebuildOccupancy();

            const int startX = sim.units[0].x;
            orderMove(sim, proto.id, 6, 4);
            stepSim(sim, spdContent);
            const bool orthoOk =
                (sim.units[0].x - startX == expOrtho * kSubPixel);

            sim.units[0].x = 4 * kCellUnits + kCellUnits / 2;
            sim.units[0].y = 4 * kCellUnits + kCellUnits / 2;
            sim.units[0].action = UnitAction::Idle;
            sim.rebuildOccupancy();
            const int diagStartX = sim.units[0].x;
            const int diagStartY = sim.units[0].y;
            orderMove(sim, proto.id, 6, 6);
            stepSim(sim, spdContent);
            const bool diagOk =
                (sim.units[0].x - diagStartX == expDiag * kSubPixel) &&
                (sim.units[0].y - diagStartY == expDiag * kSubPixel);
            return orthoOk && diagOk;
        };

        runner.check("скорость: грюнвер (horse=2) 3 px прямо и 3 px по диагонали",
              checkStepPx(grunver, 2, 3, 3));
        runner.check("скорость: паук (18, horse=3) 3 px прямо и 2 px по диагонали",
              checkStepPx(spider, 3, 3, 2));
    }

    // 54. Полнота кадров направлений и равномерность шага анимации.
    {
        bool framesOk = true;
        for (const UnitSprite& sp : content.catalog.units) {
            if (sp.directions < 8) continue;
            if (sp.frames < sp.directions * sp.steps) {
                framesOk = false;
                break;
            }
            for (int dir = 0; dir < 8; ++dir) {
                const int f0 = unitFrameIndex(sp, dir, 0, false);
                const int f1 = unitFrameIndex(sp, dir, 1, false);
                if (f0 != dir * sp.steps || f1 != dir * sp.steps + 1 ||
                    f0 >= sp.frames || f1 >= sp.frames) {
                    framesOk = false;
                }
            }
        }
        runner.check("спрайты: у 8-направленных юнитов есть все 16 кадров",
              framesOk);

        bool animCycleOk = true;
        for (int typeId : {8, 17, 18, 25, 26}) {
            const UnitSprite* sp = content.catalog.byId(typeId);
            if (!sp || sp->steps < 2 || sp->stepTicks <= 0) {
                animCycleOk = false;
                continue;
            }
            int seen0 = 0;
            int seen1 = 0;
            const int fullCycle = sp->stepTicks * sp->steps;
            for (int t = 0; t < fullCycle; ++t) {
                const int step = (t / sp->stepTicks) % sp->steps;
                if (step == 0) ++seen0;
                else if (step == 1) ++seen1;
            }
            if (seen0 != sp->stepTicks || seen1 != sp->stepTicks)
                animCycleOk = false;
            const int rightF0 = unitFrameIndex(*sp, 2, 0, false);
            const int rightF1 = unitFrameIndex(*sp, 2, 1, false);
            if (rightF0 == rightF1 || rightF0 != 4 || rightF1 != 5)
                animCycleOk = false;
        }
        runner.check("анимация: шаги конников и быстрых существ чередуются",
              animCycleOk);

        bool tallOk = true;
        for (int typeId : {24, 25, 26}) {
            const UnitSprite* sp = content.catalog.byId(typeId);
            if (!sp || sp->directions != 8 || sp->steps != 2 ||
                sp->frames != 24 || sp->attackFrames != 8 ||
                unitFrameIndex(*sp, 5, 0, false) != 10 ||
                unitFrameIndex(*sp, 7, 1, false) != 15 ||
                unitFrameIndex(*sp, 0, 0, true) != 16 ||
                unitFrameIndex(*sp, 7, 0, true) != 23) {
                tallOk = false;
            }
        }
        runner.check("анимация: высокие существа 24–26 — 24 кадра и удары",
              tallOk);

        const UnitSprite* star = content.catalog.byId(21);
        runner.check(
            "анимация: звезда — step_ticks 6 (8.33 кадра/с, ~×1.4)",
            star && star->stepTicks == 6 &&
                star->animFps > 8.32 && star->animFps < 8.34 &&
                star->moveSpeed == 1);
    }

    // 55. Приказ «Идти» не срывается в контратаку при ударе в спину.
    {
        SimState fleeSim = initSim(content, simSeed);
        fleeSim.units.clear();
        UnitState runnerUnit;
        runnerUnit.id = fleeSim.nextUnitId++;
        runnerUnit.type = 13;
        runnerUnit.owner = fleeSim.playerSide;
        runnerUnit.x = 12 * kCellUnits + kCellUnits / 2;
        runnerUnit.y = 10 * kCellUnits + kCellUnits / 2;
        runnerUnit.hp = 200;
        runnerUnit.alive = true;
        runnerUnit.stance = UnitStance::MoveOnly;
        const int runnerId = runnerUnit.id;
        UnitState chaser;
        chaser.id = fleeSim.nextUnitId++;
        chaser.type = 4;
        chaser.owner = (fleeSim.playerSide == 0) ? 1 : 0;
        chaser.x = 11 * kCellUnits + kCellUnits / 2;
        chaser.y = 10 * kCellUnits + kCellUnits / 2;
        chaser.hp = 200;
        chaser.alive = true;
        fleeSim.units.push_back(runnerUnit);
        fleeSim.units.push_back(chaser);
        fleeSim.rebuildOccupancy();

        orderMove(fleeSim, runnerId, 18, 10);
        orderAttack(fleeSim, chaser.id, runnerId);
        bool turnedBack = false;
        for (int t = 0; t < 40; ++t) {
            stepSim(fleeSim, content);
            const UnitState* r = fleeSim.findUnit(runnerId);
            if (r && (r->targetId >= 0 || r->retaliateId >= 0))
                turnedBack = true;
        }
        const UnitState* rEnd = fleeSim.findUnit(runnerId);
        runner.check("режим «Идти»: воин не срывается в контратаку",
              !turnedBack && rEnd && rEnd->alive &&
                  (rEnd->x / kCellUnits) >= 16);
    }

    // 56. Стойки: MoveOnly снимается после прибытия, Hold не преследует.
    {
        SimState st = initSim(content, simSeed);
        st.units.clear();
        UnitState runnerUnit;
        runnerUnit.id = st.nextUnitId++;
        runnerUnit.type = 13;
        runnerUnit.owner = st.playerSide;
        runnerUnit.x = 12 * kCellUnits + kCellUnits / 2;
        runnerUnit.y = 10 * kCellUnits + kCellUnits / 2;
        runnerUnit.hp = 200;
        runnerUnit.alive = true;
        runnerUnit.stance = UnitStance::MoveOnly;
        runnerUnit.revertMoveOnlyOnArrive = true;
        st.units.push_back(runnerUnit);
        st.rebuildOccupancy();
        orderMove(st, runnerUnit.id, 14, 10);
        for (int t = 0; t < 120; ++t) stepSim(st, content);
        const UnitState* r = st.findUnit(runnerUnit.id);
        runner.check("стойка: MoveOnly снят после прибытия",
              r && r->alive && r->stance == UnitStance::Normal &&
                  (r->x / kCellUnits) >= 14);

        SimState hs = initSim(content, simSeed);
        hs.units.clear();
        hs.aiEnabled = 0;
        UnitState sword;
        sword.id = hs.nextUnitId++;
        sword.type = 4;
        sword.owner = hs.playerSide;
        sword.x = 10 * kCellUnits + kCellUnits / 2;
        sword.y = 10 * kCellUnits + kCellUnits / 2;
        sword.hp = 200;
        sword.alive = true;
        sword.stance = UnitStance::Hold;
        const int swordId = sword.id;
        UnitState archer;
        archer.id = hs.nextUnitId++;
        archer.type = 3;
        archer.owner = (hs.playerSide == 0) ? 1 : 0;
        archer.x = 14 * kCellUnits + kCellUnits / 2;
        archer.y = 10 * kCellUnits + kCellUnits / 2;
        archer.hp = 100;
        archer.alive = true;
        hs.units.push_back(sword);
        hs.units.push_back(archer);
        hs.rebuildOccupancy();
        for (int t = 0; t < 25; ++t) stepSim(hs, content);
        const UnitState* held = hs.findUnit(swordId);
        const bool stayed = held && held->alive &&
                            (held->x / kCellUnits) == 10 &&
                            held->targetId < 0;
        if (UnitState* a = hs.findUnit(archer.id)) {
            a->x = 11 * kCellUnits + kCellUnits / 2;
            a->y = 10 * kCellUnits + kCellUnits / 2;
        }
        hs.rebuildOccupancy();
        for (int t = 0; t < 25; ++t) stepSim(hs, content);
        held = hs.findUnit(swordId);
        runner.check("стойка: Hold не преследует, но бьёт в упор",
              stayed && held && held->targetId >= 0);
    }

    // 57. Отладка: при godMode юниты игрока не получают урон.
    {
        SimState gs = initSim(content, simSeed);
        gs.godMode = true;
        int playerUnitId = -1;
        int hpBefore = 0;
        for (const UnitState& u : gs.units) {
            if (u.alive && u.owner == gs.playerSide) {
                playerUnitId = u.id;
                hpBefore = u.hp;
                break;
            }
        }
        if (playerUnitId >= 0) {
            UnitState* pu = gs.findUnit(playerUnitId);
            damageUnit(gs, *pu, 100, -1, false);
            runner.check("отладка: при godMode юнит игрока не получает урон",
                  pu->alive && pu->hp == hpBefore);
        }
    }

    // 58. Погоня: мечник не телепортируется и не превышает скорость.
    {
        SimState chase = initSim(content, simSeed);
        chase.units.clear();
        chase.aiEnabled = 0;

        UnitState grun;
        grun.id = chase.nextUnitId++;
        grun.type = 17;
        grun.owner = chase.playerSide;
        grun.x = 12 * kCellUnits + kCellUnits / 2;
        grun.y = 10 * kCellUnits + kCellUnits / 2;
        grun.hp = 200;
        grun.alive = true;
        grun.stance = UnitStance::MoveOnly;

        UnitState sword;
        sword.id = chase.nextUnitId++;
        sword.type = 4;
        sword.owner = (chase.playerSide == 0) ? 1 : 0;
        sword.x = 11 * kCellUnits + kCellUnits / 2;
        sword.y = 10 * kCellUnits + kCellUnits / 2;
        sword.hp = 200;
        sword.alive = true;

        chase.units.push_back(grun);
        chase.units.push_back(sword);
        chase.rebuildOccupancy();

        orderMove(chase, grun.id, 22, 10);
        orderAttack(chase, sword.id, grun.id);

        int maxSwordStep = 0;
        for (int t = 0; t < 40; ++t) {
            const UnitState* sBefore = chase.findUnit(sword.id);
            const int bx = sBefore->x;
            const int by = sBefore->y;
            stepSim(chase, content);
            const UnitState* sAfter = chase.findUnit(sword.id);
            const int stepDist =
                std::max(std::abs(sAfter->x - bx), std::abs(sAfter->y - by));
            if (stepDist > maxSwordStep) maxSwordStep = stepDist;
        }
        const UnitState* gEnd = chase.findUnit(grun.id);
        const UnitState* sEnd = chase.findUnit(sword.id);
        runner.check("погоня: мечник не делает скачков выше скорости",
              maxSwordStep <= 2 * kSubPixel && gEnd && sEnd &&
                  (gEnd->x - sEnd->x) > 2 * kCellUnits);
    }

    // 59. Нейтральный воин присоединяется к игроку при приближении.
    {
        SimState rescue = initSim(content, simSeed);
        rescue.aiEnabled = 1;
        rescue.playerSide = 1;
        rescue.units.clear();

        UnitState hero;
        hero.id = rescue.nextUnitId++;
        hero.type = 13;
        hero.owner = 1;
        hero.x = 10 * kCellUnits + kCellUnits / 2;
        hero.y = 10 * kCellUnits + kCellUnits / 2;
        hero.hp = 100;
        hero.alive = true;

        UnitState captive;
        captive.id = rescue.nextUnitId++;
        captive.type = 12;
        captive.owner = 2;
        captive.x = 12 * kCellUnits + kCellUnits / 2;
        captive.y = 10 * kCellUnits + kCellUnits / 2;
        captive.hp = 100;
        captive.alive = true;

        rescue.units.push_back(hero);
        rescue.units.push_back(captive);
        rescue.rebuildOccupancy();

        stepSim(rescue, content);
        const UnitState* joined = rescue.findUnit(captive.id);
        runner.check("нейтральный воин (owner=2) переходит к игроку",
              joined && joined->alive && joined->owner == 1 &&
                  joined->targetId < 0 && rescue.led[4] > 0 &&
                  rescue.ledX[4] == 12 && rescue.ledY[4] == 10 &&
                  !rescue.soundEvents.empty());
    }

    // 59.1. Пленные крестьяне (owner == 2) не подчиняются панике рабочих:
    // ни близость врага, ни удар, ни заклинание не должны их разгонять.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 24;
        flat.map.tiles.assign(24 * 24, 1);
        SimState sim = initSim(flat, simSeed + 59191u);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        sim.buildings.clear();

        UnitState prisoner;
        prisoner.id = sim.nextUnitId++;
        prisoner.type = 0;
        prisoner.owner = 2;
        prisoner.x = 10 * kCellUnits + kCellUnits / 2;
        prisoner.y = 10 * kCellUnits + kCellUnits / 2;
        prisoner.hp = 5000;
        prisoner.alive = true;
        const int prisonerId = prisoner.id;
        const int prisonerX = prisoner.x;
        const int prisonerY = prisoner.y;

        UnitState guard;
        guard.id = sim.nextUnitId++;
        guard.type = 13;
        guard.owner = 1;
        guard.x = 10 * kCellUnits + kCellUnits / 2;
        guard.y = 12 * kCellUnits + kCellUnits / 2;
        guard.hp = 5000;
        guard.alive = true;
        guard.stance = UnitStance::Hold;
        const int guardId = guard.id;

        sim.units.push_back(prisoner);
        sim.units.push_back(guard);
        sim.rebuildOccupancy();
        for (int t = 0; t < 24; ++t) stepSim(sim, flat);
        const UnitState* p = sim.findUnit(prisonerId);
        runner.check("пленные: крестьянин рядом с врагом не убегает",
              p && p->owner == 2 && p->action == UnitAction::Idle &&
                  p->x == prisonerX && p->y == prisonerY &&
                  p->path.empty() && p->targetX < 0 &&
                  p->targetBuildingId < 0);

        if (UnitState* hit = sim.findUnit(prisonerId)) {
            damageUnit(sim, *hit, 1, guardId, false);
        }
        updateCombat(sim, flat);
        p = sim.findUnit(prisonerId);
        runner.check("пленные: прямой удар не запускает побег",
              p && p->action == UnitAction::Idle &&
                  p->x == prisonerX && p->y == prisonerY &&
                  p->path.empty() && p->targetX < 0);

        bool spellMoved = false;
        for (int i = 0; i < 32; ++i) {
            UnitState* spellTarget = sim.findUnit(prisonerId);
            if (!spellTarget) break;
            spellTarget->action = UnitAction::Idle;
            spellTarget->path.clear();
            spellTarget->pathIndex = 0;
            spellTarget->targetX = -1;
            spellTarget->targetY = -1;
            spellTarget->retaliateId = -1;
            spellTarget->x = prisonerX;
            spellTarget->y = prisonerY;
            spellTarget->hp = 5000;
            damageUnit(sim, *spellTarget, 1, guardId, true);
            spellTarget = sim.findUnit(prisonerId);
            if (spellTarget &&
                (spellTarget->action == UnitAction::Move ||
                 spellTarget->targetX >= 0))
                spellMoved = true;
        }
        runner.check("пленные: заклинательный урон не разгоняет пленников",
              !spellMoved);

        // Спасение обычным юнитом игрока по-прежнему работает; после
        // освобождения это уже рабочий игрока.
        if (UnitState* foe = sim.findUnit(guardId)) {
            foe->alive = false;
            foe->hp = 0;
        }
        UnitState rescuer;
        rescuer.id = sim.nextUnitId++;
        rescuer.type = 4;
        rescuer.owner = flat.mission.human;
        rescuer.x = 12 * kCellUnits + kCellUnits / 2;
        rescuer.y = 10 * kCellUnits + kCellUnits / 2;
        rescuer.hp = 500;
        rescuer.alive = true;
        sim.units.push_back(rescuer);
        sim.aiEnabled = 1;
        sim.rebuildOccupancy();
        stepSim(sim, flat);
        p = sim.findUnit(prisonerId);
        runner.check("пленные: после спасения переходят игроку",
              p && p->owner == flat.mission.human);
    }

    // 59.2. Реальный уровень 9: шесть нейтральных крестьян в окружении
    // кунгов остаются на стартовых клетках, пока их не освободит игрок.
    {
        Content m9;
        const std::string loadErr = data::loadGameContent(
            "assets/manifest.json", "assets/levels/level_human_09.json", m9);
        runner.check("миссия 9: данные загружены для проверки пленников",
              loadErr.empty());
        if (loadErr.empty()) {
            SimState sim = initSim(m9, simSeed + 59292u);
            sim.aiEnabled = 1;
            sim.outcome = MissionOutcome::None;
            struct Start {
                int id;
                int x;
                int y;
            };
            std::vector<Start> starts;
            for (const UnitState& u : sim.units) {
                if (u.alive && u.owner == 2 && u.type == 0)
                    starts.push_back({u.id, u.x, u.y});
            }
            runner.check("миссия 9: шесть пленных крестьян на старте",
                  starts.size() == 6);
            for (int t = 0; t < 120; ++t) stepSim(sim, m9);
            bool stay = starts.size() == 6;
            for (const Start& s : starts) {
                const UnitState* u = sim.findUnit(s.id);
                if (!u || !u->alive || u->owner != 2 ||
                    u->action == UnitAction::Move || u->x != s.x ||
                    u->y != s.y || !u->path.empty()) {
                    stay = false;
                }
            }
            runner.check("миссия 9: пленные не разбегаются под стражей",
                  stay);
        }
    }

    // 60. Путевые точки: последовательное прохождение цепочки.
    {
        Content wpContent = content;
        wpContent.map.width = 24;
        wpContent.map.height = 24;
        wpContent.map.tiles.assign(24 * 24, 1);
        wpContent.map.units.clear();
        wpContent.buildings.clear();

        SimState wpSim = initSim(wpContent, simSeed);
        wpSim.units.clear();
        wpSim.aiEnabled = 0;

        UnitState scout;
        scout.id = wpSim.nextUnitId++;
        scout.type = 4;
        scout.owner = wpSim.playerSide;
        scout.x = 6 * kCellUnits + kCellUnits / 2;
        scout.y = 6 * kCellUnits + kCellUnits / 2;
        scout.hp = 100;
        scout.alive = true;
        wpSim.units.push_back(scout);
        wpSim.rebuildOccupancy();

        orderMove(wpSim, scout.id, 10, 6);
        wpSim.findUnit(scout.id)->waypoints = {{10, 10}, {14, 10}};
        for (int t = 0; t < 400; ++t) stepSim(wpSim, wpContent);
        const UnitState* endU = wpSim.findUnit(scout.id);
        runner.check("путевые точки: юнит прошёл всю цепочку",
              endU && endU->alive && endU->waypoints.empty() &&
                  (endU->x / kCellUnits) == 14 &&
                  (endU->y / kCellUnits) == 10);
    }

    // 62. 4 мечника против 2 кунгов: бой и распределение целей.
    {
        Content fContent = content;
        fContent.map.width = 24;
        fContent.map.height = 24;
        fContent.map.tiles.assign(24 * 24, 1);
        fContent.map.units.clear();
        fContent.buildings.clear();

        SimState sim = initSim(fContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;

        std::vector<int> swords;
        for (int i = 0; i < 4; ++i) {
            UnitState s;
            s.id = sim.nextUnitId++;
            s.type = 4;
            s.owner = 0;
            s.x = (5 + (i % 2)) * kCellUnits + kCellUnits / 2;
            s.y = (10 + (i / 2)) * kCellUnits + kCellUnits / 2;
            s.hp = 100;
            s.alive = true;
            swords.push_back(s.id);
            sim.units.push_back(s);
        }
        std::vector<int> kungs;
        for (int i = 0; i < 2; ++i) {
            UnitState k;
            k.id = sim.nextUnitId++;
            k.type = 13;
            k.owner = 1;
            k.x = 14 * kCellUnits + kCellUnits / 2;
            k.y = (10 + i * 2) * kCellUnits + kCellUnits / 2;
            k.hp = 70;
            k.alive = true;
            kungs.push_back(k.id);
            sim.units.push_back(k);
        }
        sim.rebuildOccupancy();

        for (int id : swords) orderAttack(sim, id, kungs[0]);
        for (int t = 0; t < 800; ++t) stepSim(sim, fContent);

        bool bothDead = true;
        for (int kid : kungs) {
            const UnitState* ku = sim.findUnit(kid);
            if (ku && ku->alive) bothDead = false;
        }
        int aliveSwords = 0;
        for (int sid : swords) {
            const UnitState* su = sim.findUnit(sid);
            if (su && su->alive) ++aliveSwords;
        }
        runner.check("бой 4 мечников против 2 кунгов: оба врага уничтожены",
              bothDead && aliveSwords >= 2);
    }

    // 65. Защита от застревания в стене и выталкивание из непроходимой клетки.
    {
        Content cave = content;
        cave.map.width = 16;
        cave.map.height = 16;
        cave.map.tiles.assign(16 * 16, 1);
        cave.map.units.clear();
        cave.buildings.clear();

        SimState sim = initSim(cave, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;

        sim.grid.blocked[8 * 16 + 8] = 1;
        sim.grid.blocked[8 * 16 + 9] = 1;

        UnitState u;
        u.id = sim.nextUnitId++;
        u.type = 9;
        u.owner = 1;
        u.x = 8 * kCellUnits + kCellUnits / 2;
        u.y = 8 * kCellUnits + kCellUnits / 2;
        u.hp = 50;
        u.alive = true;
        sim.units.push_back(u);
        sim.rebuildOccupancy();

        stepSim(sim, cave);
        const UnitState* escaped = sim.findUnit(u.id);
        runner.check("движение: юнит вытолкнут из непроходимой клетки",
              escaped && escaped->alive &&
                  sim.grid.free(escaped->x / kCellUnits,
                                escaped->y / kCellUnits));
    }

    // 66. L-образный выступ: сглаженный путь не упирается в угол стены.
    {
        Content ledge = content;
        ledge.map.width = 24;
        ledge.map.height = 16;
        ledge.map.tiles.assign(24 * 16, 1);
        ledge.map.units.clear();
        ledge.buildings.clear();

        // Полка y=3, x=6..9 и вертикальное ребро x=9, y=3..4. Прямая от
        // старта (4,6) к цели (18,1) проходит мимо угла, но поосевой шаг
        // moveToward упирался в клетку (9,4) и стоял до таймаута.
        for (int x = 6; x <= 9; ++x)
            ledge.map.tiles[std::size_t(3) * 24 + std::size_t(x)] = 62;
        for (int y = 3; y <= 4; ++y)
            ledge.map.tiles[std::size_t(y) * 24 + std::size_t(9)] = 62;

        SimState sim = initSim(ledge, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;

        UnitState worker;
        worker.id = sim.nextUnitId++;
        worker.type = 0;
        worker.owner = 0;
        worker.x = 4 * kCellUnits + kCellUnits / 2;
        worker.y = 6 * kCellUnits + kCellUnits / 2;
        worker.hp = 50;
        worker.alive = true;
        sim.units.push_back(worker);
        sim.rebuildOccupancy();

        const bool ordered = orderMove(sim, worker.id, 18, 1);
        int maxStall = 0;
        int curStall = 0;
        bool reached = false;
        for (int t = 0; t < 400; ++t) {
            const UnitState* before = sim.findUnit(worker.id);
            const int bx = before->x;
            const int by = before->y;
            stepSim(sim, ledge);
            const UnitState* after = sim.findUnit(worker.id);
            if (!after) break;
            if (after->x / kCellUnits == 18 && after->y / kCellUnits == 1 &&
                after->action == UnitAction::Idle) {
                reached = true;
                break;
            }
            if (after->x == bx && after->y == by) {
                ++curStall;
                if (curStall > maxStall) maxStall = curStall;
            } else {
                curStall = 0;
            }
        }
        runner.check("движение: обход L-образного выступа без долгой остановки",
                     ordered && reached && maxStall <= 5);
    }

    // 67. Длинная диагональ: x+y не меняется, но юнит идёт — это не залипание.
    {
        Content open = content;
        open.map.width = 24;
        open.map.height = 16;
        open.map.tiles.assign(24 * 16, 1);
        open.map.units.clear();
        open.buildings.clear();

        SimState sim = initSim(open, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;

        UnitState worker;
        worker.id = sim.nextUnitId++;
        worker.type = 0;
        worker.owner = 0;
        worker.x = 2 * kCellUnits + kCellUnits / 2;
        worker.y = 14 * kCellUnits + kCellUnits / 2;
        worker.hp = 50;
        worker.alive = true;
        sim.units.push_back(worker);
        sim.rebuildOccupancy();

        const bool ordered = orderMove(sim, worker.id, 20, 2);
        int maxStall = 0;
        int curStall = 0;
        bool reached = false;
        for (int t = 0; t < 500; ++t) {
            const UnitState* before = sim.findUnit(worker.id);
            const int bx = before->x;
            const int by = before->y;
            stepSim(sim, open);
            const UnitState* after = sim.findUnit(worker.id);
            if (!after) break;
            if (after->x / kCellUnits == 20 && after->y / kCellUnits == 2 &&
                after->action == UnitAction::Idle) {
                reached = true;
                break;
            }
            if (after->x == bx && after->y == by) {
                ++curStall;
                if (curStall > maxStall) maxStall = curStall;
            } else {
                curStall = 0;
            }
        }
        runner.check("движение: длинная диагональ не считается залипанием",
                     ordered && reached && maxStall <= 5);
    }

    // 68. Диагональ через угол, занятый союзниками, разрешена; враг или
    // жёсткое препятствие в углу — по-прежнему нет. Правило общее для
    // обеих сторон.
    {
        PathGrid grid;
        grid.width = 5;
        grid.height = 5;
        grid.blocked.assign(25, 0);
        grid.blockAlly(2, 1);
        grid.blockAlly(1, 2);
        const std::vector<int> viaAllies = findPath(grid, 1, 1, 2, 2, false);
        runner.check("путь: диагональ через союзников разрешена",
                     viaAllies.size() == 1 &&
                         viaAllies.front() == grid.pack(2, 2));

        PathGrid hard = grid;
        hard.blockHard(2, 1);
        const std::vector<int> viaEnemy = findPath(hard, 1, 1, 2, 2, false);
        runner.check("путь: враг в углу диагональ запрещает",
                     viaEnemy.empty() ||
                         viaEnemy.front() != hard.pack(2, 2));

        // В саму клетку с союзником войти нельзя.
        const std::vector<int> intoAlly = findPath(grid, 1, 1, 2, 1, false);
        bool enteredAlly = false;
        for (int cell : intoAlly)
            if (cell == grid.pack(2, 1)) enteredAlly = true;
        runner.check("путь: в клетку союзника вход запрещён",
                     !enteredAlly);

        Content open = content;
        open.map.width = 16;
        open.map.height = 16;
        open.map.tiles.assign(16 * 16, 1);
        open.map.units.clear();
        open.buildings.clear();

        auto checkSide = [&](int side, const char* label) {
            SimState sim = initSim(open, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 0;
            auto addUnit = [&](int x, int y) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = 4;
                u.owner = side;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = 50;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            const int mover = addUnit(5, 5);
            addUnit(6, 5);
            addUnit(5, 6);
            sim.rebuildOccupancy();

            const bool ordered = orderMove(sim, mover, 6, 6);
            const UnitState* first = sim.findUnit(mover);
            const bool direct =
                first && !first->path.empty() &&
                first->path.front() == sim.grid.pack(6, 6);
            bool reached = false;
            for (int t = 0; t < 120 && ordered; ++t) {
                stepSim(sim, open);
                const UnitState* now = sim.findUnit(mover);
                if (!now) break;
                if (now->x / kCellUnits == 6 && now->y / kCellUnits == 6 &&
                    now->action == UnitAction::Idle) {
                    reached = true;
                    break;
                }
            }
            runner.check(label, ordered && direct && reached);
        };
        checkSide(0, "движение: диагональ через союзников (игрок)");
        checkSide(1, "движение: диагональ через союзников (ИИ)");

        // Один угол — союзник, второй — враг: диагональ запрещена.
        SimState enemySim = initSim(open, simSeed);
        enemySim.units.clear();
        enemySim.buildings.clear();
        enemySim.aiEnabled = 0;
        auto addEnemySimUnit = [&](int owner, int x, int y) {
            UnitState u;
            u.id = enemySim.nextUnitId++;
            u.type = 4;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 50;
            u.alive = true;
            enemySim.units.push_back(u);
            return u.id;
        };
        const int enemyMover = addEnemySimUnit(0, 5, 5);
        addEnemySimUnit(0, 6, 5);
        addEnemySimUnit(1, 5, 6);
        enemySim.rebuildOccupancy();
        const bool enemyOrdered = orderMove(enemySim, enemyMover, 6, 6);
        const UnitState* enemyUnit = enemySim.findUnit(enemyMover);
        const bool allowedDirect =
            enemyUnit && !enemyUnit->path.empty() &&
            enemyUnit->path.front() == enemySim.grid.pack(6, 6);
        runner.check("путь: враг во втором углу запрещает диагональ",
                     enemyOrdered && !allowedDirect);
    }

    // 69. Боевой ИИ и заслон игрока: резервный маршрут через войска,
    // порог 20 клеток, бой с заслоном.
    {
        Content base = content;
        base.map.width = 24;
        base.map.height = 42;
        base.map.tiles.assign(24 * 42, 1);
        base.map.units.clear();
        base.buildings.clear();

        auto cutWall = [&](Content& c, int top, int bottom) {
            for (int y = top; y <= bottom; ++y)
                if (y != 21)
                    c.map.tiles[std::size_t(y) * 24 + 12] = 62;
        };
        Content fullMap = base;
        cutWall(fullMap, 0, 41);
        Content tallMap = base;
        cutWall(tallMap, 3, 39);
        Content shortMap = base;
        cutWall(shortMap, 11, 31);
        // Центр здания непроходим для A*: проверяем fallback вокруг цели,
        // а не только маршрут в свободную клетку.
        Content blockedTargetMap = fullMap;
        blockedTargetMap.map.tiles[std::size_t(21) * 24 + 18] = 62;

        auto makeSim = [&](Content& mapContent) {
            SimState sim = initSim(mapContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 0;
            sim.playerSide = 0;
            return sim;
        };
        auto addUnit = [&](SimState& sim, int type, int owner, int x, int y,
                           AiRole role, int hp = 50) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        auto throughBlockedCell = [&](SimState& sim, int id) {
            const UnitState* u = sim.findUnit(id);
            if (!u) return false;
            const int blocked = sim.grid.pack(12, 21);
            return std::find(u->path.begin(), u->path.end(), blocked) !=
                   u->path.end();
        };

        // Проход полностью перекрыт войском игрока: обычного пути нет,
        // резервный маршрут через заслон должен построиться.
        SimState fullSim = makeSim(fullMap);
        const int fullAi =
            addUnit(fullSim, 4, 1, 6, 21, AiRole::Attacker);
        addUnit(fullSim, 4, 0, 12, 21, AiRole::Guard);
        fullSim.rebuildOccupancy();
        const bool fullOrdered = orderMove(fullSim, fullAi, 18, 21);
        runner.check("ИИ: заслон игрока — резервный маршрут через войска",
                     fullOrdered && throughBlockedCell(fullSim, fullAi));

        // Рабочий ИИ не получает резервный маршрут.
        SimState workerSim = makeSim(fullMap);
        const int workerAi =
            addUnit(workerSim, 0, 1, 6, 21, AiRole::Lumberjack);
        addUnit(workerSim, 4, 0, 12, 21, AiRole::Guard);
        workerSim.rebuildOccupancy();
        const bool workerOrdered = orderMove(workerSim, workerAi, 18, 21);
        runner.check("ИИ: рабочий не идёт через заслон игрока",
                     !workerOrdered || !throughBlockedCell(workerSim, workerAi));

        // Игрок по-прежнему не проходит через войско ИИ.
        SimState playerSim = makeSim(fullMap);
        const int playerMover =
            addUnit(playerSim, 4, 0, 6, 21, AiRole::Guard);
        addUnit(playerSim, 4, 1, 12, 21, AiRole::Guard);
        playerSim.rebuildOccupancy();
        const bool playerOrdered = orderMove(playerSim, playerMover, 18, 21);
        runner.check("путь: игрок не идёт через заслон ИИ",
                     !playerOrdered || !throughBlockedCell(playerSim, playerMover));

        // Обход длиннее на >20 клеток — через войска; не длиннее — обход.
        SimState tallSim = makeSim(tallMap);
        const int tallAi =
            addUnit(tallSim, 4, 1, 6, 21, AiRole::Attacker);
        addUnit(tallSim, 4, 0, 12, 21, AiRole::Guard);
        tallSim.rebuildOccupancy();
        const bool tallOrdered = orderMove(tallSim, tallAi, 18, 21);
        runner.check("ИИ: обход длиннее на >20 — идёт через войска",
                     tallOrdered && throughBlockedCell(tallSim, tallAi));

        SimState shortSim = makeSim(shortMap);
        const int shortAi =
            addUnit(shortSim, 4, 1, 6, 21, AiRole::Attacker);
        addUnit(shortSim, 4, 0, 12, 21, AiRole::Guard);
        shortSim.rebuildOccupancy();
        const bool shortOrdered = orderMove(shortSim, shortAi, 18, 21);
        runner.check("ИИ: обход не длиннее 20 — идёт обходом",
                     shortOrdered && !throughBlockedCell(shortSim, shortAi));

        // Упёршись в заслон по пути к зданию, ИИ должен переключиться
        // на атаку заслона, а не стоять перед ним.
        SimState fight = makeSim(blockedTargetMap);
        const int aiFighter =
            addUnit(fight, 4, 1, 6, 21, AiRole::Attacker, 500);
        const int blocker =
            addUnit(fight, 4, 0, 12, 21, AiRole::Guard, 500);
        // Блокирующий юнит не отвечает на огонь: проверяем именно
        // перевыбор цели ИИ, а не ответный удар игрока.
        fight.findUnit(blocker)->stance = UnitStance::MoveOnly;
        BuildingState targetBld;
        targetBld.id = fight.nextBuildingId++;
        targetBld.type = 0;
        targetBld.owner = 0;
        targetBld.cx = 18;
        targetBld.cy = 21;
        targetBld.size = 1;
        targetBld.hp = 500;
        targetBld.alive = true;
        fight.buildings.push_back(targetBld);
        fight.rebuildOccupancy();
        const bool fightOrdered =
            orderAttackBuilding(fight, aiFighter, targetBld.id);
        bool targetedBlocker = false;
        bool blockerHurt = false;
        bool sharedCell = false;
        for (int t = 0; t < 800 && fightOrdered; ++t) {
            stepSim(fight, blockedTargetMap);
            const UnitState* ai = fight.findUnit(aiFighter);
            const UnitState* bl = fight.findUnit(blocker);
            if (ai && ai->targetId == blocker) targetedBlocker = true;
            if (bl && bl->hp < 500) blockerHurt = true;
            if (ai && bl &&
                ai->x / kCellUnits == bl->x / kCellUnits &&
                ai->y / kCellUnits == bl->y / kCellUnits)
                sharedCell = true;
            if (targetedBlocker && blockerHurt) break;
        }
        runner.check("ИИ: упирается в заслон и атакует его",
                     fightOrdered && targetedBlocker && blockerHurt &&
                         !sharedCell);
    }

    // 70. Прямой приказ движения во время замаха: юнит доделывает удар и
    // затем идёт; вне замаха приказ выполняется сразу; новый приказ
    // отменяет отложенный.
    {
        Content open = content;
        open.map.width = 16;
        open.map.height = 16;
        open.map.tiles.assign(16 * 16, 1);
        open.map.units.clear();
        open.buildings.clear();

        auto makeSim = [&]() {
            SimState s = initSim(open, simSeed);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            return s;
        };
        auto addFighter = [&](SimState& s, int owner, int x, int y) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = 4;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 500;
            u.alive = true;
            s.units.push_back(u);
            return u.id;
        };
        auto beginWindup = [&](SimState& s, int id, int enemyId) {
            if (UnitState* u = s.findUnit(id)) {
                u->action = UnitAction::Attack;
                u->targetId = enemyId;
                u->autoTarget = false;
                u->attackPhase = 1;
                u->attackTicksLeft = 2;
                u->path.clear();
                u->pathIndex = 0;
                u->targetX = -1;
                u->targetY = -1;
            }
        };

        SimState sim = makeSim();
        const int me = addFighter(sim, 0, 5, 5);
        const int foe = addFighter(sim, 1, 6, 5);
        sim.rebuildOccupancy();
        beginWindup(sim, me, foe);
        const bool ordered = orderMove(sim, me, 10, 5, true);
        const UnitState* afterOrder = sim.findUnit(me);
        const bool held =
            ordered && afterOrder && afterOrder->queuedMove &&
            afterOrder->action == UnitAction::Attack &&
            afterOrder->targetId == foe && afterOrder->attackPhase == 1 &&
            !afterOrder->path.empty();
        runner.check("приказ: движение во время замаха отложено", held);

        const int hx = afterOrder ? afterOrder->x : 0;
        const int hy = afterOrder ? afterOrder->y : 0;
        bool waited = true;
        bool startedMove = false;
        if (held) {
            for (int t = 0; t < 10; ++t) {
                stepSim(sim, open);
                const UnitState* now = sim.findUnit(me);
                if (!now) {
                    waited = false;
                    break;
                }
                if (now->queuedMove) {
                    if (now->action != UnitAction::Attack ||
                        now->x != hx || now->y != hy)
                        waited = false;
                } else if (now->action == UnitAction::Move &&
                           now->targetId == -1) {
                    startedMove = true;
                    break;
                }
            }
        }
        runner.check("приказ: удар завершён, затем началось движение",
                     held && waited && startedMove);

        bool reached = false;
        if (startedMove) {
            for (int t = 0; t < 400; ++t) {
                const UnitState* now = sim.findUnit(me);
                if (!now) break;
                if (now->x / kCellUnits == 10 && now->y / kCellUnits == 5) {
                    reached = true;
                    break;
                }
                stepSim(sim, open);
            }
        }
        runner.check("приказ: после удара юнит дошёл до новой клетки",
                     reached);

        // Вне замаха приказ движения выполняется сразу и снимает цель.
        SimState sim2 = makeSim();
        const int me2 = addFighter(sim2, 0, 5, 5);
        const int foe2 = addFighter(sim2, 1, 6, 5);
        sim2.rebuildOccupancy();
        if (UnitState* u = sim2.findUnit(me2)) {
            u->action = UnitAction::Attack;
            u->targetId = foe2;
            u->autoTarget = false;
            u->attackPhase = 2;
            u->attackTicksLeft = 5;
        }
        const bool ordered2 = orderMove(sim2, me2, 9, 5, true);
        const UnitState* u2 = sim2.findUnit(me2);
        runner.check("приказ: вне замаха движение начинается сразу",
                     ordered2 && u2 && !u2->queuedMove &&
                         u2->action == UnitAction::Move &&
                         u2->targetId == -1 &&
                         u2->targetX == 9 && u2->targetY == 5);

        // Новый приказ отменяет отложенное движение.
        SimState sim3 = makeSim();
        const int me3 = addFighter(sim3, 0, 5, 5);
        const int foe3 = addFighter(sim3, 1, 6, 5);
        sim3.rebuildOccupancy();
        beginWindup(sim3, me3, foe3);
        const bool ordered3 = orderMove(sim3, me3, 10, 5, true);
        const UnitState* beforeStop = sim3.findUnit(me3);
        const bool queued3 =
            ordered3 && beforeStop && beforeStop->queuedMove;
        orderStop(sim3, me3);
        const UnitState* afterStop = sim3.findUnit(me3);
        runner.check("приказ: новый приказ отменяет отложенное движение",
                     queued3 && afterStop && !afterStop->queuedMove &&
                         afterStop->action == UnitAction::Idle &&
                         afterStop->targetId == -1);
    }

    // 71. ИИ с целью-юнитом упёрся в заслон: должен перевыбрать ближайшего
    // врага (заслон), а не стоять с прежней недостижимой целью.
    {
        Content corridor = content;
        corridor.map.width = 16;
        corridor.map.height = 16;
        corridor.map.tiles.assign(16 * 16, 1);
        corridor.map.units.clear();
        corridor.buildings.clear();
        for (int x = 0; x < 16; ++x) {
            corridor.map.tiles[std::size_t(4) * 16 + std::size_t(x)] = 62;
            corridor.map.tiles[std::size_t(6) * 16 + std::size_t(x)] = 62;
        }

        SimState sim = initSim(corridor, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;
        sim.playerSide = 0;

        auto addUnit = [&](int type, int owner, int x, int y, AiRole role) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 500;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        const int archer = addUnit(12, 1, 5, 5, AiRole::Attacker);
        const int blocker = addUnit(4, 0, 6, 5, AiRole::Guard);
        const int target = addUnit(4, 0, 10, 5, AiRole::Guard);
        // Заслон не стреляет и не бьёт: только он сам может стать новой
        // целью благодаря перевыбору ИИ.
        sim.findUnit(blocker)->stance = UnitStance::MoveOnly;
        sim.findUnit(target)->stance = UnitStance::MoveOnly;
        sim.rebuildOccupancy();
        const bool ordered = orderAttack(sim, archer, target);

        bool blockerTargeted = false;
        for (int t = 0; t < 200 && ordered; ++t) {
            stepSim(sim, corridor);
            const UnitState* a = sim.findUnit(archer);
            if (!a) break;
            if (a->targetId == blocker) {
                blockerTargeted = true;
                break;
            }
        }
        runner.check("ИИ: цель за заслоном — берёт заслон в цель",
                     ordered && blockerTargeted);
    }

    // 72. Маги ИИ — поддержка, а не штурмовики: резервный маршрут сквозь
    // войска игрока им недоступен.
    {
        Content corridor = content;
        corridor.map.width = 16;
        corridor.map.height = 16;
        corridor.map.tiles.assign(16 * 16, 1);
        corridor.map.units.clear();
        corridor.buildings.clear();
        for (int x = 0; x < 16; ++x) {
            corridor.map.tiles[std::size_t(4) * 16 + std::size_t(x)] = 62;
            corridor.map.tiles[std::size_t(6) * 16 + std::size_t(x)] = 62;
        }

        SimState sim = initSim(corridor, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;
        sim.playerSide = 0;
        sim.mageBehavior = 0;   // «только поддержка»: до фикса скан пропущен

        auto addUnit = [&](int type, int owner, int x, int y,
                           AiRole role, int hp) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        const int mage = addUnit(6, 1, 5, 5, AiRole::WizardAttack, 500);
        const int blocker = addUnit(4, 0, 6, 5, AiRole::Guard, 500);
        const int target = addUnit(4, 0, 11, 5, AiRole::Guard, 500);
        sim.findUnit(blocker)->stance = UnitStance::MoveOnly;
        sim.findUnit(target)->stance = UnitStance::MoveOnly;
        sim.rebuildOccupancy();
        const bool ordered = orderMove(sim, mage, 12, 5);
        const UnitState* m = sim.findUnit(mage);
        const int blockedCell = sim.grid.pack(6, 5);
        const bool throughBlocker =
            m && std::find(m->path.begin(), m->path.end(), blockedCell) !=
                     m->path.end();
        runner.check("ИИ: маг не идёт сквозь заслон игрока",
                     !ordered || !throughBlocker);
    }

    // 66. Авто-преследование: длинный обход не берётся, ручной приказ — берётся.
    {
        Content tc = content;
        tc.map.width = 24;
        tc.map.height = 24;
        tc.map.tiles.assign(24 * 24, 1);
        // Сплошная стена: обойти её в пределах карты нельзя.
        for (int y = 0; y < 24; ++y) tc.map.tiles[y * 24 + 10] = 62;
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.attackerLimitAutoChase = true;
        sim.attackerAutoChaseLimit = 20;

        auto addUnit = [&](int type, int owner, int x, int y) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 100;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        const int archerId = addUnit(3, 0, 2, 10);
        const int foeId = addUnit(13, 1, 20, 10);
        sim.rebuildOccupancy();
        if (UnitState* a = sim.findUnit(archerId)) {
            a->targetId = foeId;
            a->autoTarget = true;
            a->action = UnitAction::Idle;
            a->timer = 0;
        }
        updateCombat(sim, tc);
        const UnitState* a = sim.findUnit(archerId);
        runner.check("авто-преследование: длинный обход останавливает лучника",
                     a && a->targetId == -1 &&
                         a->autoIgnoreTargetId == foeId);

        // Ручной приказ не ограничивается: цель остаётся.
        if (UnitState* manual = sim.findUnit(archerId)) {
            manual->targetId = foeId;
            manual->autoTarget = false;
            manual->autoIgnoreTargetId = -1;
            manual->autoIgnoreTicks = 0;
            manual->action = UnitAction::Idle;
            manual->timer = 0;
        }
        updateCombat(sim, tc);
        a = sim.findUnit(archerId);
        runner.check("ручной приказ: лучник преследует цель без лимита",
                     a && a->targetId == foeId);

        // Цель в радиусе стрельбы: проверка пути не мешает.
        SimState close = initSim(tc, simSeed);
        close.aiEnabled = 0;
        close.playerSide = 0;
        close.units.clear();
        close.buildings.clear();
        close.attackerLimitAutoChase = true;
        close.attackerAutoChaseLimit = 20;
        auto addClose = [&](int type, int owner, int x, int y) {
            UnitState u;
            u.id = close.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 100;
            u.alive = true;
            close.units.push_back(u);
            return u.id;
        };
        const int closeArcher = addClose(3, 0, 2, 10);
        const int closeFoe = addClose(13, 1, 4, 10);
        close.rebuildOccupancy();
        if (UnitState* ca = close.findUnit(closeArcher)) {
            ca->targetId = closeFoe;
            ca->autoTarget = true;
            ca->action = UnitAction::Idle;
            ca->timer = 0;
        }
        updateCombat(close, tc);
        const UnitState* ca = close.findUnit(closeArcher);
        runner.check("авто-цель в радиусе: лучник стреляет, цель не сбрасывается",
                     ca && ca->targetId == closeFoe);

        // Временный затор: статический путь короткий, но свои войска
        // перекрыли его. Три попытки, затем цель сбрасывается.
        SimState waitSim = initSim(tc, simSeed);
        waitSim.aiEnabled = 0;
        waitSim.playerSide = 0;
        waitSim.units.clear();
        waitSim.buildings.clear();
        waitSim.attackerLimitAutoChase = true;
        waitSim.attackerAutoChaseLimit = 20;
        auto addWait = [&](int type, int owner, int x, int y) {
            UnitState u;
            u.id = waitSim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 100;
            u.alive = true;
            waitSim.units.push_back(u);
            return u.id;
        };
        const int waitArcher = addWait(3, 0, 2, 10);
        const int waitFoe = addWait(13, 1, 20, 10);
        for (int y = 0; y < 24; ++y) (void)addWait(0, 0, 10, y);
        waitSim.rebuildOccupancy();
        if (UnitState* wa = waitSim.findUnit(waitArcher)) {
            wa->targetId = waitFoe;
            wa->autoTarget = true;
            wa->action = UnitAction::Idle;
            wa->timer = 0;
        }
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (UnitState* wa = waitSim.findUnit(waitArcher)) wa->timer = 0;
            updateCombat(waitSim, tc);
        }
        const UnitState* wa = waitSim.findUnit(waitArcher);
        runner.check("авто-преследование: временный затор — три попытки и стоп",
                     wa && wa->targetId == -1);

        // «Охранять»: возврат на свою клетку (ровная карта без стены).
        {
            Content flat = content;
            flat.map.width = 24;
            flat.map.height = 24;
            flat.map.tiles.assign(24 * 24, 1);
            SimState gsim = initSim(flat, simSeed);
            gsim.aiEnabled = 0;
            gsim.playerSide = 0;
            gsim.units.clear();
            gsim.buildings.clear();
            auto addGuard = [&](int type, int owner, int x, int y) {
                UnitState u;
                u.id = gsim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = 100;
                u.alive = true;
                gsim.units.push_back(u);
                return u.id;
            };
            const int guardId = addGuard(3, 0, 12, 10);
            if (UnitState* g = gsim.findUnit(guardId)) {
                g->stance = UnitStance::Guard;
                g->guardX = 10;
                g->guardY = 10;
                g->action = UnitAction::Idle;
            }
            gsim.rebuildOccupancy();
            for (int t = 0; t < 120; ++t) stepSim(gsim, flat);
            const UnitState* g = gsim.findUnit(guardId);
            runner.check("охрана: возврат на свою клетку",
                         g && g->x / kCellUnits == 10 &&
                             g->y / kCellUnits == 10);
            // Возврат должен доводить до ТОЧНОГО центра: остановка на
            // допуске isCellCentered() (2 px) оставляла юнита смещённым.
            runner.check("охрана: возврат точно в центр клетки",
                         g && g->x == cellCenter(10) &&
                             g->y == cellCenter(10));
            runner.check("охрана: в покое не шагает на месте",
                         g && g->action == UnitAction::Idle &&
                             !g->movedThisTick);

            // Стойка «Охранять» и роль ИИ Guard не должны спорить: даже
            // если homeX/homeY далеко, юнит стоит ровно в центре и не
            // делает шаг на месте (иначе два контура отменяют друг друга).
            SimState guardAi = initSim(flat, simSeed);
            guardAi.aiEnabled = 1;
            guardAi.playerSide = 0;
            guardAi.units.clear();
            guardAi.buildings.clear();
            guardAi.ai[1].alert = 0;
            UnitState aiGuard;
            aiGuard.id = guardAi.nextUnitId++;
            aiGuard.type = 13;
            aiGuard.owner = 1;
            aiGuard.x = 10 * kCellUnits + kCellUnits / 2;
            aiGuard.y = 10 * kCellUnits + kCellUnits / 2;
            aiGuard.hp = 100;
            aiGuard.alive = true;
            aiGuard.stance = UnitStance::Guard;
            aiGuard.guardX = 10;
            aiGuard.guardY = 10;
            aiGuard.aiRole = AiRole::Guard;
            aiGuard.homeX = 20;
            aiGuard.homeY = 20;
            aiGuard.action = UnitAction::Idle;
            const int aiGuardId = aiGuard.id;
            guardAi.units.push_back(aiGuard);
            guardAi.rebuildOccupancy();
            bool stepped = false;
            for (int t = 0; t < 160; ++t) {
                stepSim(guardAi, flat);
                const UnitState* u = guardAi.findUnit(aiGuardId);
                if (u && (u->movedThisTick ||
                          u->action == UnitAction::Move)) {
                    stepped = true;
                }
            }
            const UnitState* ag = guardAi.findUnit(aiGuardId);
            runner.check("охрана ИИ: роль ИИ не уводит со стойки охраны",
                         ag && ag->x / kCellUnits == 10 &&
                             ag->y / kCellUnits == 10);
            runner.check("охрана ИИ: не марширует на месте", !stepped);
            runner.check("охрана ИИ: стоит точно в центре клетки",
                         ag && ag->x == cellCenter(10) &&
                             ag->y == cellCenter(10));

            // Занятая клетка: три попытки, затем новая позиция охраны.
            SimState busy = initSim(flat, simSeed);
            busy.aiEnabled = 0;
            busy.playerSide = 0;
            busy.units.clear();
            busy.buildings.clear();
            auto addBusy = [&](int type, int owner, int x, int y) {
                UnitState u;
                u.id = busy.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = 100;
                u.alive = true;
                busy.units.push_back(u);
                return u.id;
            };
            const int guardBusy = addBusy(3, 0, 12, 10);
            addBusy(0, 0, 10, 10);
            if (UnitState* g = busy.findUnit(guardBusy)) {
                g->stance = UnitStance::Guard;
                g->guardX = 10;
                g->guardY = 10;
                g->action = UnitAction::Idle;
            }
            busy.rebuildOccupancy();
            for (int attempt = 0; attempt < 3; ++attempt) {
                if (UnitState* g = busy.findUnit(guardBusy))
                    g->guardWaitTicks = 0;
                updateGuardReturn(busy);
            }
            const UnitState* gb = busy.findUnit(guardBusy);
            runner.check("охрана: занятая клетка — новая позиция после 3 попыток",
                         gb && gb->guardX == 12 && gb->guardY == 10);
        }

        // Оглядывание можно отключить для фоновой битвы меню.
        {
            Content flat = content;
            flat.map.width = 24;
            flat.map.height = 24;
            flat.map.tiles.assign(24 * 24, 1);
            SimState idle = initSim(flat, simSeed);
            idle.aiEnabled = 0;
            idle.playerSide = 0;
            idle.idleLookEnabled = false;
            idle.units.clear();
            idle.buildings.clear();

            UnitState u;
            u.id = idle.nextUnitId++;
            u.type = 3;
            u.owner = 0;
            u.hp = 100;
            u.alive = true;
            u.action = UnitAction::Idle;
            u.direction = 3;
            u.x = 10 * kCellUnits + kCellUnits / 2;
            u.y = 10 * kCellUnits + kCellUnits / 2;
            idle.units.push_back(u);
            idle.rebuildOccupancy();

            for (int t = 0; t < 200; ++t) stepSim(idle, flat);
            const UnitState* after = idle.findUnit(u.id);
            runner.check("оглядывание: в демо отключено",
                         after && after->direction == 3);
        }
    }

    // 70. Дальнобойные бьют через своих; катапульта не бьёт, если свои
    // в 3x3 вокруг цели, и не стреляет в мёртвой зоне; враг выбирает
    // ближайшего (переднего) бойца.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 20;
        flat.map.tiles.assign(24 * 20, 1);
        auto makeSim = [&]() {
            SimState s = initSim(flat, simSeed);
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.units.clear();
            s.buildings.clear();
            return s;
        };
        auto add = [](SimState& s, int type, int owner, int cx, int cy,
                      int hp) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = cx * kCellUnits + kCellUnits / 2;
            u.y = cy * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.alive = true;
            s.units.push_back(u);
            return u.id;
        };

        // Лучник стреляет через своего мечника.
        SimState archerSim = makeSim();
        const int archer = add(archerSim, 3, 0, 8, 10, 60);
        const int shieldMan = add(archerSim, 4, 0, 10, 10, 70);
        const int foe = add(archerSim, 13, 1, 12, 10, 200);
        for (int id : {shieldMan, foe}) {
            if (UnitState* u = archerSim.findUnit(id))
                u->stance = UnitStance::MoveOnly;
        }
        orderAttack(archerSim, archer, foe);
        for (int t = 0; t < 80; ++t) stepSim(archerSim, flat);
        const UnitState* foeAfter = archerSim.findUnit(foe);
        const UnitState* archerAfter = archerSim.findUnit(archer);
        runner.check("лучники: стреляют через своих",
                     foeAfter && foeAfter->hp < 200 && archerAfter);

        // Маг тоже стреляет через своего мечника.
        SimState mageSim = makeSim();
        const int mage = add(mageSim, 6, 0, 8, 10, 50);
        const int mageShield = add(mageSim, 4, 0, 10, 10, 70);
        const int mageFoe = add(mageSim, 13, 1, 12, 10, 200);
        for (int id : {mageShield, mageFoe}) {
            if (UnitState* u = mageSim.findUnit(id))
                u->stance = UnitStance::MoveOnly;
        }
        orderAttack(mageSim, mage, mageFoe);
        for (int t = 0; t < 100; ++t) stepSim(mageSim, flat);
        const UnitState* mageFoeAfter = mageSim.findUnit(mageFoe);
        runner.check("маги: стреляют через своих",
                     mageFoeAfter && mageFoeAfter->hp < 200);

        // Катапульта не стреляет при своём в 3x3 вокруг цели.
        SimState catSim = makeSim();
        const int cat = add(catSim, 7, 0, 5, 10, 200);
        const int catFoe = add(catSim, 13, 1, 12, 10, 500);
        const int catAlly = add(catSim, 4, 0, 12, 11, 70);
        for (int id : {catFoe, catAlly}) {
            if (UnitState* u = catSim.findUnit(id))
                u->stance = UnitStance::MoveOnly;
        }
        // Проверяем консервативный режим «не стрелять при своих в 3x3».
        catSim.siegeBehavior = 2;
        orderAttack(catSim, cat, catFoe);
        for (int t = 0; t < 100; ++t) stepSim(catSim, flat);
        const UnitState* catFoeBlocked = catSim.findUnit(catFoe);
        runner.check("катапульта: свой в 3x3 блокирует выстрел",
                     catFoeBlocked && catFoeBlocked->hp == 500);
        if (UnitState* ally = catSim.findUnit(catAlly)) ally->alive = false;
        for (int t = 0; t < 200; ++t) stepSim(catSim, flat);
        const UnitState* catFoeFree = catSim.findUnit(catFoe);
        runner.check("катапульта: после ухода своего стреляет",
                     catFoeFree && catFoeFree->hp < 500);

        // Мёртвая зона 0..2 клетки у катапульты игрока.
        SimState deadSim = makeSim();
        const int deadCat = add(deadSim, 7, 0, 5, 10, 200);
        const int deadFoe = add(deadSim, 13, 1, 7, 10, 500);
        if (UnitState* u = deadSim.findUnit(deadFoe))
            u->stance = UnitStance::MoveOnly;
        orderAttack(deadSim, deadCat, deadFoe);
        for (int t = 0; t < 100; ++t) stepSim(deadSim, flat);
        const UnitState* deadFoeAfter = deadSim.findUnit(deadFoe);
        const UnitState* deadCatAfter = deadSim.findUnit(deadCat);
        runner.check("катапульта: из мёртвой зоны отходит и стреляет",
                     deadFoeAfter && deadFoeAfter->hp < 500 &&
                         deadCatAfter && deadCatAfter->x / kCellUnits < 5);

        // Враг выбирает ближайшего переднего бойца, а не лучника сзади.
        SimState targetSim = makeSim();
        const int frontMan = add(targetSim, 4, 0, 10, 10, 70);
        const int backArcher = add(targetSim, 3, 0, 8, 10, 60);
        const int enemy = add(targetSim, 13, 1, 13, 10, 70);
        for (int id : {frontMan, backArcher}) {
            if (UnitState* u = targetSim.findUnit(id))
                u->stance = UnitStance::MoveOnly;
        }
        targetSim.rebuildOccupancy();
        updateCombat(targetSim, flat);
        const UnitState* enemyAfterTarget = targetSim.findUnit(enemy);
        runner.check("враг: ближайший передний боец приоритетнее лучника",
                     enemyAfterTarget &&
                         enemyAfterTarget->targetId == frontMan);

        // Настройка поведения «Автоатака зданий»: только для юнитов
        // игрока, только простой боевой юнит, радиус — скан юнита.
        SimState buildingOnSim = makeSim();
        const int buildingArcher = add(buildingOnSim, 3, 0, 5, 10, 60);
        BuildingState autoBld;
        autoBld.id = buildingOnSim.nextBuildingId++;
        autoBld.type = 0;
        autoBld.owner = 1;
        autoBld.cx = 6;
        autoBld.cy = 10;
        autoBld.size = 1;
        autoBld.hp = 500;
        autoBld.alive = true;
        buildingOnSim.buildings.push_back(autoBld);
        buildingOnSim.autoAttackBuildings = true;
        buildingOnSim.rebuildOccupancy();
        updateCombat(buildingOnSim, flat);
        const UnitState* buildingArcherAfter =
            buildingOnSim.findUnit(buildingArcher);
        runner.check("автоатака зданий: вкл — стрелок берёт здание",
                     buildingArcherAfter &&
                         buildingArcherAfter->targetBuildingId == autoBld.id);

        SimState buildingOffSim = makeSim();
        const int buildingArcherOff = add(buildingOffSim, 3, 0, 5, 10, 60);
        BuildingState offBld = autoBld;
        offBld.id = buildingOffSim.nextBuildingId++;
        buildingOffSim.buildings.push_back(offBld);
        buildingOffSim.autoAttackBuildings = false;
        buildingOffSim.rebuildOccupancy();
        updateCombat(buildingOffSim, flat);
        const UnitState* buildingArcherOffAfter =
            buildingOffSim.findUnit(buildingArcherOff);
        runner.check("автоатака зданий: выкл — здание не берётся",
                     buildingArcherOffAfter &&
                         buildingArcherOffAfter->targetBuildingId < 0 &&
                         buildingArcherOffAfter->targetId < 0);

        SimState buildingPrioSim = makeSim();
        const int buildingPrioArcher = add(buildingPrioSim, 3, 0, 5, 10, 60);
        const int buildingPrioFoe = add(buildingPrioSim, 13, 1, 5, 9, 200);
        BuildingState prioBld = autoBld;
        prioBld.id = buildingPrioSim.nextBuildingId++;
        buildingPrioSim.buildings.push_back(prioBld);
        buildingPrioSim.autoAttackBuildings = true;
        buildingPrioSim.rebuildOccupancy();
        updateCombat(buildingPrioSim, flat);
        const UnitState* buildingPrioAfter =
            buildingPrioSim.findUnit(buildingPrioArcher);
        runner.check("автоатака зданий: враг в радиусе важнее здания",
                     buildingPrioAfter &&
                         buildingPrioAfter->targetId == buildingPrioFoe &&
                         buildingPrioAfter->targetBuildingId < 0);
    }

    // 73. ИИ-маг с raise_dead сам поднимает скелет из трупа в радиусе поиска.
    {
        auto aiRaises = [&](int casterType, AiRole role, bool learned = true) {
            Content flat = content;
            flat.map.width = 16;
            flat.map.height = 16;
            flat.map.tiles.assign(16 * 16, 1);
            flat.map.units.clear();
            flat.buildings.clear();

            SimState sim = initSim(flat, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 1;
            sim.playerSide = 0;
            sim.research[1].cleric = learned ? 1 : 0;
            auto addUnit = [&](int type, int owner, int x, int y,
                               AiRole unitRole, int hp, int mana) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.aiRole = unitRole;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.mana = mana;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            const int mage = addUnit(casterType, 1, 5, 5, role, 500, 120);
            (void)mage;
            const int corpseId = addUnit(4, 0, 7, 5, AiRole::Guard, 500, 0);
            UnitState* corpse = sim.findUnit(corpseId);
            corpse->alive = false;
            corpse->hp = 0;
            corpse->action = UnitAction::Dead;
            corpse->corpseView = 7;
            corpse->corpseTicks = 100000;
            sim.rebuildOccupancy();

            bool skeleton = false;
            bool corpseUsed = false;
            bool summonedFlag = false;
            int skeletonMana = -1;
            for (int t = 0; t < 400; ++t) {
                stepSim(sim, flat);
                for (const UnitState& u : sim.units)
                    if (u.alive && u.owner == 1 && u.type == 19) {
                        skeleton = true;
                        summonedFlag = summonedFlag || u.summoned;
                        skeletonMana = u.mana;
                    }
                const UnitState* c = sim.findUnit(corpseId);
                if (!c || c->corpseView < 0) corpseUsed = true;
                if (skeleton && corpseUsed) break;
            }
            bool ttlDecays = false;
            if (skeleton && summonedFlag) {
                for (int t = 0; t < 6 && !ttlDecays; ++t) {
                    stepSim(sim, flat);
                    for (const UnitState& u : sim.units)
                        if (u.alive && u.owner == 1 && u.type == 19 &&
                            u.mana < skeletonMana)
                            ttlDecays = true;
                }
            }
            return skeleton && corpseUsed && summonedFlag && ttlDecays;
        };
        runner.check("ИИ: некромант поднимает скелет из трупа",
                     aiRaises(14, AiRole::ClericAttack));
        runner.check("ИИ: волшебник не поднимает скелет",
                     !aiRaises(6, AiRole::WizardAttack));
        runner.check("ИИ: варлок не поднимает скелет",
                     !aiRaises(15, AiRole::WizardAttack));
        runner.check("ИИ: некромант без заклинания 19 не поднимает",
                     !aiRaises(14, AiRole::ClericAttack, false));
    }

    // 74. Маги кунгов используют штатный магический выстрел: по оригиналу
    // некромант — 1, варлок — 2; теперь он проходит автоскан ИИ.
    {
        auto aiMageShoots = [&](int casterType, AiRole role) {
            Content flat = content;
            flat.map.width = 16;
            flat.map.height = 16;
            flat.map.tiles.assign(16 * 16, 1);
            flat.map.units.clear();
            flat.buildings.clear();

            SimState sim = initSim(flat, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 0;
            sim.playerSide = 0;
            sim.mageBehavior = 2;  // режим C: не пропускать не-стражей
            auto addUnit = [&](int type, int owner, int x, int y,
                               AiRole unitRole, int hp, int mana) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.aiRole = unitRole;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.mana = mana;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            (void)addUnit(casterType, 1, 5, 5, role, 500, 240);
            const int foe = addUnit(4, 0, 8, 5, AiRole::Guard, 500, 0);
            sim.findUnit(foe)->stance = UnitStance::MoveOnly;
            sim.rebuildOccupancy();
            bool hurt = false;
            for (int t = 0; t < 200; ++t) {
                stepSim(sim, flat);
                const UnitState* f = sim.findUnit(foe);
                if (f && f->hp < 500) {
                    hurt = true;
                    break;
                }
            }
            return hurt;
        };
        runner.check("ИИ: некромант бьёт магией",
                     aiMageShoots(14, AiRole::ClericAttack));
        runner.check("ИИ: варлок бьёт магией",
                     aiMageShoots(15, AiRole::WizardAttack));
    }

    // 75. Трусливые ИИ-маги: при враге ближе 10 — 1/2 отход на безопасную
    // дистанцию, 1/2 остановка; отход не перебивается автоатакой, лечение
    // во время удержания остаётся доступным.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();

        auto makeScary = [&](std::uint32_t seed) {
            SimState sim = initSim(flat, seed);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 1;
            sim.playerSide = 0;
            sim.mageBehavior = 2;
            auto add = [&](int type, int owner, int x, int y,
                           AiRole role, int hp, int mana) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.aiRole = role;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.mana = mana;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            const int mage = add(6, 1, 8, 8, AiRole::WizardAttack, 500, 0);
            const int foe = add(4, 0, 12, 8, AiRole::Guard, 500, 0);
            sim.findUnit(foe)->stance = UnitStance::MoveOnly;
            UnitState* m = sim.findUnit(mage);
            m->action = UnitAction::Move;
            m->targetX = 12;
            m->targetY = 8;
            sim.rebuildOccupancy();
            return sim;
        };

        constexpr int kSeeds = 32;
        int retreats = 0;
        int stops = 0;
        int holds = 0;
        for (int i = 0; i < kSeeds; ++i) {
            SimState sim = makeScary(simSeed + 500u + std::uint32_t(i));
            updateAI(sim, flat);
            const UnitState* m = nullptr;
            for (const UnitState& u : sim.units)
                if (u.owner == 1 && u.type == 6) {
                    m = &u;
                    break;
                }
            if (!m) continue;
            if (m->aiHoldTicks > 0) ++holds;
            if (m->action == UnitAction::Move)
                ++retreats;
            else if (m->action == UnitAction::Idle)
                ++stops;
        }
        runner.check("ИИ: маг при враге ближе 10 отходит или остановлен",
                     holds == kSeeds && retreats > 0 && stops > 0);

        bool retreatKept = false;
        for (int i = 0; i < kSeeds && !retreatKept; ++i) {
            SimState sim = makeScary(simSeed + 500u + std::uint32_t(i));
            updateAI(sim, flat);
            UnitState* m = nullptr;
            for (UnitState& u : sim.units)
                if (u.owner == 1 && u.type == 6) {
                    m = &u;
                    break;
                }
            if (!m || m->action != UnitAction::Move) continue;
            const int d = std::max(std::abs(m->targetX - 12),
                                   std::abs(m->targetY - 8));
            bool ok = d >= 10;
            for (int t = 0; t < 2 && ok; ++t) {
                const int id = m->id;
                stepSim(sim, flat);
                m = sim.findUnit(id);
                if (!m || m->targetId >= 0 ||
                    m->action == UnitAction::Attack || m->aiHoldTicks <= 0)
                    ok = false;
            }
            if (ok) retreatKept = true;
        }
        runner.check("ИИ: отход мага не перебивается автоатакой",
                     retreatKept);

        bool waitedAtRange = false;
        for (int i = 0; i < kSeeds && !waitedAtRange; ++i) {
            SimState sim = makeScary(simSeed + 500u + std::uint32_t(i));
            updateAI(sim, flat);
            UnitState* m = nullptr;
            for (UnitState& u : sim.units)
                if (u.owner == 1 && u.type == 6) {
                    m = &u;
                    break;
                }
            if (!m || m->action != UnitAction::Move) continue;
            bool ok = true;
            for (int t = 0; t < 220 && ok; ++t) {
                const int id = m->id;
                stepSim(sim, flat);
                m = sim.findUnit(id);
                if (!m || m->targetId >= 0 ||
                    m->action == UnitAction::Attack)
                    ok = false;
            }
            if (ok && m && m->aiHoldTicks > 0) waitedAtRange = true;
        }
        runner.check("ИИ: трусливый маг ждёт, а не дёргается",
                     waitedAtRange);

        SimState healSim = initSim(flat, simSeed + 9001u);
        healSim.units.clear();
        healSim.buildings.clear();
        healSim.aiEnabled = 1;
        healSim.playerSide = 0;
        healSim.mageBehavior = 2;
        healSim.research[1].cleric = 1;
        auto addHeal = [&](int type, int owner, int x, int y,
                           AiRole role, int hp, int mana) {
            UnitState u;
            u.id = healSim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            healSim.units.push_back(u);
            return u.id;
        };
        const int healer =
            addHeal(5, 1, 8, 8, AiRole::ClericAttack, 500, 240);
        const int wounded = addHeal(4, 1, 10, 8, AiRole::Guard, 30, 0);
        const int foe = addHeal(4, 0, 15, 8, AiRole::Guard, 500, 0);
        healSim.findUnit(foe)->stance = UnitStance::MoveOnly;
        healSim.findUnit(healer)->aiHoldTicks = 160;
        healSim.rebuildOccupancy();
        updateAI(healSim, flat);
        const UnitState* afterHeal = healSim.findUnit(wounded);
        runner.check("ИИ: трусливый маг лечит во время удержания",
                     afterHeal && afterHeal->hp > 30);
    }

    // 76. Некромант поднимает труп с расстояния 3 клетки, даже если клетка
    // трупа занята живым врагом: нужна достижимая клетка в радиусе raiseRange.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();

        SimState sim = initSim(flat, simSeed + 9100u);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.research[1].cleric = 1;
        sim.mageBehavior = 2;
        auto addUnit = [&](int type, int owner, int x, int y,
                           AiRole role, int hp, int mana) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        (void)addUnit(14, 1, 5, 5, AiRole::ClericAttack, 500, 120);
        const int corpseId = addUnit(4, 0, 9, 5, AiRole::Guard, 500, 0);
        UnitState* corpse = sim.findUnit(corpseId);
        corpse->alive = false;
        corpse->hp = 0;
        corpse->action = UnitAction::Dead;
        corpse->corpseView = 7;
        corpse->corpseTicks = 100000;
        const int occupier = addUnit(4, 0, 9, 5, AiRole::Guard, 500, 0);
        sim.findUnit(occupier)->stance = UnitStance::MoveOnly;
        sim.rebuildOccupancy();

        bool skeleton = false;
        bool corpseUsed = false;
        for (int t = 0; t < 400; ++t) {
            stepSim(sim, flat);
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == 1 && u.type == 19)
                    skeleton = true;
            const UnitState* c = sim.findUnit(corpseId);
            if (!c || c->corpseView < 0) corpseUsed = true;
            if (skeleton && corpseUsed) break;
        }
        runner.check("ИИ: некромант поднимает скелет с расстояния 3 клетки",
                     skeleton && corpseUsed);
    }

    // 77. Недостижимое здание не должно навсегда оставлять ИИ-мага в Attack:
    // он освобождается для поддержки и может поднять труп на своей стороне.
    {
        Content wallMap = content;
        wallMap.map.width = 16;
        wallMap.map.height = 16;
        wallMap.map.tiles.assign(16 * 16, 1);
        for (int y = 0; y < 16; ++y)
            wallMap.map.tiles[std::size_t(y) * 16 + 10] = 62;
        wallMap.map.units.clear();
        wallMap.buildings.clear();

        SimState sim = initSim(wallMap, simSeed + 9200u);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.research[1].cleric = 1;
        sim.mageBehavior = 2;
        auto addUnit = [&](int type, int owner, int x, int y,
                           AiRole role, int hp, int mana) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.aiRole = role;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            sim.units.push_back(u);
            return u.id;
        };
        const int mage = addUnit(14, 1, 5, 5, AiRole::ClericAttack, 500, 120);
        const int corpseId = addUnit(4, 0, 7, 5, AiRole::Guard, 500, 0);
        UnitState* corpse = sim.findUnit(corpseId);
        corpse->alive = false;
        corpse->hp = 0;
        corpse->action = UnitAction::Dead;
        corpse->corpseView = 7;
        corpse->corpseTicks = 100000;
        BuildingState target;
        target.id = sim.nextBuildingId++;
        target.type = 0;
        target.owner = 0;
        target.cx = 12;
        target.cy = 8;
        target.size = 1;
        target.hp = 500;
        target.alive = true;
        sim.buildings.push_back(target);
        sim.rebuildOccupancy();
        const bool ordered = orderAttackBuilding(sim, mage, target.id);
        bool skeleton = false;
        for (int t = 0; t < 400 && !skeleton; ++t) {
            stepSim(sim, wallMap);
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == 1 && u.type == 19) skeleton = true;
        }
        runner.check("ИИ: некромант с недостижимым зданием поднимает труп",
                     ordered && skeleton);
    }

    // 78. Устаревшая цель-юнит после неудачного подхода не должна
    // парализовать бойца: ИИ и авто-цель игрока перевыбирают ближнего врага.
    {
        Content wallMap = content;
        wallMap.map.width = 16;
        wallMap.map.height = 16;
        wallMap.map.tiles.assign(16 * 16, 1);
        for (int y = 0; y < 16; ++y)
            wallMap.map.tiles[std::size_t(y) * 16 + 9] = 62;
        wallMap.map.units.clear();
        wallMap.buildings.clear();

        auto runStaleTarget = [&](bool aiUnit) -> bool {
            SimState sim = initSim(wallMap, simSeed + (aiUnit ? 9300u : 9301u));
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = aiUnit ? 1 : 0;
            sim.playerSide = 0;
            auto addUnit = [&](int owner, int x, int y, AiRole role) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = 4;
                u.owner = owner;
                u.aiRole = role;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = 500;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            const int ownOwner = aiUnit ? 1 : 0;
            const int foeOwner = aiUnit ? 0 : 1;
            const int warrior = addUnit(
                ownOwner, 5, 5,
                aiUnit ? AiRole::Attacker : AiRole::Guard);
            const int nearFoe = addUnit(foeOwner, 6, 5, AiRole::Guard);
            const int farFoe = addUnit(foeOwner, 12, 5, AiRole::Guard);
            sim.findUnit(nearFoe)->stance = UnitStance::MoveOnly;
            sim.findUnit(farFoe)->stance = UnitStance::MoveOnly;
            UnitState* me = sim.findUnit(warrior);
            me->targetId = farFoe;
            me->action = UnitAction::Idle;
            me->timer = 0;
            me->autoTarget = !aiUnit;
            sim.rebuildOccupancy();
            for (int t = 0; t < 60; ++t) stepSim(sim, wallMap);
            const UnitState* near = sim.findUnit(nearFoe);
            return near && near->hp < 500;
        };
        runner.check("ИИ: воин с устаревшей целью переключается на ближнего врага",
                     runStaleTarget(true));
        runner.check("игрок: авто-цель переключается на ближнего врага",
                     runStaleTarget(false));
    }

    // 79. Стрелки игрока: базовый scan == attack_range; после 2 с стоянки
    // (101-й тик без движения) оба радиуса получают +1.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();

        bool baseEqual = true;
        for (int type : {3, 5, 6, 12, 14, 15}) {
            const UnitStats* st = content.rules.unit(type);
            if (!st || st->scan != attackRangeCells(content, type))
                baseEqual = false;
        }
        const UnitStats* catapult = content.rules.unit(7);
        const UnitStats* gnawer = content.rules.unit(26);
        runner.check("данные: scan == attack_range у стрелков игрока",
                     baseEqual && catapult && catapult->scan == 8 &&
                         attackRangeCells(content, 7) == 8 && gnawer &&
                         gnawer->scan == 3 &&
                         attackRangeCells(content, 26) == 1);

        auto makeArcher = [&]() {
            SimState sim = initSim(flat, simSeed + 9400u);
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 0;
            sim.playerSide = 0;
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = 3;
            u.owner = 0;
            u.x = 5 * kCellUnits + kCellUnits / 2;
            u.y = 5 * kCellUnits + kCellUnits / 2;
            u.hp = 60;
            u.alive = true;
            sim.units.push_back(u);
            sim.rebuildOccupancy();
            return sim;
        };

        SimState sim = makeArcher();
        const int archer = sim.units[0].id;
        sim.findUnit(archer)->standTicks = 99;
        stepSim(sim, flat);
        const UnitState* a100 = sim.findUnit(archer);
        const bool noBonusAt100 =
            a100 && a100->standTicks == 100 &&
            !hasStandingShooterBonus(sim, flat, *a100) &&
            unitAttackRange(sim, flat, *a100) == 4;
        stepSim(sim, flat);
        const UnitState* a101 = sim.findUnit(archer);
        const bool bonusAt101 =
            a101 && a101->standTicks == 101 &&
            hasStandingShooterBonus(sim, flat, *a101) &&
            unitAttackRange(sim, flat, *a101) == 5;
        runner.check("стрелок: после 2 с стоянки дальность +1",
                     noBonusAt100 && bonusAt101);

        const bool moveOrdered = orderMove(sim, archer, 8, 5);
        stepSim(sim, flat);
        const UnitState* afterMove = sim.findUnit(archer);
        const bool resetOnMove =
            moveOrdered && afterMove && afterMove->standTicks == 0 &&
            !hasStandingShooterBonus(sim, flat, *afterMove) &&
            unitAttackRange(sim, flat, *afterMove) == 4;
        runner.check("стрелок: движение сбрасывает бонус стоянки",
                     resetOnMove);

        UnitState testUnit;
        testUnit.alive = true;
        testUnit.owner = 0;
        testUnit.standTicks = 101;
        testUnit.type = 7;
        const bool catapultNoBonus =
            !hasStandingShooterBonus(sim, flat, testUnit) &&
            unitAttackRange(sim, flat, testUnit) == 8;
        testUnit.type = 26;
        const bool gnawerNoBonus =
            !hasStandingShooterBonus(sim, flat, testUnit) &&
            unitAttackRange(sim, flat, testUnit) == 1;
        testUnit.type = 3;
        testUnit.owner = 1;
        const bool aiNoBonus =
            !hasStandingShooterBonus(sim, flat, testUnit) &&
            unitAttackRange(sim, flat, testUnit) == 4;
        runner.check("стоянка: катапульта, стеногрыз и ИИ без бонуса",
                     catapultNoBonus && gnawerNoBonus && aiNoBonus);

        SimState duel = initSim(flat, simSeed + 9401u);
        duel.units.clear();
        duel.buildings.clear();
        duel.aiEnabled = 0;
        duel.playerSide = 0;
        auto addDuel = [&](int type, int owner, int x, int y) {
            UnitState u;
            u.id = duel.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = 500;
            u.alive = true;
            duel.units.push_back(u);
            return u.id;
        };
        const int duelArcher = addDuel(3, 0, 5, 5);
        const int duelFoe = addDuel(4, 1, 10, 5);
        duel.findUnit(duelFoe)->stance = UnitStance::MoveOnly;
        duel.findUnit(duelArcher)->standTicks = 100;
        duel.rebuildOccupancy();
        updateCombat(duel, flat);
        const bool noDetectAt100 =
            duel.findUnit(duelArcher)->targetId < 0;
        duel.findUnit(duelArcher)->standTicks = 101;
        updateCombat(duel, flat);
        const bool detectAt101 =
            duel.findUnit(duelArcher)->targetId == duelFoe;
        runner.check("автоскан: стоящий стрелок обнаруживает на attack_range+1",
                     noDetectAt100 && detectAt101);
    }

    // 79a. cARC: отдельные таблицы tARChu/tARCkg для людей и кунгов.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();

        struct ExpectedRow {
            int type;
            int owner;
            int damage[3];
            int range[3];
            int scan[3];
        };
        const ExpectedRow rows[] = {
            {3, 0, {3, 4, 5}, {4, 4, 4}, {4, 4, 4}},
            {12, 1, {4, 6, 6}, {3, 3, 4}, {3, 3, 4}},
        };
        bool allRows = true;
        for (const ExpectedRow& row : rows) {
            for (int level = 0; level <= 2; ++level) {
                SimState s = initSim(
                    flat, simSeed + 29500u +
                              static_cast<unsigned>(row.type * 10 + level));
                s.units.clear();
                s.buildings.clear();
                s.playerSide = 0;
                s.aiEnabled = 0;
                s.research[row.owner].archer = level;
                UnitState u;
                u.id = s.nextUnitId++;
                u.type = row.type;
                u.owner = row.owner;
                u.x = 5 * kCellUnits + kCellUnits / 2;
                u.y = 5 * kCellUnits + kCellUnits / 2;
                u.hp = 60;
                u.alive = true;
                s.units.push_back(u);
                const int damage = effectiveShot(s, flat, u);
                const int range = unitAttackRange(s, flat, u);
                const int scan = unitDetectionRadius(s, flat, u);
                if (damage != row.damage[level] ||
                    range != row.range[level] || scan != row.scan[level]) {
                    allRows = false;
                    std::printf(
                        "  cARC type=%d level=%d: dmg=%d range=%d scan=%d\n",
                        row.type, level, damage, range, scan);
                }
            }
        }
        runner.check("cARC: таблицы людей и кунгов по уровням 0..2",
                     allRows);

        SimState standing = initSim(flat, simSeed + 29600u);
        standing.units.clear();
        standing.buildings.clear();
        standing.playerSide = 0;
        standing.aiEnabled = 0;
        standing.research[0].archer = 1;
        UnitState u;
        u.id = standing.nextUnitId++;
        u.type = 3;
        u.owner = 0;
        u.x = 5 * kCellUnits + kCellUnits / 2;
        u.y = 5 * kCellUnits + kCellUnits / 2;
        u.hp = 60;
        u.alive = true;
        u.standTicks = kStandingRangeBonusTicks + 1;
        standing.units.push_back(u);
        runner.check("cARC: бонус стоянки +1 поверх дальности уровня",
                     unitAttackRange(standing, flat, u) == 5 &&
                         unitDetectionRadius(standing, flat, u) == 5);

        auto fogReaches = [&](int level, int reach) {
            SimState s = initSim(flat, simSeed + 29700u +
                                           static_cast<unsigned>(level));
            s.units.clear();
            s.buildings.clear();
            s.playerSide = 0;
            s.aiEnabled = 0;
            s.research[0].archer = level;
            UnitState kung;
            kung.id = s.nextUnitId++;
            kung.type = 12;
            kung.owner = 0;
            kung.x = 5 * kCellUnits + kCellUnits / 2;
            kung.y = 5 * kCellUnits + kCellUnits / 2;
            kung.hp = 60;
            kung.alive = true;
            s.units.push_back(kung);
            FogState f;
            if (!initFog(f, 24, 16)) return false;
            updateFog(f, s, flat, 0);
            return fogVisible(f, 5 + reach, 5) &&
                   fogVisible(f, 5 + reach + 1, 5) &&
                   !fogVisible(f, 5 + reach + 2, 5);
        };
        runner.check("cARC: research.scan меняет радиус тумана кунгов",
                     fogReaches(0, 3) && fogReaches(2, 4));
    }

    // 80. Новая волна будит только мага, реально вошедшего в неё: другой
    // удерживаемый маг не должен дёргаться вперёд на каждой волне.
    {
        Content wave = content;
        wave.map.width = 16;
        wave.map.height = 16;
        wave.map.tiles.assign(16 * 16, 1);
        wave.map.units.clear();
        wave.buildings.clear();
        wave.mission.human = 0;
        wave.limits.valid = true;
        wave.limits.sides[0].maxCleric = 1;
        wave.limits.sides[1].maxCleric = 1;

        wave.limits.sides[1].maxWizard = 1;
        bool released = false;
        bool keptOthers = true;
        for (int attempt = 0; attempt < 64 && !released; ++attempt) {
            SimState sim =
                initSim(wave, simSeed + 9500u + std::uint32_t(attempt));
            sim.units.clear();
            sim.buildings.clear();
            sim.aiEnabled = 1;
            sim.playerSide = 0;
            sim.outcome = MissionOutcome::None;
            const int aiSide = sim.aiSide();
            auto addUnit = [&](int type, int owner, int x, int y,
                               AiRole role, int hp, int mana) {
                UnitState u;
                u.id = sim.nextUnitId++;
                u.type = type;
                u.owner = owner;
                u.aiRole = role;
                u.x = x * kCellUnits + kCellUnits / 2;
                u.y = y * kCellUnits + kCellUnits / 2;
                u.hp = hp;
                u.mana = mana;
                u.alive = true;
                sim.units.push_back(u);
                return u.id;
            };
            const int guardNecro =
                addUnit(14, aiSide, 3, 3, AiRole::ClericGuard, 60, 0);
            const int guardWarlock =
                addUnit(15, aiSide, 4, 3, AiRole::WizardGuard, 50, 0);
            const int attackMage =
                addUnit(15, aiSide, 5, 3, AiRole::ClericAttack, 50, 0);
            const int foe = addUnit(4, 0, 13, 13, AiRole::Guard, 500, 0);
            sim.findUnit(foe)->stance = UnitStance::MoveOnly;
            BuildingState producer;
            producer.id = sim.nextBuildingId++;
            producer.type = 1;
            producer.owner = aiSide;
            producer.cx = 8;
            producer.cy = 8;
            producer.size = 1;
            producer.hp = 160;
            producer.alive = true;
            producer.buildProgress = 0;
            sim.buildings.push_back(producer);
            for (int id : {guardNecro, guardWarlock, attackMage})
                sim.findUnit(id)->aiHoldTicks = 160;
            sim.rebuildOccupancy();

            sim.ai[aiSide].waveRemaining = 1;
            sim.ai[aiSide].waveTimer = 0;
            // Однородную волну из мага код запрещает, но обычный бросок
            // типа волны может выбрать мага (ClericGuard/WizardGuard ->
            // WaveRecruit). Ищем такой детерминированный seed.
            sim.ai[aiSide].waveUnitType = -1;
            sim.tick = 5;
            updateAI(sim, wave);
            const UnitState* gn = sim.findUnit(guardNecro);
            const UnitState* gw = sim.findUnit(guardWarlock);
            const UnitState* atk = sim.findUnit(attackMage);
            if (!gn || !gw || !atk) continue;
            const int releasedCount =
                (gn->aiHoldTicks == 0 ? 1 : 0) +
                (gw->aiHoldTicks == 0 ? 1 : 0);
            if (releasedCount > 0) {
                released = true;
                keptOthers = releasedCount == 1 &&
                             atk->aiHoldTicks == 160 &&
                             (gn->aiHoldTicks > 0 || gw->aiHoldTicks > 0);
            }
        }
        runner.check("ИИ: новая волна будит только мага-участника",
                     released && keptOthers);
    }

    // 81. Hold должен сбрасывать не только путь, но и отложенный ход,
    // путевые точки, групповое ожидание и ответный удар.
    {
        UnitState u;
        u.stance = UnitStance::MoveOnly;
        u.action = UnitAction::Move;
        u.queuedMove = true;
        u.waypoints.emplace_back(7, 7);
        u.path.push_back(1);
        u.pathIndex = 1;
        u.targetX = 7;
        u.targetY = 7;
        u.groupMove = true;
        u.squadId = 5;
        u.groupOrderWaiting = true;
        u.groupOrderWait = 5;
        u.groupOrderWaitX = 6;
        u.groupOrderWaitY = 6;
        u.targetId = 12;
        u.targetBuildingId = 13;
        u.attackCellX = 4;
        u.attackCellY = 4;
        u.retaliateId = 14;
        u.autoTarget = true;
        u.autoIgnoreTargetId = 15;
        u.autoIgnoreTicks = 5;
        u.autoBlockedRetries = 2;
        u.attackPhase = 1;
        u.attackTicksLeft = 4;
        u.stuckTicks = 8;
        u.siegeForced = true;
        u.revertMoveOnlyOnArrive = true;
        applyHoldStance(u);
        runner.check("Hold: сбрасывает старые приказы и сохраняет стойку",
                     u.stance == UnitStance::Hold &&
                         u.action == UnitAction::Idle && !u.queuedMove &&
                         u.waypoints.empty() && u.path.empty() &&
                         u.pathIndex == 0 && u.targetX == -1 &&
                         u.targetY == -1 && !u.groupMove &&
                         u.squadId == -1 && !u.groupOrderWaiting &&
                         u.groupOrderWait == 0 &&
                         u.groupOrderWaitX == -1 &&
                         u.groupOrderWaitY == -1 && u.targetId == -1 &&
                         u.targetBuildingId == -1 && u.attackCellX == -1 &&
                         u.attackCellY == -1 && u.retaliateId == -1 &&
                         !u.autoTarget && u.autoIgnoreTargetId == -1 &&
                         u.autoIgnoreTicks == 0 &&
                         u.autoBlockedRetries == 0 && u.attackPhase == 0 &&
                         u.attackTicksLeft == 0 && u.stuckTicks == 0 &&
                         !u.siegeForced &&
                         !u.revertMoveOnlyOnArrive);
    }

    // 82. hmaxC/hmaxW — предел ветки исследований, а не стартовый уровень.
    // На hmaxC=1 лечение сначала не изучено; исследование в церкви его
    // открывает, а иконки заклинаний остаются 45/46/47.
    {
        Content tech = content;
        tech.limits.valid = true;
        tech.limits.sides[0].maxCleric = 1;
        tech.limits.sides[0].maxWizard = 1;
        tech.limits.sides[1].maxCleric = 1;
        tech.limits.sides[1].maxWizard = 1;
        tech.mission.human = 0;
        SimState sim = initSim(tech, simSeed + 9600u);
        sim.playerSide = 0;
        sim.outcome = MissionOutcome::None;
        const bool startsLocked =
            researchLevel(sim, 0, 4) == 0 &&
            researchLevel(sim, 0, 5) == 0;
        UnitState priest;
        priest.id = sim.nextUnitId++;
        priest.type = 5;
        priest.owner = 0;
        priest.x = 5 * kCellUnits + kCellUnits / 2;
        priest.y = 5 * kCellUnits + kCellUnits / 2;
        priest.hp = 60;
        priest.mana = 240;
        priest.alive = true;
        sim.units.push_back(priest);
        sim.rebuildOccupancy();
        bool initialNoSpells = true;
        for (const CmdButton& cb :
             buildCommands(sim, tech, {priest.id}, -1, 0))
            if (cb.kind == CmdKind::Spell) initialNoSpells = false;

        const BuildingInfo* churchInfo = tech.rules.buildingByKey("church");
        int churchId = -1;
        if (churchInfo) {
            BuildingState church;
            church.id = sim.nextBuildingId++;
            church.type = churchInfo->id;
            church.owner = 0;
            church.alive = true;
            church.hp = churchInfo->health;
            church.buildProgress = 0;
            church.cx = 18;
            church.cy = 18;
            church.size = 3;
            sim.buildings.push_back(church);
            churchId = church.id;
        }
        int churchBefore = -1;
        if (churchId >= 0) {
            churchBefore = 0;
            for (const CmdButton& cb :
                 buildCommands(sim, tech, {}, churchId, 0))
                if (cb.kind == CmdKind::Research) ++churchBefore;
        }
        sim.pools[0].add(0, tech.resources.moneyIndex, 5000);
        std::string why;
        const bool started = requestResearch(sim, tech, 0, 4, &why);
        const bool timed = started && sim.researchTicks[4] == 120;
        for (int i = 0; i < 120; ++i) updateResearch(sim);
        const bool learned =
            researchLevel(sim, 0, 4) == 1;
        std::string whyAgain;
        const bool capped =
            !requestResearch(sim, tech, 0, 4, &whyAgain);
        runner.check("исследование: hmaxC=1 — лечение нужно изучить",
                     startsLocked && started && timed && learned && capped);

        const std::vector<CmdButton> cmds =
            buildCommands(sim, tech, {priest.id}, -1, 0);
        int healIcon = -1;
        int sightIcon = -1;
        int auraIcon = -1;
        bool healEnabled = false;
        for (const CmdButton& cb : cmds) {
            if (cb.kind != CmdKind::Spell) continue;
            if (cb.arg == 16) {
                healIcon = cb.icon;
                healEnabled = cb.enabled;
            } else if (cb.arg == 17) {
                sightIcon = cb.icon;
            } else if (cb.arg == 18) {
                auraIcon = cb.icon;
            }
        }
        int spellButtons = 0;
        for (const CmdButton& cb : cmds)
            if (cb.kind == CmdKind::Spell) ++spellButtons;
        runner.check("меню: неизученные и недоступные заклинания скрыты",
                     startsLocked && initialNoSpells && healIcon == 45 &&
                         healEnabled && sightIcon == -1 && auraIcon == -1 &&
                         spellButtons == 1 && churchBefore == 1);
        int churchAfter = -1;
        if (churchId >= 0) {
            churchAfter = 0;
            for (const CmdButton& cb :
                 buildCommands(sim, tech, {}, churchId, 0))
                if (cb.kind == CmdKind::Research) ++churchAfter;
        }
        runner.check("здание: изученное заклинание исчезает из меню",
                     churchAfter == 0);

        // При пределе 3 и всех изученных заклинаниях иконки снова
        // различаются: сердце 45, глаз 46, пояс 47.
        tech.limits.sides[0].maxCleric = 3;
        sim.research[0].cleric = 3;
        sightIcon = -1;
        auraIcon = -1;
        for (const CmdButton& cb :
             buildCommands(sim, tech, {priest.id}, -1, 0)) {
            if (cb.kind != CmdKind::Spell) continue;
            if (cb.arg == 17) sightIcon = cb.icon;
            if (cb.arg == 18) auraIcon = cb.icon;
        }
        runner.check("меню: у заклинаний священника иконки 45/46/47",
                     sightIcon == 46 && auraIcon == 47);
    }

    // 83. Лечение: эффект stars + звук; режим автоподдержки лечит/поднимает;
    // подсказки заклинаний содержат цену и двойной щелчок.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        flat.mission.human = 0;
        flat.limits.valid = true;
        flat.limits.sides[0].maxCleric = 3;
        flat.limits.sides[0].maxWizard = 3;
        flat.limits.sides[1].maxCleric = 3;
        flat.limits.sides[1].maxWizard = 3;

        auto makeSim = [&]() {
            SimState s = initSim(flat, simSeed + 9700u);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            s.research[0].cleric = 1;
            return s;
        };
        auto addUnit = [&](SimState& s, int type, int owner, int x, int y,
                           int hp, int mana) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            s.units.push_back(u);
            return u.id;
        };

        SimState sim = makeSim();
        const int priest = addUnit(sim, 5, 0, 5, 5, 60, 120);
        const int ally = addUnit(sim, 4, 0, 6, 5, 10, 0);
        sim.rebuildOccupancy();
        const bool healed =
            orderSpell(sim, flat, priest, 16, ally, 0, 0);
        const UnitState* healedAlly = sim.findUnit(ally);
        const int starSprite = flat.effects.spriteIndex("stars");
        bool hasStars = false;
        for (const ShotEffect& fx : sim.effects)
            if (fx.sprite == starSprite) hasStars = true;
        bool hasHealSound = false;
        for (int sid : sim.soundEvents)
            if (sid == 5) hasHealSound = true;
        runner.check("лечение: эффект stars и звук",
                     healed && healedAlly && healedAlly->hp > 10 &&
                         hasStars && hasHealSound);

        SimState healSim = makeSim();
        const int healer = addUnit(healSim, 5, 0, 5, 5, 60, 120);
        const int patient = addUnit(healSim, 4, 0, 6, 5, 10, 0);
        healSim.rebuildOccupancy();
        const bool healModeOn = toggleAutoSupport(healSim, healer, 16);
        const bool wrongMode =
            toggleAutoSupport(healSim, healer, 19);
        updateCombat(healSim, flat);
        const UnitState* patientAfter = healSim.findUnit(patient);
        const bool healedAuto =
            healModeOn && !wrongMode && patientAfter &&
            patientAfter->hp > 10 && healSim.findUnit(healer)->autoSupport;
        toggleAutoSupport(healSim, healer, 16);
        healSim.findUnit(patient)->hp = 10;
        updateCombat(healSim, flat);
        const bool offNoHeal =
            healSim.findUnit(patient)->hp == 10 &&
            !healSim.findUnit(healer)->autoSupport;
        runner.check("автоподдержка: священник лечит, выключение работает",
                     healedAuto && offNoHeal);

        // 83а. heal_max — лимит ЗА КАСТ, а не потолок здоровья цели.
        // Раньше hp>=64 у юнита с максимумом 120 считалось «цель здорова»,
        // а hp<64 у юнита с максимумом 60 перелечивался выше максимума.
        SimState highSim = makeSim();
        const int highPriest = addUnit(highSim, 5, 0, 5, 5, 60, 240);
        const int highAlly = addUnit(highSim, 8, 0, 6, 5, 10, 0);
        highSim.rebuildOccupancy();
        const bool highHealed =
            orderSpell(highSim, flat, highPriest, 16, highAlly, 0, 0);
        const UnitState* highAfter = highSim.findUnit(highAlly);
        runner.check(
            "лечение: не больше healMax за каст и не выше максимума",
            highHealed && highAfter && highAfter->hp == 74 &&
                highSim.findUnit(highPriest)->mana == 112);

        SimState lowMaxSim = makeSim();
        const int lowPriest = addUnit(lowMaxSim, 5, 0, 5, 5, 60, 120);
        const int lowAlly = addUnit(lowMaxSim, 3, 0, 6, 5, 56, 0);
        lowMaxSim.rebuildOccupancy();
        const bool lowHealed =
            orderSpell(lowMaxSim, flat, lowPriest, 16, lowAlly, 0, 0);
        const UnitState* lowAfter = lowMaxSim.findUnit(lowAlly);
        runner.check("лечение: не поднимает hp выше максимума цели",
                     lowHealed && lowAfter && lowAfter->hp == 60 &&
                         lowMaxSim.findUnit(lowPriest)->mana == 112);

        SimState autoHighSim = makeSim();
        const int autoHighPriest =
            addUnit(autoHighSim, 5, 0, 5, 5, 60, 120);
        const int autoHighAlly =
            addUnit(autoHighSim, 8, 0, 6, 5, 64, 0);
        autoHighSim.rebuildOccupancy();
        toggleAutoSupport(autoHighSim, autoHighPriest, 16);
        updateCombat(autoHighSim, flat);
        const UnitState* autoHighAfter = autoHighSim.findUnit(autoHighAlly);
        runner.check(
            "автолечение: союзник 64/120 не считается здоровым",
            autoHighAfter && autoHighAfter->hp == 120 &&
                autoHighSim.findUnit(autoHighPriest)->mana == 8);

        SimState raiseSim = makeSim();
        const int necro = addUnit(raiseSim, 14, 0, 5, 5, 60, 240);
        const int corpse = addUnit(raiseSim, 4, 0, 7, 5, 60, 0);
        UnitState* dead = raiseSim.findUnit(corpse);
        dead->alive = false;
        dead->hp = 0;
        dead->action = UnitAction::Dead;
        dead->corpseView = 7;
        dead->corpseTicks = 100000;
        raiseSim.rebuildOccupancy();
        const bool raiseModeOn = toggleAutoSupport(raiseSim, necro, 19);
        updateCombat(raiseSim, flat);
        const UnitState* raised = nullptr;
        for (const UnitState& u : raiseSim.units)
            if (u.alive && u.type == 19 && u.owner == 0) raised = &u;
        const UnitState* oldCorpse = raiseSim.findUnit(corpse);
        runner.check("автоподдержка: некромант поднимает «Скелеты» (19)",
                     raiseModeOn && raised && raised->alive &&
                         raised->type == 19 && raised->owner == 0 &&
                         raised->id != corpse && oldCorpse &&
                         !oldCorpse->alive && oldCorpse->corpseView < 0);

        // 83б. Регрессия кунг-игрока: автоподъём вражеского трупа создаёт
        // новый id, поэтому воин, добивавший врага, не продолжает бить уже
        // своего скелета.
        {
            SimState s = makeSim();
            s.playerSide = 1;
            s.research[1].cleric = 1;
            const int pNecro = addUnit(s, 14, 1, 5, 5, 60, 240);
            const int pWarrior = addUnit(s, 13, 1, 7, 5, 120, 0);
            const int pEnemy = addUnit(s, 4, 0, 8, 5, 120, 0);
            const bool targetSet = orderAttack(s, pWarrior, pEnemy);
            UnitState* enemy = s.findUnit(pEnemy);
            enemy->alive = false;
            enemy->hp = 0;
            enemy->action = UnitAction::Dead;
            enemy->corpseView = 7;
            enemy->corpseTicks = 100000;
            s.rebuildOccupancy();
            const bool raiseOn = toggleAutoSupport(s, pNecro, 19);
            updateCombat(s, flat);
            const UnitState* skel = nullptr;
            for (const UnitState& u : s.units)
                if (u.alive && u.type == 19 && u.owner == 1) skel = &u;
            const UnitState* old = s.findUnit(pEnemy);
            const UnitState* war = s.findUnit(pWarrior);
            const int skelId = skel ? skel->id : -1;
            const int skelHp0 = skel ? skel->hp : -1;
            const bool newId = skel && skel->id != pEnemy;
            const bool corpseGone =
                old && !old->alive && old->corpseView < 0;
            const bool notTargeted = war && war->targetId != skelId;
            for (int t = 0; t < 20 && skelId >= 0; ++t)
                stepSim(s, flat);
            const UnitState* skelAfter = s.findUnit(skelId);
            runner.check(
                "автоподъём: скелет получает новый id и не атакуется своим воином",
                raiseOn && targetSet && newId && corpseGone && notTargeted &&
                    skelAfter && skelAfter->alive && skelAfter->hp == skelHp0);
        }

        // 83в. Принудительная атака своего юнита (force=true) не снимается
        // новой проверкой смены владельца цели.
        {
            SimState s = makeSim();
            const int a = addUnit(s, 13, 0, 5, 5, 120, 0);
            const int b = addUnit(s, 13, 0, 6, 5, 120, 0);
            s.rebuildOccupancy();
            const bool forced = orderAttack(s, a, b, true);
            updateCombat(s, flat);
            const UnitState* atk = s.findUnit(a);
            runner.check(
                "бой: принудительная атака своего юнита не снимается",
                forced && atk && atk->targetId == b && atk->siegeForced);
        }

        // 83г. Создания стороны ИИ (призыв и подъём) сразу получают роль
        // Attacker, как роль 3 оригинала.
        {
            SimState rs = makeSim();
            rs.research[1].cleric = 1;
            const int aiNecro = addUnit(rs, 14, 1, 5, 5, 60, 240);
            const int aiCorpse = addUnit(rs, 4, 0, 7, 5, 60, 0);
            UnitState* dead = rs.findUnit(aiCorpse);
            dead->alive = false;
            dead->hp = 0;
            dead->action = UnitAction::Dead;
            dead->corpseView = 7;
            dead->corpseTicks = 100000;
            rs.rebuildOccupancy();
            const bool raiseOrdered =
                orderRaise(rs, flat, aiNecro, aiCorpse);
            int raisedRole = -1;
            int raisedOwner = -1;
            for (int t = 0; t < 60 && raisedRole < 0; ++t) {
                stepSim(rs, flat);
                for (const UnitState& u : rs.units)
                    if (u.alive && u.type == 19) {
                        raisedRole = int(u.aiRole);
                        raisedOwner = u.owner;
                        break;
                    }
            }
            SimState ss = makeSim();
            ss.research[1].wizard = 1;
            const int aiWiz = addUnit(ss, 15, 1, 5, 5, 60, 240);
            ss.rebuildOccupancy();
            const bool summoned =
                orderSpell(ss, flat, aiWiz, 13, -1, 0, 0);
            int summonRole = -1;
            for (const UnitState& u : ss.units)
                if (u.alive && u.type == 18) {
                    summonRole = int(u.aiRole);
                    break;
                }
            runner.check(
                "создания ИИ: призыв и подъём сразу получают роль Attacker",
                raiseOrdered && raisedOwner == 1 &&
                    raisedRole == int(AiRole::Attacker) && summoned &&
                    summonRole == int(AiRole::Attacker));
        }

        SimState tipSim = makeSim();
        tipSim.research[0].cleric = 3;
        const int tipPriest = addUnit(tipSim, 5, 0, 5, 5, 60, 240);
        const int tipNecro = addUnit(tipSim, 14, 0, 6, 5, 60, 240);
        tipSim.rebuildOccupancy();
        const auto tipPriestBtns =
            buildCommands(tipSim, flat, {tipPriest}, -1, 0);
        const auto tipNecroBtns =
            buildCommands(tipSim, flat, {tipNecro}, -1, 0);
        bool healTip = false;
        bool raiseTip = false;
        for (const CmdButton& cb : tipPriestBtns)
            if (cb.kind == CmdKind::Spell && cb.arg == 16)
                healTip = cb.costText.find("2 маны за 1 HP") !=
                              std::string::npos &&
                          cb.hintText.find("автолечение") != std::string::npos;
        for (const CmdButton& cb : tipNecroBtns)
            if (cb.kind == CmdKind::Spell && cb.arg == 19)
                raiseTip = cb.costText.find("60 маны за скелета") !=
                               std::string::npos &&
                           cb.hintText.find("автоподъём") != std::string::npos;
        runner.check("подсказки: цена маны и двойной щелчок",
                     healTip && raiseTip);
    }

    // 83б. Иконки боевых команд следуют за уровнем ветки: лук 10+уровень,
    // меч 7+уровень, щит 4+уровень. Заклинания остаются 45/46/47.
    {
        SimState menuSim = initSim(content, simSeed + 9750u);
        menuSim.units.clear();
        menuSim.buildings.clear();
        menuSim.aiEnabled = 0;
        menuSim.playerSide = 0;
        menuSim.outcome = MissionOutcome::None;
        menuSim.research[0].archer = 1;
        menuSim.research[0].blade = 2;
        menuSim.research[0].shield = 1;
        menuSim.research[0].cleric = 1;
        auto addMenuUnit = [&](int type) {
            UnitState u;
            u.id = menuSim.nextUnitId++;
            u.type = type;
            u.owner = 0;
            u.x = 5 * kCellUnits + kCellUnits / 2;
            u.y = 5 * kCellUnits + kCellUnits / 2;
            u.hp = 50;
            u.mana = 60;
            u.alive = true;
            menuSim.units.push_back(u);
            return u.id;
        };
        const int archerId = addMenuUnit(3);
        const int warriorId = addMenuUnit(4);
        const int priestId = addMenuUnit(5);
        menuSim.rebuildOccupancy();
        auto iconNamed = [&](const std::vector<CmdButton>& btns,
                             const std::string& name) {
            for (const CmdButton& cb : btns)
                if (cb.name == name) return cb.icon;
            return -1;
        };
        const auto archerBtns =
            buildCommands(menuSim, content, {archerId}, -1, 0);
        const auto warriorBtns =
            buildCommands(menuSim, content, {warriorId}, -1, 0);
        const auto priestBtns =
            buildCommands(menuSim, content, {priestId}, -1, 0);
        runner.check(
            "меню: иконка атаки лучника растёт с уровнем лука",
            iconNamed(archerBtns, "Атака") == 11 &&
                iconNamed(warriorBtns, "Атака") == 9);
        runner.check(
            "меню: иконка охраны растёт с уровнем щита",
            iconNamed(archerBtns, "Охранять") == 5 &&
                iconNamed(warriorBtns, "Охранять") == 5);
        runner.check(
            "меню: исследование лечения не сдвигает иконку заклинания",
            iconNamed(priestBtns, "Лечить") == 45);
    }

    // 83в. Щит из кузни должен реально менять defense, который читает
    // hitUnit, а не оставаться только в effectiveDefense.
    {
        SimState shieldSim = initSim(content, simSeed + 9760u);
        shieldSim.units.clear();
        shieldSim.buildings.clear();
        shieldSim.aiEnabled = 0;
        shieldSim.playerSide = 0;
        shieldSim.outcome = MissionOutcome::None;
        UnitState warrior;
        warrior.id = shieldSim.nextUnitId++;
        warrior.type = 4;
        warrior.owner = 0;
        warrior.hp = 70;
        warrior.x = 5 * kCellUnits + kCellUnits / 2;
        warrior.y = 5 * kCellUnits + kCellUnits / 2;
        warrior.alive = true;
        warrior.defense = 0;
        shieldSim.units.push_back(warrior);
        shieldSim.rebuildOccupancy();

        shieldSim.research[0].shield = 1;
        stepSim(shieldSim, content);
        const int def1 = shieldSim.findUnit(warrior.id)->defense;
        shieldSim.research[0].shield = 2;
        stepSim(shieldSim, content);
        const int def2 = shieldSim.findUnit(warrior.id)->defense;
        shieldSim.research[0].shield = 0;
        stepSim(shieldSim, content);
        const int def0 = shieldSim.findUnit(warrior.id)->defense;
        runner.check(
            "исследование: щит повышает defense юнита в бою",
            def1 == 1 && def2 == 2 && def0 == 0);
    }

    // 84. Подсказки атаки и площадных заклинаний; все стреляющие по
    // зданию создают снаряд, а маги платят 3 маны за выстрел.
    {
        Content flat = content;
        flat.map.width = 16;
        flat.map.height = 16;
        flat.map.tiles.assign(16 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        flat.mission.human = 0;
        flat.limits.valid = true;
        flat.limits.sides[0].maxCleric = 3;
        flat.limits.sides[0].maxWizard = 3;
        flat.limits.sides[1].maxCleric = 3;
        flat.limits.sides[1].maxWizard = 3;

        auto makeSim = [&]() {
            SimState s = initSim(flat, simSeed + 9800u);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            s.research[0].cleric = 3;
            s.research[0].wizard = 3;
            return s;
        };
        auto addUnit = [&](SimState& s, int type, int owner, int x, int y,
                           int hp, int mana) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            s.units.push_back(u);
            return u.id;
        };

        SimState tips = makeSim();
        const int priest = addUnit(tips, 5, 0, 5, 5, 60, 120);
        const int warrior = addUnit(tips, 4, 0, 5, 6, 70, 0);
        const int wizard = addUnit(tips, 6, 0, 6, 5, 50, 240);
        const int warlock = addUnit(tips, 15, 0, 6, 6, 50, 240);
        tips.rebuildOccupancy();
        auto findButton = [](const std::vector<CmdButton>& bs, CmdKind kind,
                             int arg) -> const CmdButton* {
            for (const CmdButton& b : bs)
                if (b.kind == kind && (arg < 0 || b.arg == arg)) return &b;
            return nullptr;
        };
        const auto priestBtns = buildCommands(tips, flat, {priest}, -1, 0);
        const auto attackPriest =
            findButton(priestBtns, CmdKind::Attack, -1);
        const auto auraButton = findButton(priestBtns, CmdKind::Spell, 18);
        const bool attackTip = attackPriest &&
                               attackPriest->damageText == "урон: 1" &&
                               attackPriest->costText == "мана: 3 за выстрел";
        const bool auraTip =
            auraButton &&
            auraButton->hintText.find("урон по площади: 750") !=
                std::string::npos &&
            auraButton->hintText.find("6000") != std::string::npos;
        const auto wizardBtns = buildCommands(tips, flat, {wizard}, -1, 0);
        const auto rainButton = findButton(wizardBtns, CmdKind::Spell, 11);
        const auto warlockBtns =
            buildCommands(tips, flat, {warlock}, -1, 0);
        const auto tornadoButton =
            findButton(warlockBtns, CmdKind::Spell, 14);
        const bool rainTip =
            rainButton && rainButton->hintText.find("120–628") !=
                              std::string::npos;
        const bool tornadoTip =
            tornadoButton && tornadoButton->hintText.find("315–630") !=
                                 std::string::npos;
        runner.check("подсказки: цена и урон атаки мага",
                     attackTip && auraTip && rainTip && tornadoTip);
        const auto bothBtns =
            buildCommands(tips, flat, {priest, warrior}, -1, 0);
        const auto attackBoth = findButton(bothBtns, CmdKind::Attack, -1);
        const bool rangeTip = attackBoth &&
                              attackBoth->damageText == "урон: 1–3" &&
                              attackBoth->costText == "мана: 3 за выстрел";
        const auto warriorBtns =
            buildCommands(tips, flat, {warrior}, -1, 0);
        const auto attackWarrior =
            findButton(warriorBtns, CmdKind::Attack, -1);
        const bool freeAttackTip = attackWarrior &&
                                   attackWarrior->damageText == "урон: 3" &&
                                   attackWarrior->costText.empty();
        runner.check("подсказка атаки: диапазон и бесплатная атака воина",
                     rangeTip && freeAttackTip);

        const BuildingInfo* hut = flat.rules.buildingByKey("hut");
        bool shootersOk = hut != nullptr;
        bool manaSpent = true;
        bool noManaStops = false;
        if (hut) {
            for (int type : {3, 5, 6, 12, 14, 15, 26}) {
                SimState s = makeSim();
                s.units.clear();
                s.buildings.clear();
                BuildingState target;
                target.id = s.nextBuildingId++;
                target.type = hut->id;
                target.owner = 1;
                target.alive = true;
                target.hp = hut->health;
                target.size = hut->size;
                target.cx = 8;
                target.cy = 5;
                target.buildProgress = 0;
                s.buildings.push_back(target);
                const int id = addUnit(s, type, 0, 6, 5, 60, 120);
                s.rebuildOccupancy();
                UnitState* u = s.findUnit(id);
                u->targetBuildingId = target.id;
                u->action = UnitAction::Attack;
                const int manaBefore = u->mana;
                bool spotted = false;
                int impactDamage = 0;
                for (int i = 0; i < 100 && !spotted; ++i) {
                    updateBuildingAttacks(s, flat);
                    for (const ShotEffect& fx : s.effects) {
                        if (fx.impactBuilding &&
                            fx.impactBuildingId == target.id) {
                            spotted = true;
                            impactDamage = fx.impactBuildingDamage;
                        }
                    }
                }
                const BuildingState* tgt = s.findBuilding(target.id);
                const bool hpBeforeImpact =
                    tgt && tgt->hp == hut->health;
                const bool isMage = type == 5 || type == 6 || type == 14 ||
                                    type == 15;
                if (isMage && u->mana != manaBefore - 3) manaSpent = false;
                if (!isMage && u->mana != manaBefore) manaSpent = false;
                if (!spotted || !hpBeforeImpact || !tgt) {
                    shootersOk = false;
                    continue;
                }
                for (int i = 0; i < 100; ++i) updateEffects(s, flat);
                if (tgt->hp != hut->health - impactDamage)
                    shootersOk = false;
            }
            SimState s = makeSim();
            BuildingState target;
            target.id = s.nextBuildingId++;
            target.type = hut->id;
            target.owner = 1;
            target.alive = true;
            target.hp = hut->health;
            target.size = hut->size;
            target.cx = 8;
            target.cy = 5;
            target.buildProgress = 0;
            s.buildings.push_back(target);
            const int id = addUnit(s, 5, 0, 6, 5, 60, 2);
            s.rebuildOccupancy();
            UnitState* u = s.findUnit(id);
            u->targetBuildingId = target.id;
            u->action = UnitAction::Attack;
            for (int i = 0; i < 10; ++i) updateBuildingAttacks(s, flat);
            noManaStops = u->mana == 2 && u->targetBuildingId == -1 &&
                          s.effects.empty() && s.findBuilding(target.id)->hp ==
                                                   hut->health;
        }
        runner.check("здание: все стреляющие создают снаряд", shootersOk);
        runner.check("здание: маг платит 3 маны за выстрел", manaSpent);
        runner.check("здание: маг с маной<3 не стреляет", noManaStops);
    }

    // 85. start.known_spells: миссия может выдать изученные заклинания
    // игроку сразу; значение ограничивается пределом hmaxC/hmaxW.
    {
        Content known = content;
        known.mission.human = 0;
        known.limits.valid = true;
        known.limits.sides[0].maxCleric = 1;
        known.limits.sides[0].maxWizard = 1;
        known.levelFile.knownCleric = 1;
        known.levelFile.knownWizard = 0;
        SimState sim = initSim(known, simSeed + 9900u);
        const bool startsKnown =
            sim.research[0].cleric == 1 &&
            sim.research[0].wizard == 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 0;
        sim.playerSide = 0;
        sim.outcome = MissionOutcome::None;
        UnitState priest;
        priest.id = sim.nextUnitId++;
        priest.type = 5;
        priest.owner = 0;
        priest.x = 5 * kCellUnits + kCellUnits / 2;
        priest.y = 5 * kCellUnits + kCellUnits / 2;
        priest.hp = 60;
        priest.mana = 120;
        priest.alive = true;
        sim.units.push_back(priest);
        sim.rebuildOccupancy();
        bool healButton = false;
        for (const CmdButton& cb :
             buildCommands(sim, known, {priest.id}, -1, 0))
            if (cb.kind == CmdKind::Spell && cb.arg == 16 &&
                cb.enabled)
                healButton = true;
        known.levelFile.knownCleric = 3;
        known.limits.sides[0].maxCleric = 1;
        SimState clamped = initSim(known, simSeed + 9901u);
        const bool clampedOk = clamped.research[0].cleric == 1;
        runner.check("start.known_spells: включает заклинания и ограничен пределом",
                     startsKnown && healButton && clampedOk);
    }

    // 86. Верхняя строка HUD: здоровье и мана единообразно с максимумом.
    {
        UnitState priest;
        priest.hp = 60;
        priest.mana = 64;
        const UnitStats* priestStats = content.rules.unit(5);
        UnitState warrior;
        warrior.hp = 70;
        warrior.mana = 0;
        const UnitStats* warriorStats = content.rules.unit(4);
        UnitState emptyMana = priest;
        emptyMana.mana = 0;
        const std::string manaMax = std::to_string(content.spells.maxMana);
        const bool ok =
            hudHealthManaText(priest, priestStats, content.spells.maxMana) ==
                "здоровье 60/60, мана 64/" + manaMax &&
            hudHealthManaText(warrior, warriorStats, content.spells.maxMana) ==
                "здоровье 70/70, мана 0/0" &&
            hudHealthManaText(emptyMana, priestStats, content.spells.maxMana) ==
                "здоровье 60/60, мана 0/" + manaMax;
        runner.check("HUD: здоровье и мана с максимумом, без маны 0/0", ok);
    }

    // 87. Полоска маны над юнитом считается от content.spells.maxMana —
    // так же, как в нижней панели и верхней строке HUD.
    {
        const UnitStats* priestStats = content.rules.unit(5);
        const UnitStats* warriorStats = content.rules.unit(4);
        const int manaMax = content.spells.maxMana;
        const float priestRatio = unitManaFraction(64, priestStats, manaMax);
        const float expected =
            manaMax > 0 ? 64.0f / float(manaMax) : 0.0f;
        const bool ok =
            priestRatio > expected - 0.0001f &&
            priestRatio < expected + 0.0001f &&
            unitManaFraction(0, priestStats, manaMax) == 0.0f &&
            unitManaFraction(64, priestStats, 64) == 1.0f &&
            unitManaFraction(64, warriorStats, manaMax) == 0.0f;
        runner.check("HUD: полоска маны над юнитом — доля от maxMana", ok);
    }

    // 88. Единая каденция атаки: формула TimIMP/TimDEL и намеренное
    // замедление магов до 5 тиков (afterStrikeTicks=2 у типов 5/6/14/15).
    {
        struct ExpectedCycle {
            int id;
            int cycle;
        };
        const ExpectedCycle expected[] = {
            {0, 4},  {1, 4},  {2, 4},  {3, 7},  {4, 4},  {5, 5},
            {6, 5},  {7, 60}, {8, 5},  {9, 4},  {10, 4}, {11, 4},
            {12, 10},{13, 4}, {14, 5}, {15, 5}, {16, 60},{17, 5},
            {18, 4}, {19, 4}, {20, 4}, {21, 4}, {22, 4}, {23, 4},
            {24, 6}, {25, 7}, {26, 13},{27, 4},
        };
        bool formulaOk = true;
        for (const ExpectedCycle& e : expected) {
            const UnitStats* st = content.rules.unit(e.id);
            if (!st || st->attackTicks != e.cycle ||
                unitAttackCycleTicks(*st) != e.cycle ||
                unitAttackWindupTicks(*st) +
                        unitAttackRecoverTicks(*st) + 1 != e.cycle) {
                formulaOk = false;
            }
        }
        runner.check(
            "каденция: одна формула TimIMP/TimDEL; маги 5 тиков",
            formulaOk);

        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 16;
        flat.map.tiles.assign(24 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        flat.buildingMask.clear();

        // Факт по тикам: считаем переходы attackPhase в 2 (момент удара)
        // на трёх последовательных атаках; разницы должны быть равны циклу.
        auto unitCycleFor = [&](int typeId) -> int {
            SimState s = initSim(flat, simSeed + 20000u +
                                      static_cast<unsigned>(typeId));
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            const UnitStats* st = flat.rules.unit(typeId);
            if (!st) return -1;
            UnitState a;
            a.id = s.nextUnitId++;
            a.type = typeId;
            a.owner = 0;
            a.x = 5 * kCellUnits + kCellUnits / 2;
            a.y = 5 * kCellUnits + kCellUnits / 2;
            a.hp = 100000;
            a.mana = 100000;
            a.alive = true;
            a.stance = UnitStance::Hold;
            const int targetX = st->attackRange > 1 ? 9 : 6;
            UnitState target;
            target.id = s.nextUnitId++;
            target.type = 22;
            target.owner = 1;
            target.x = targetX * kCellUnits + kCellUnits / 2;
            target.y = 5 * kCellUnits + kCellUnits / 2;
            target.hp = 1000000;
            target.alive = true;
            target.stance = UnitStance::Hold;
            s.units.push_back(a);
            s.units.push_back(target);
            s.rebuildOccupancy();
            orderAttack(s, a.id, target.id);
            int previous = 0;
            int hits = 0;
            int first = -1;
            int previousHit = -1;
            int cycle = -1;
            for (int tick = 1; tick <= 260; ++tick) {
                stepSim(s, flat);
                const UnitState* now = s.findUnit(a.id);
                if (!now) return -1;
                if (now->attackPhase == 2 && previous != 2) {
                    ++hits;
                    if (first < 0)
                        first = tick;
                    else if (previousHit >= 0) {
                        const int d = tick - previousHit;
                        if (cycle < 0) cycle = d;
                        else if (cycle != d) return -2;
                    }
                    previousHit = tick;
                }
                previous = now->attackPhase;
                if (hits >= 3) break;
            }
            return (hits >= 3 && first > 0) ? cycle : -1;
        };

        bool unitCyclesOk = true;
        for (const ExpectedCycle& e : expected) {
            const UnitStats* st = content.rules.unit(e.id);
            if (!st || (st->attack <= 0 && st->shotDamage <= 0)) continue;
            if (unitCycleFor(e.id) != e.cycle) unitCyclesOk = false;
        }
        runner.check(
            "каденция: все бойцы и рабочие (ручной приказ) — цикл как в формуле",
            unitCyclesOk);

        // Юнит → здание: раньше лучники были медленнее на 1 тик, маги
        // быстрее; общий helper должен выровнять оба случая.
        const BuildingInfo* hut = flat.rules.buildingByKey("hut");
        auto buildingCycleFor = [&](int typeId) -> int {
            if (!hut) return -1;
            SimState s = initSim(flat, simSeed + 21000u +
                                      static_cast<unsigned>(typeId));
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            BuildingState target;
            target.id = s.nextBuildingId++;
            target.type = hut->id;
            target.owner = 1;
            target.alive = true;
            target.hp = 1000000;
            target.size = hut->size;
            target.cx = 8;
            target.cy = 5;
            target.buildProgress = 0;
            s.buildings.push_back(target);
            UnitState a;
            a.id = s.nextUnitId++;
            a.type = typeId;
            a.owner = 0;
            a.x = 6 * kCellUnits + kCellUnits / 2;
            a.y = 5 * kCellUnits + kCellUnits / 2;
            a.hp = 100000;
            a.mana = 100000;
            a.alive = true;
            s.units.push_back(a);
            s.rebuildOccupancy();
            s.findUnit(a.id)->targetBuildingId = target.id;
            s.findUnit(a.id)->action = UnitAction::Attack;
            int previous = 0;
            int hits = 0;
            int previousHit = -1;
            int cycle = -1;
            for (int tick = 1; tick <= 260; ++tick) {
                updateBuildingAttacks(s, flat);
                const UnitState* now = s.findUnit(a.id);
                if (!now) return -1;
                if (now->attackPhase == 2 && previous != 2) {
                    ++hits;
                    if (previousHit >= 0) {
                        const int d = tick - previousHit;
                        if (cycle < 0) cycle = d;
                        else if (cycle != d) return -2;
                    }
                    previousHit = tick;
                }
                previous = now->attackPhase;
                if (hits >= 3) break;
            }
            return hits >= 3 ? cycle : -1;
        };
        const bool buildingCyclesOk =
            !hut ||
            (buildingCycleFor(3) == 7 &&
             buildingCycleFor(12) == 10 &&
             buildingCycleFor(5) == 5);
        runner.check(
            "каденция: юнит→здание — лучник 7, лангольер 10, священник 5",
            buildingCyclesOk);

        // Атака по площади: только катапульты; тот же цикл 60.
        auto areaCycleForCatapult = [&]() -> int {
            SimState s = initSim(flat, simSeed + 22000u);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            UnitState a;
            a.id = s.nextUnitId++;
            a.type = 7;
            a.owner = 0;
            a.x = 5 * kCellUnits + kCellUnits / 2;
            a.y = 5 * kCellUnits + kCellUnits / 2;
            a.hp = 100000;
            a.alive = true;
            a.action = UnitAction::Attack;
            a.attackCellX = 10;
            a.attackCellY = 5;
            s.units.push_back(a);
            s.rebuildOccupancy();
            if (!orderAttackArea(s, flat, a.id, 10, 5, true)) return -1;
            int previous = 0;
            int hits = 0;
            int previousHit = -1;
            int cycle = -1;
            for (int tick = 1; tick <= 260; ++tick) {
                stepSim(s, flat);
                const UnitState* now = s.findUnit(a.id);
                if (!now) return -1;
                if (now->attackPhase == 2 && previous != 2) {
                    ++hits;
                    if (previousHit >= 0) {
                        const int d = tick - previousHit;
                        if (cycle < 0) cycle = d;
                        else if (cycle != d) return -2;
                    }
                    previousHit = tick;
                }
                previous = now->attackPhase;
                if (hits >= 3) break;
            }
            return hits >= 3 ? cycle : -1;
        };
        const int areaCycle = areaCycleForCatapult();
        runner.check("каденция: атака площади катапульты — 60 тиков",
                     areaCycle == 60);
    }

    // 89. Туман игрока: радиус юнита равен фактическому радиусу
    // обнаружения (scan, бонус стоянки, Hold); здания — прежний vision.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 16;
        flat.map.tiles.assign(24 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        flat.buildingMask.clear();

        auto makeSingle = [&](SimState& s, int type) {
            s = initSim(flat, simSeed + 23000u +
                                  static_cast<unsigned>(type));
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            UnitState a;
            a.id = s.nextUnitId++;
            a.type = type;
            a.owner = 0;
            a.x = 5 * kCellUnits + kCellUnits / 2;
            a.y = 5 * kCellUnits + kCellUnits / 2;
            a.hp = 100;
            a.mana = 100;
            a.alive = true;
            s.units.push_back(a);
            s.rebuildOccupancy();
            return a.id;
        };
        auto checkRadius = [&](int type, int expected) {
            SimState s;
            const int id = makeSingle(s, type);
            const UnitState* u = s.findUnit(id);
            if (!u || unitDetectionRadius(s, flat, *u) != expected)
                return false;
            FogState f;
            if (!initFog(f, 24, 16)) return false;
            updateFog(f, s, flat, 0);
            // Круглая маска в подклетках: крайняя видимая клетка — R+1,
            // следующая за ней уже не видна.
            return fogVisible(f, 5 + expected, 5) &&
                   fogVisible(f, 5 + expected + 1, 5) &&
                   !fogVisible(f, 5 + expected + 2, 5) &&
                   fogSubVisible(f, (5 * kCellUnits + kCellUnits / 2) /
                                            (kCellUnits / kFogSubDiv) +
                                        expected * kFogSubDiv,
                                  5 * kFogSubDiv) &&
                   !fogSubVisible(f, (5 * kCellUnits + kCellUnits / 2) /
                                            (kCellUnits / kFogSubDiv) +
                                        expected * kFogSubDiv + 2,
                                  5 * kFogSubDiv);
        };

        const bool baseRadii =
            checkRadius(5, 5) && checkRadius(3, 4) &&
            checkRadius(7, 8) && checkRadius(4, 1) &&
            checkRadius(24, 1) && checkRadius(25, 2) &&
            checkRadius(26, 3) && checkRadius(0, 2) &&
            checkRadius(22, 2);
        runner.check("туман: базовый радиус = scan (fallback 2)",
                     baseRadii);

        bool standingOk = false;
        {
            SimState s;
            const int id = makeSingle(s, 3);   // лучник
            UnitState* u = s.findUnit(id);
            if (u) {
                u->standTicks = kStandingRangeBonusTicks + 1;
                standingOk =
                    unitDetectionRadius(s, flat, *u) == 5;
                FogState f;
                if (standingOk && initFog(f, 24, 16)) {
                    updateFog(f, s, flat, 0);
                    standingOk = fogVisible(f, 5 + 5, 5) &&
                                 fogVisible(f, 5 + 6, 5) &&
                                 !fogVisible(f, 5 + 7, 5);
                } else {
                    standingOk = false;
                }
            }
        }
        runner.check("туман: +1 к радиусу после 2 с стоянки", standingOk);

        bool holdOk = false;
        bool moveOnlyOk = false;
        {
            SimState s;
            const int archer = makeSingle(s, 3);
            if (UnitState* u = s.findUnit(archer)) {
                u->stance = UnitStance::Hold;
                holdOk = unitDetectionRadius(s, flat, *u) == 4;
                u->stance = UnitStance::MoveOnly;
                moveOnlyOk = unitDetectionRadius(s, flat, *u) == 4;
            }
            SimState priestSim;
            const int priest = makeSingle(priestSim, 5);
            if (UnitState* u = priestSim.findUnit(priest)) {
                u->stance = UnitStance::Hold;
                holdOk = holdOk &&
                         unitDetectionRadius(priestSim, flat, *u) == 5;
            }
        }
        runner.check("туман: Hold — дальность оружия, MoveOnly не обнуляет",
                     holdOk && moveOnlyOk);

        bool buildingOk = false;
        const BuildingInfo* hut = flat.rules.buildingByKey("hut");
        if (hut) {
            SimState s = initSim(flat, simSeed + 24000u);
            s.units.clear();
            s.buildings.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            BuildingState b;
            b.id = s.nextBuildingId++;
            b.type = hut->id;
            b.owner = 0;
            b.alive = true;
            b.hp = hut->health;
            b.size = hut->size;
            b.cx = 15;
            b.cy = 5;
            b.buildProgress = 0;
            s.buildings.push_back(b);
            s.rebuildOccupancy();
            FogState f;
            if (initFog(f, 24, 16)) {
                updateFog(f, s, flat, 0);
                const int vision = hut->vision > 0 ? hut->vision : 3;
                buildingOk =
                    fogVisible(f, 15 + vision, 5) &&
                    fogVisible(f, 15 + vision + 1, 5) &&
                    !fogVisible(f, 15 + vision + 2, 5);
            }
        }
        runner.check("туман: здание использует BuildingInfo.vision", buildingOk);
    }

    // Эффект, разрушающий здание, добавляет в state.effects взрыв и может
    // перевыделить вектор. Ссылка на текущий ShotEffect после этого должна
    // оставаться валидной (раньше impactSound читался из освобождённой памяти).
    {
        SimState s = initSim(content, simSeed);
        s.units.clear();
        s.buildings.clear();
        s.effects = {};
        s.soundEvents.clear();
        const BuildingInfo* hut = content.rules.buildingByKey("hut");
        const bool hasBoom =
            content.effects.spriteIndex("building_boom") >= 0;
        bool soundGot = false;
        if (hut && hasBoom) {
            BuildingState b;
            b.id = s.nextBuildingId++;
            b.type = hut->id;
            b.owner = 1;
            b.cx = 10;
            b.cy = 10;
            b.size = hut->size;
            b.hp = 1;
            b.alive = true;
            b.buildProgress = 0;
            s.buildings.push_back(b);
            ShotEffect fx;
            fx.impactBuilding = true;
            fx.impactBuildingId = b.id;
            fx.impactBuildingDamage = 50;
            fx.impactSound = 7;
            fx.duration = 1;
            s.effects.reserve(1);
            s.effects.push_back(fx);
            updateEffects(s, content);
            for (int id : s.soundEvents) soundGot = soundGot || id == 7;
        }
        runner.check("эффекты: взрыв здания сохраняет impactSound без UAF",
                     soundGot);
    }

    // Приказ движения юниту с координатами вне карты не должен доходить до
    // индексации сетки по sy*width+sx.
    {
        SimState oob = initSim(content, simSeed);
        if (!oob.units.empty()) {
            UnitState& u = oob.units.front();
            u.x = int(oob.grid.width) * kCellUnits + kCellUnits / 2;
            u.y = kCellUnits + kCellUnits / 2;
            const int id = u.id;
            const bool moved = orderMove(oob, id, 1, 1, true);
            runner.check("движение: приказ юниту вне карты отвергается",
                         !moved);
        } else {
            runner.check("движение: есть юнит для проверки границы", false);
        }
    }

    // Мёртвое выбранное здание не должно давать активное меню команд.
    {
        SimState s = initSim(content, simSeed);
        const int side = s.playerSide;
        int bid = -1;
        for (const BuildingState& b : s.buildings)
            if (b.alive && b.owner == side) {
                bid = b.id;
                break;
            }
        if (bid >= 0) {
            const auto live = buildCommands(s, content, {}, bid, side);
            BuildingState* b = s.findBuilding(bid);
            if (b) b->alive = false;
            const auto dead = buildCommands(s, content, {}, bid, side);
            runner.check("меню: мёртвое выбранное здание не даёт команд",
                         !live.empty() && dead.empty());
        } else {
            runner.check("меню: есть здание для проверки смерти", false);
        }
    }

}

}  // namespace br
