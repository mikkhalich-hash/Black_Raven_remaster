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

void runCoreCombatTests(Content& content, std::uint32_t simSeed,
                        CoreTestRunner& runner) {
    // 2. Строй не занимает клетку постороннего союзника.
    {
        SimState sim = initSim(content, simSeed);
        const int owner = content.mission.human;

        // Ищем две соседние свободные клетки без юнитов.
        int ax = -1;
        int ay = -1;
        int bx = -1;
        int by = -1;
        auto occupied = [&](int x, int y) {
            for (const UnitState& u : sim.units)
                if (u.alive && u.x / kCellUnits == x && u.y / kCellUnits == y)
                    return true;
            return false;
        };
        for (int y = 5; y < 40 && bx < 0; ++y)
            for (int x = 5; x < 40 && bx < 0; ++x) {
                if (!sim.grid.free(x, y) || occupied(x, y)) continue;
                if (!sim.grid.free(x + 1, y) || occupied(x + 1, y)) continue;
                ax = x;
                ay = y;
                bx = x + 1;
                by = y;
            }
        runner.check("строй: нашлись две свободные клетки", bx >= 0);
        if (bx >= 0) {
            // A — член отряда на целевой клетке, B — посторонний союзник.
            int aId = -1;
            int bId = -1;
            for (const UnitState& u : sim.units) {
                if (!u.alive || u.owner != owner) continue;
                if (aId < 0) aId = u.id;
                else if (bId < 0) bId = u.id;
            }
            runner.check("строй: есть два союзника", aId >= 0 && bId >= 0);
            for (UnitState& u : sim.units) {
                if (u.id == aId) {
                    u.x = ax * kCellUnits + kCellUnits / 2;
                    u.y = ay * kCellUnits + kCellUnits / 2;
                }
                if (u.id == bId) {
                    u.x = bx * kCellUnits + kCellUnits / 2;
                    u.y = by * kCellUnits + kCellUnits / 2;
                }
            }
            const std::vector<int> members{aId};
            const std::vector<int> cells =
                formationCells(sim, ax, ay, owner, 20, &members);
            const int target = sim.grid.pack(ax, ay);
            const int outsider = sim.grid.pack(bx, by);
            bool hasTarget = false;
            bool hasOutsider = false;
            for (int c : cells) {
                if (c == target) hasTarget = true;
                if (c == outsider) hasOutsider = true;
            }
            runner.check("строй: клетка члена отряда доступна", hasTarget);
            runner.check("строй: клетка постороннего союзника занята", !hasOutsider);
        }
    }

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

    // 24. Катапульта разрушает частокол в зоне 3x3.
    {
        Content catContent = content;
        catContent.map.width = 20;
        catContent.map.height = 20;
        catContent.map.tiles.assign(20 * 20, 1);
        catContent.map.tiles[10 * 20 + 10] = 66;
        catContent.map.tiles[10 * 20 + 11] = 66;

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
              (catContent.map.tile(11, 10)) == 66 &&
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
        foe.type = 0;
        foe.owner = 1;
        foe.x = 11 * kCellUnits + kCellUnits / 2;
        foe.y = 10 * kCellUnits + kCellUnits / 2;
        foe.hp = 200;
        foe.alive = true;
        sim.units.push_back(foe);

        orderAttackBuilding(sim, cat.id, bld.id);
        for (int t = 0; t < 120; ++t) stepSim(sim, sc);

        const BuildingState* afterB = sim.findBuilding(bld.id);
        const UnitState* afterF = sim.findUnit(foe.id);
        runner.check("катапульта: сплеш по зданию задевает соседнего врага",
                     afterB && afterB->alive && afterB->hp < 500 &&
                         afterF && afterF->hp < 200);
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
        // За 28 тиков при strike=3, afterStrike=4 (период 7 тиков)
        // воин должен сделать ровно 4 удара (на тиках 2, 9, 16, 23).
        for (int t = 0; t < 28; ++t) stepSim(sim, cContent);
        const UnitState* dAfter = sim.findUnit(dummy.id);
        runner.check("бой: каденция воина без холостых тиков (4 удара за 28 тиков)",
              dAfter && dAfter->hp < 500 && (500 - dAfter->hp) >= 9);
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

    // 62. 4 мечника против 2 кунгов: распределение по слотам и целям.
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
}

}  // namespace br
