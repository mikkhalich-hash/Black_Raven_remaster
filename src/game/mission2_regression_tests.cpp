// game/mission2_regression_tests — регрессии по прохождению миссии 2
// и смежным подсистемам (экономика, бой, охрана, маги).
#include "game/mission2_regression_tests.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <tuple>
#include <vector>

#include "core/fog.h"
#include "core/file_io.h"
#include "core/group.h"
#include "core/map.h"
#include "core/sim.h"
#include "data/game_content.h"
#include "data/level_json.h"

namespace br {

namespace {

struct Checker {
    int fails = 0;
    void check(const char* what, bool ok) {
        std::printf("  %-62s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    }
};

UnitState makeUnit(int id, int type, int owner, int cx, int cy) {
    UnitState u;
    u.id = id;
    u.type = type;
    u.owner = owner;
    u.hp = 100;
    u.alive = true;
    u.action = UnitAction::Idle;
    u.x = cx * kCellUnits + kCellUnits / 2;
    u.y = cy * kCellUnits + kCellUnits / 2;
    return u;
}

BuildingState makeBuilding(int id, const BuildingInfo& info, int owner,
                           int cx, int cy) {
    BuildingState b;
    b.id = id;
    b.type = info.id;
    b.owner = owner;
    b.size = info.size;
    b.hp = info.health;
    b.alive = true;
    b.cx = cx;
    b.cy = cy;
    return b;
}

void fillGround(Content& content, int w, int h) {
    content.map.width = w;
    content.map.height = h;
    content.map.tiles.assign(std::size_t(w) * std::size_t(h), 1);
}

}  // namespace

int runDropBlockedLoopTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 24, 24);

    // Главное здание 10,10 (3x3). Весь периметр, кроме (12,10), заложен
    // стеной: единственная клетка сдачи — (12,10).
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            if (std::max(std::abs(dx), std::abs(dy)) != 2) continue;
            if (dx == 2 && dy == 0) continue;
            tc.map.tiles[std::size_t(10 + dy) * 24 +
                         std::size_t(10 + dx)] = 66;
        }
    // Коридор шириной 1 клетка: y=10, стены y=9 и y=11.
    for (int x = 11; x <= 17; ++x) {
        tc.map.tiles[9 * 24 + x] = 66;
        tc.map.tiles[11 * 24 + x] = 66;
    }
    tc.map.tiles[10 * 24 + 17] = 66;
    tc.map.tiles[9 * 24 + 14] = 384;   // одиночное дерево у прохода

    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.units.clear();
    sim.buildings.clear();
    const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
    if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
    if (!mainInfo) {
        c.check("есть main-здание", false);
        return c.fails == 0 ? 0 : 1;
    }
    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *mainInfo, sim.playerSide, 10, 10));

    UnitState blocker = makeUnit(sim.nextUnitId++, 4, sim.playerSide, 14, 10);
    blocker.stance = UnitStance::MoveOnly;
    sim.units.push_back(blocker);
    UnitState worker = makeUnit(sim.nextUnitId++, 0, sim.playerSide, 16, 10);
    worker.harvestPhase = 2;
    worker.carryKind = content.resources.woodIndex;
    worker.carryAmount = 100;
    worker.targetX = -1;
    worker.targetY = -1;
    const int workerId = worker.id;
    sim.units.push_back(worker);
    sim.rebuildOccupancy();

    for (int t = 0; t < 40; ++t) stepSim(sim, tc);
    const UnitState* w = sim.findUnit(workerId);
    c.check("проход перекрыт: крестьянин ждёт у входа",
            w && w->action == UnitAction::Idle && w->timer > 0 &&
                w->targetX < 0 && w->targetY < 0);
    c.check("груз ещё в руках", w && w->carryAmount == 100);

    if (UnitState* b = sim.findUnit(blocker.id)) {
        b->alive = false;
        b->hp = 0;
    }
    if (UnitState* ww = sim.findUnit(workerId)) ww->timer = 0;
    sim.rebuildOccupancy();
    const int woodBefore = sim.pools[std::size_t(sim.playerSide)].amount(
        sim.playerSide, content.resources.woodIndex);
    for (int t = 0; t < 80; ++t) stepSim(sim, tc);
    const UnitState* after = sim.findUnit(workerId);
    const int woodAfter = sim.pools[std::size_t(sim.playerSide)].amount(
        sim.playerSide, content.resources.woodIndex);
    c.check("после освобождения груз сдан",
            after && after->carryAmount == 0 && woodAfter >= woodBefore + 100);

    std::printf("итог: %s\n", c.fails == 0 ? "перекрытый проход обработан"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runBuildingOverlapTilesTest(Content& content, std::uint32_t simSeed) {
    Checker c;

    MapData m;
    m.width = 8;
    m.height = 8;
    m.tiles.assign(8 * 8, 1);
    m.tiles[3 * 8 + 3] = 121;
    m.tiles[3 * 8 + 4] = 122;
    c.check("кайма 121 без центра -> грунт 1", resolveTile(m, 3, 3) == 1);
    c.check("кайма 122 без центра -> грунт 1", resolveTile(m, 4, 3) == 1);

    Content tc = content;
    tc.limits = LevelLimits{};
    fillGround(tc, 32, 32);
    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.units.clear();
    sim.buildings.clear();

    const BuildingInfo* hut = content.rules.buildingByKey("hut");
    const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
    if (!hut) hut = content.rules.buildingByKey("shack");
    if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
    if (!hut || !mainInfo) {
        c.check("есть hut и main", false);
        return c.fails == 0 ? 0 : 1;
    }
    // Живая изба 2x2 в (10,10), но grid.blocked под ней сброшен.
    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *hut, sim.playerSide, 10, 10));
    for (int y = 8; y <= 13; ++y)
        for (int x = 8; x <= 13; ++x) {
            tc.map.tiles[std::size_t(y) * 32 + std::size_t(x)] = 1;
            sim.grid.blocked[std::size_t(y) * sim.grid.width +
                             std::size_t(x)] = 0;
        }

    c.check("canPlace: 3x3 поверх избы запрещён",
            !canPlaceBuilding(sim, tc, mainInfo->id, 11, 11, -1));

    UnitState worker = makeUnit(sim.nextUnitId++, 0, sim.playerSide, 5, 5);
    const int workerId = worker.id;
    sim.units.push_back(worker);
    sim.pools[std::size_t(sim.playerSide)].add(
        sim.playerSide, content.resources.moneyIndex, 5000);
    sim.pools[std::size_t(sim.playerSide)].add(
        sim.playerSide, content.resources.woodIndex, 5000);
    sim.rebuildOccupancy();
    std::string why;
    const bool built =
        orderBuild(sim, tc, workerId, mainInfo->id, 11, 11, &why);
    c.check("orderBuild: 3x3 поверх избы запрещён",
            !built && why.find("зданием") != std::string::npos);

    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *mainInfo, sim.playerSide, 20, 20));
    sim.buildings.back().buildProgress = 200;
    for (int y = 15; y <= 25; ++y)
        for (int x = 15; x <= 25; ++x) {
            tc.map.tiles[std::size_t(y) * 32 + std::size_t(x)] = 1;
            sim.grid.blocked[std::size_t(y) * sim.grid.width +
                             std::size_t(x)] = 0;
        }
    if (UnitState* w = sim.findUnit(workerId)) {
        w->x = 10 * kCellUnits + kCellUnits / 2;
        w->y = 10 * kCellUnits + kCellUnits / 2;
        w->buildId = -1;
        w->buildType = -1;
    }
    sim.rebuildOccupancy();
    const int siteId = sim.buildings.back().id;
    const bool repairOk = orderRepair(sim, tc, workerId, siteId, &why);
    const UnitState* repaired = sim.findUnit(workerId);
    c.check("orderRepair: далёкий рабочий сначала идёт (Move)",
            repairOk && repaired && repaired->action == UnitAction::Move);

    std::printf("итог: %s\n", c.fails == 0 ? "кайма и пересечение зданий ок"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runAiGuardMineWatchTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 24, 24);
    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 1;
    sim.outcome = MissionOutcome::None;
    sim.units.clear();
    sim.buildings.clear();
    const int aiSide = sim.aiSide();
    sim.ai[aiSide].waveTimer = 100000;
    sim.ai[aiSide].waveRemaining = 0;

    const BuildingInfo* mine = content.rules.buildingByKey("mine");
    if (!mine) {
        c.check("есть шаблон mine", false);
        return c.fails == 0 ? 0 : 1;
    }
    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *mine, 2, 16, 10));

    UnitState guard = makeUnit(sim.nextUnitId++, 13, aiSide, 10, 10);
    guard.aiRole = AiRole::Guard;
    guard.homeX = 10;
    guard.homeY = 10;
    const int guardId = guard.id;
    sim.units.push_back(guard);
    UnitState worker = makeUnit(sim.nextUnitId++, 0, sim.playerSide, 15, 10);
    const int workerId = worker.id;
    sim.units.push_back(worker);
    sim.rebuildOccupancy();

    stepSim(sim, tc);
    const UnitState* g = sim.findUnit(guardId);
    c.check("охрана замечает крестьянина в 5 клетках",
            g && g->targetId == workerId);

    if (UnitState* w = sim.findUnit(workerId)) w->inside = true;
    stepSim(sim, tc);
    g = sim.findUnit(guardId);
    c.check("цель ушла в рудник — targetId сброшен",
            g && g->targetId == -1);
    c.check("охрана держит позицию (timer == 45)",
            g && g->timer == 45);
    c.check("охрана не убегает домой сразу",
            g && g->action == UnitAction::Idle);

    // Автоназначение охраны на ключевой рудник, который использует ИИ.
    {
        Content tc2 = content;
        fillGround(tc2, 24, 24);
        SimState s = initSim(tc2, simSeed);
        s.aiEnabled = 1;
        s.outcome = MissionOutcome::None;
        s.playerSide = 0;
        s.units.clear();
        s.buildings.clear();
        const int aiSide = s.aiSide();
        s.ai[aiSide].rallyX = 12;
        s.ai[aiSide].rallyY = 12;

        const BuildingInfo* mineInfo = tc2.rules.buildingByKey("mine");
        c.check("рудник: есть шаблон", mineInfo != nullptr);
        if (mineInfo) {
            BuildingState mb =
                makeBuilding(s.nextBuildingId++, *mineInfo, 2, 16, 10);
            mb.stock = 10;
            const int mineId = mb.id;
            s.buildings.push_back(mb);

            UnitState w = makeUnit(s.nextUnitId++, 9, aiSide, 17, 10);
            w.harvestMine = true;
            w.harvestX = 16;
            w.harvestY = 10;
            w.harvestPhase = 1;
            w.aiRole = AiRole::Miner;
            const int workerId = w.id;
            s.units.push_back(w);

            std::vector<int> guardIds;
            for (int dx = -1; dx <= 1; ++dx) {
                UnitState g =
                    makeUnit(s.nextUnitId++, 13, aiSide, 12 + dx, 12);
                g.aiRole = AiRole::Guard;
                g.homeX = 12;
                g.homeY = 12;
                guardIds.push_back(g.id);
                s.units.push_back(g);
            }
            s.rebuildOccupancy();

            s.tick = 53;
            stepSim(s, tc2);
            int mineGuard = -1;
            for (int id : guardIds) {
                const UnitState* g = s.findUnit(id);
                if (g && g->homeX >= 0 &&
                    std::max(std::abs(g->homeX - 16),
                             std::abs(g->homeY - 10)) <= 3)
                    mineGuard = id;
            }
            c.check("охрана: назначен пост у ключевого рудника",
                    mineGuard >= 0);

            // Рудник выработан/рабочий ушёл — пост возвращается на базу.
            for (BuildingState& b : s.buildings)
                if (b.id == mineId) b.stock = 0;
            if (UnitState* uw = s.findUnit(workerId)) uw->alive = false;
            s.rebuildOccupancy();
            s.outcome = MissionOutcome::None;  // без игрока триггеры дают Lose
            s.tick = 117;
            stepSim(s, tc2);
            bool returned = false;
            if (mineGuard >= 0) {
                const UnitState* g = s.findUnit(mineGuard);
                returned = g && g->homeX >= 0 && g->homeY >= 0 &&
                           std::max(std::abs(g->homeX - 12),
                                    std::abs(g->homeY - 12)) <= 3;
            }
            c.check("охрана: пост снят с выработанного рудника", returned);
        }
    }

    std::printf("итог: %s\n", c.fails == 0 ? "охрана у рудника реагирует"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runCombatChokepointQueueTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 24, 24);
    for (int x = 4; x <= 17; ++x) {
        tc.map.tiles[9 * 24 + x] = 66;
        tc.map.tiles[11 * 24 + x] = 66;
    }
    for (int y = 9; y <= 11; ++y) {
        tc.map.tiles[y * 24 + 4] = 66;
        tc.map.tiles[y * 24 + 17] = 66;
    }

    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.outcome = MissionOutcome::None;
    sim.units.clear();
    sim.buildings.clear();
    const int enemyId = sim.nextUnitId++;
    sim.units.push_back(makeUnit(enemyId, 13, sim.aiSide(), 15, 10));
    if (UnitState* e = sim.findUnit(enemyId)) {
        e->hp = 5000;
        e->stance = UnitStance::MoveOnly;
    }
    const int frontId = sim.nextUnitId++;
    sim.units.push_back(makeUnit(frontId, 4, sim.playerSide, 14, 10));
    const int backId = sim.nextUnitId++;
    sim.units.push_back(makeUnit(backId, 4, sim.playerSide, 13, 10));
    for (int id : {frontId, backId})
        if (UnitState* u = sim.findUnit(id)) u->hp = 5000;
    sim.rebuildOccupancy();
    orderAttack(sim, frontId, enemyId);
    orderAttack(sim, backId, enemyId);

    int routeStarts = 0;
    bool waited = false;
    UnitAction prev = sim.findUnit(backId)->action;
    for (int t = 0; t < 20; ++t) {
        stepSim(sim, tc);
        const UnitState* back = sim.findUnit(backId);
        if (!back) break;
        if (prev != UnitAction::Move && back->action == UnitAction::Move)
            ++routeStarts;
        prev = back->action;
        if (back->action == UnitAction::Idle && back->timer > 0)
            waited = true;
    }
    c.check("задний воин получает паузу, а не дёргается",
            waited);
    c.check("пересчётов маршрута за 20 тиков не больше 2",
            routeStarts <= 2);

    if (UnitState* front = sim.findUnit(frontId)) {
        front->alive = false;
        front->hp = 0;
    }
    if (UnitState* back = sim.findUnit(backId)) back->timer = 0;
    sim.rebuildOccupancy();
    bool attacked = false;
    for (int t = 0; t < 80 && !attacked; ++t) {
        stepSim(sim, tc);
        const UnitState* back = sim.findUnit(backId);
        const UnitState* enemy = sim.findUnit(enemyId);
        attacked = back && enemy && back->targetId == enemyId &&
                   (back->action == UnitAction::Attack ||
                    std::max(std::abs(back->x / kCellUnits -
                                      enemy->x / kCellUnits),
                             std::abs(back->y / kCellUnits -
                                      enemy->y / kCellUnits)) <= 1);
    }
    c.check("после освобождения прохода второй воин атакует", attacked);

    std::printf("итог: %s\n", c.fails == 0 ? "очередь в проходе без дёрганья"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runAttackBuildingAlignTests(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 24, 24);
    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.units.clear();
    sim.buildings.clear();

    const BuildingInfo* hut = content.rules.buildingByKey("shack");
    if (!hut) hut = content.rules.buildingByKey("hut");
    if (!hut) {
        c.check("есть описание избы", false);
        return c.fails == 0 ? 0 : 1;
    }

    BuildingState b;
    b.id = sim.nextBuildingId++;
    b.type = hut->id;
    b.owner = 1;
    b.cx = 20;
    b.cy = 20;
    b.size = 2;
    b.hp = 200;
    b.alive = true;
    sim.buildings.push_back(b);
    for (int dy = -1; dy <= 0; ++dy)
        for (int dx = -1; dx <= 0; ++dx)
            sim.grid.blocked[std::size_t(20 + dy) * sim.grid.width +
                             std::size_t(20 + dx)] = 1;

    const UnitStats* st = content.rules.unit(4);
    const int hp = st ? st->health : 70;
    const int coords[3][2] = {{18, 18}, {19, 18}, {20, 18}};
    int ids[3] = {-1, -1, -1};
    for (int i = 0; i < 3; ++i) {
        UnitState u;
        u.id = sim.nextUnitId++;
        u.type = 4;
        u.owner = sim.playerSide;
        // Смещение от центра клетки больше допуска (kSubPixel * 2).
        u.x = coords[i][0] * kCellUnits + kCellUnits / 2 - kSubPixel * 3;
        u.y = coords[i][1] * kCellUnits + kCellUnits / 2 - kSubPixel * 3;
        u.hp = hp;
        u.alive = true;
        u.action = UnitAction::Idle;
        ids[i] = u.id;
        sim.units.push_back(u);
        orderAttackBuilding(sim, u.id, b.id);
    }
    sim.rebuildOccupancy();

    for (int t = 0; t < 35; ++t) stepSim(sim, tc);

    bool allAttack = true;
    bool allStay = true;
    for (int i = 0; i < 3; ++i) {
        const UnitState* u = sim.findUnit(ids[i]);
        if (!u || !u->alive) {
            c.check("воин жив", false);
            return c.fails == 0 ? 0 : 1;
        }
        if (u->x / kCellUnits != coords[i][0] ||
            u->y / kCellUnits != coords[i][1])
            allStay = false;
        if (u->action != UnitAction::Attack) allAttack = false;
    }
    const BuildingState* after = sim.findBuilding(b.id);
    c.check("воины не уходят вдоль стены", allStay);
    c.check("воины атакуют избу", allAttack);
    c.check("избе нанесён урон", after && after->hp < 200);

    std::printf("итог: %s\n", c.fails == 0 ? "выравнивание у здания ок"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runMeleeAdjacentEdgeTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 16, 12);

    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.outcome = MissionOutcome::None;
    sim.units.clear();
    sim.buildings.clear();

    // Стрелок стоит у дальнего края клетки 8: до границы 1536 из 2048
    // субпикселей. Воин — в центре соседней клетки 7.
    UnitState archer = makeUnit(sim.nextUnitId++, 3, sim.aiSide(), 8, 5);
    archer.hp = 5000;
    archer.action = UnitAction::Attack;
    archer.x = 8 * kCellUnits + kCellUnits / 2 +
               (kCellUnits / 2 - 2 * kSubPixel);
    const int archerId = archer.id;

    UnitState warrior = makeUnit(sim.nextUnitId++, 8, sim.playerSide, 7, 5);
    warrior.hp = 5000;
    const int warriorId = warrior.id;

    sim.units.push_back(archer);
    sim.units.push_back(warrior);
    sim.rebuildOccupancy();
    orderAttack(sim, warriorId, archerId);
    orderAttack(sim, archerId, warriorId);

    const int hp0 = sim.findUnit(archerId)->hp;
    for (int t = 0; t < 300; ++t) stepSim(sim, tc);

    const UnitState* a = sim.findUnit(archerId);
    const UnitState* w = sim.findUnit(warriorId);
    c.check("цель жива и остаётся в соседней клетке",
            a && w && a->alive &&
                std::max(std::abs(a->x / kCellUnits - w->x / kCellUnits),
                         std::abs(a->y / kCellUnits - w->y / kCellUnits)) <= 1);
    c.check("ближний бой бьёт цель у дальнего края клетки",
            a && a->hp < hp0);

    std::printf("итог: %s\n", c.fails == 0 ? "удар по соседней клетке проходит"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runDropUnreachableFallbackTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 32, 32);

    // Главный дом в (10,10) полностью заложен стеной по кольцу 2:
    // статического подхода к нему нет.
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            if (std::max(std::abs(dx), std::abs(dy)) != 2) continue;
            tc.map.tiles[std::size_t(10 + dy) * 32 +
                         std::size_t(10 + dx)] = 66;
        }

    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.outcome = MissionOutcome::None;
    sim.units.clear();
    sim.buildings.clear();

    const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
    if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
    const BuildingInfo* saw = content.rules.buildingByKey("sawmill");
    if (!saw) {
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key.find("saw") != std::string::npos) {
                saw = &bi;
                break;
            }
    }
    c.check("есть main и sawmill", mainInfo != nullptr && saw != nullptr);
    if (!mainInfo || !saw) return c.fails == 0 ? 0 : 1;

    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *mainInfo, sim.playerSide, 10, 10));
    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *saw, sim.playerSide, 22, 10));

    UnitState worker = makeUnit(sim.nextUnitId++, 0, sim.playerSide, 13, 10);
    worker.harvestPhase = 2;
    worker.carryKind = content.resources.woodIndex;
    worker.carryAmount = 100;
    worker.targetX = -1;
    worker.targetY = -1;
    const int workerId = worker.id;
    sim.units.push_back(worker);
    sim.rebuildOccupancy();

    const int wood0 = sim.pools[std::size_t(sim.playerSide)].amount(
        sim.playerSide, content.resources.woodIndex);
    for (int t = 0; t < 600; ++t) stepSim(sim, tc);
    const UnitState* w = sim.findUnit(workerId);
    const int wood1 = sim.pools[std::size_t(sim.playerSide)].amount(
        sim.playerSide, content.resources.woodIndex);
    c.check("груз сдан на достижимый склад",
            w && w->carryAmount == 0 && wood1 >= wood0 + 100);

    std::printf("итог: %s\n", c.fails == 0 ? "недостижимый склад пропущен"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runForestOriginStableTest(Content& content, std::uint32_t simSeed) {
    Checker c;
    Content tc = content;
    fillGround(tc, 48, 24);

    // У клика (10,10) деревья в 7 клетках — за старым радиусом 6.
    auto setTree = [&](int x, int y) {
        tc.map.tiles[std::size_t(y) * 48 + std::size_t(x)] = 384;
    };
    setTree(10, 17);
    setTree(17, 10);
    // Лес у склада.
    setTree(36, 10);
    setTree(35, 12);

    SimState sim = initSim(tc, simSeed);
    sim.aiEnabled = 0;
    sim.outcome = MissionOutcome::None;
    sim.units.clear();
    sim.buildings.clear();

    const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
    if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
    c.check("есть main", mainInfo != nullptr);
    if (!mainInfo) return c.fails == 0 ? 0 : 1;

    sim.buildings.push_back(
        makeBuilding(sim.nextBuildingId++, *mainInfo, sim.playerSide, 40, 10));

    UnitState worker = makeUnit(sim.nextUnitId++, 0, sim.playerSide, 38, 10);
    worker.harvestPhase = 2;
    worker.carryKind = content.resources.woodIndex;
    worker.carryAmount = 100;
    worker.harvestOriginX = 10;
    worker.harvestOriginY = 10;
    worker.harvestX = 10;   // срубленное дерево у клика
    worker.harvestY = 10;
    worker.targetX = -1;
    worker.targetY = -1;
    const int workerId = worker.id;
    sim.units.push_back(worker);
    sim.rebuildOccupancy();

    for (int t = 0; t < 60; ++t) stepSim(sim, tc);
    const UnitState* w = sim.findUnit(workerId);
    c.check("origin не перезаписан лесом у склада",
            w && w->harvestOriginX == 10 && w->harvestOriginY == 10);
    const bool nearClick =
        w && std::max(std::abs(w->harvestX - 10), std::abs(w->harvestY - 10)) <= 8;
    c.check("новое дерево выбрано у клика, а не у склада",
            nearClick && w && !(w->harvestX == 10 && w->harvestY == 10) &&
                !(w->harvestX == 36 && w->harvestY == 10));

    std::printf("итог: %s\n", c.fails == 0 ? "район рубки удерживается"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runUiBuildingRepairFixesTests(const Content& baseContent,
                                  const std::string& manifestPath) {
    Checker c;

    // 1. Путевая точка только у зданий с непустым produces.
    {
        Content content = baseContent;
        SimState sim = initSim(content, 101);
        sim.playerSide = 0;
        sim.aiEnabled = 0;
        sim.buildings.clear();

        const BuildingInfo* hut = content.rules.buildingByKey("hut");
        const BuildingInfo* shack = content.rules.buildingByKey("shack");
        const BuildingInfo* mainBld = content.rules.buildingByKey("main");
        const BuildingInfo* fort = content.rules.buildingByKey("fort");
        if (!hut || !shack || !mainBld || !fort) {
            c.check("есть hut/shack/main/fort", false);
            return c.fails == 0 ? 0 : 1;
        }
        auto addBld = [&](const BuildingInfo* bi, int cx, int cy) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = bi->id;
            b.owner = 0;
            b.cx = cx;
            b.cy = cy;
            b.size = bi->size;
            b.hp = bi->health;
            b.buildProgress = 0;
            b.alive = true;
            sim.buildings.push_back(b);
            return b.id;
        };
        const int hutId = addBld(hut, 10, 10);
        const int shackId = addBld(shack, 14, 10);
        const int mainId = addBld(mainBld, 20, 10);
        const int fortId = addBld(fort, 26, 10);

        c.check("hut: путевая точка запрещена",
                !setBuildingRallyPoint(sim, content, hutId, 12, 12, false));
        c.check("shack: путевая точка запрещена",
                !setBuildingRallyPoint(sim, content, shackId, 16, 12, false));
        c.check("main/fort: путевая точка разрешена",
                setBuildingRallyPoint(sim, content, mainId, 22, 14, false) &&
                    setBuildingRallyPoint(sim, content, fortId, 28, 14,
                                          false));
    }

    // 2. Ремонт при нехватке ресурсов сбрасывает attackPhase и не зависает.
    {
        Content content = baseContent;
        fillGround(content, 32, 32);
        SimState sim = initSim(content, 102);
        sim.playerSide = 0;
        sim.aiEnabled = 0;
        sim.units.clear();
        sim.buildings.clear();

        ResourcePool& pool = sim.pools[0];
        const int moneyKind = pool.kindOfRole("money");
        const int woodKind = pool.kindOfRole("wood");
        pool.add(0, moneyKind, -pool.amount(0, moneyKind) + 2);
        pool.add(0, woodKind, -pool.amount(0, woodKind) + 10);

        const BuildingInfo* fort = content.rules.buildingByKey("fort");
        if (!fort) {
            c.check("есть fort для ремонта", false);
            return c.fails == 0 ? 0 : 1;
        }
        BuildingState b;
        b.id = sim.nextBuildingId++;
        b.type = fort->id;
        b.owner = 0;
        b.cx = 15;
        b.cy = 15;
        b.size = 3;
        b.hp = 50;
        b.buildProgress = 0;
        b.alive = true;
        sim.buildings.push_back(b);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                sim.grid.blocked[std::size_t(15 + dy) *
                                     std::size_t(sim.grid.width) +
                                 std::size_t(15 + dx)] = 1;

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 13 * kCellUnits + kCellUnits / 2;
        w.y = 15 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        w.action = UnitAction::Idle;
        sim.units.push_back(w);
        sim.rebuildOccupancy();

        std::string why;
        c.check("orderRepair запускается при 2 золота",
                orderRepair(sim, content, w.id, b.id, &why));
        for (int t = 0; t < 200; ++t) stepSim(sim, content);
        const UnitState* wAfter = sim.findUnit(w.id);
        c.check("ремонт остановлен при 0 ресурсов",
                wAfter && wAfter->action == UnitAction::Idle &&
                    wAfter->repairBuildingId == -1 &&
                    wAfter->attackPhase == 0);

        std::string reasonZero;
        c.check("orderRepair отклонён при 0 золота",
                !orderRepair(sim, content, w.id, b.id, &reasonZero));
    }

    // 3. Брифинг обновляется при переходе с уровня 1 на уровень 2.
    {
        Content c2;
        const std::string p1 =
            data::levelPath(baseContent.manifest, "human", 1);
        const std::string p2 =
            data::levelPath(baseContent.manifest, "human", 2);
        if (!p1.empty() && !p2.empty() && fileExistsUtf8(p1) &&
            fileExistsUtf8(p2)) {
            const bool ok1 =
                data::loadGameContent(manifestPath, p1, c2, {}).empty();
            const std::vector<std::string> lines1 = c2.mission.briefingLines;
            const bool ok2 =
                data::loadGameContent(manifestPath, p2, c2, {}).empty();
            c.check("брифинг уровня 2 обновляется",
                    ok1 && ok2 && c2.levelFile.number == 2 &&
                        !c2.mission.briefingLines.empty() &&
                        c2.mission.briefingLines != lines1);
        }
    }

    std::printf("итог: %s\n", c.fails == 0 ? "UI/ремонт/брифинг ок"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runMineClickJitterTests(Content& content, std::uint32_t simSeed) {
    Checker c;

    auto makeMineWorld = [&](Content& tc, bool blockCorridor) {
        fillGround(tc, 24, 24);
        tc.map.tiles[10 * 24 + 10] = 78;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != 2) continue;
                if (dx == 2 && dy == 0) continue;
                tc.map.tiles[std::size_t(10 + dy) * 24 +
                             std::size_t(10 + dx)] = 66;
            }
        for (int x = 11; x <= 17; ++x) {
            tc.map.tiles[9 * 24 + x] = 66;
            tc.map.tiles[11 * 24 + x] = 66;
        }
        tc.map.tiles[10 * 24 + 17] = 66;
        if (blockCorridor) tc.map.tiles[10 * 24 + 13] = 66;
    };

    const BuildingInfo* mine = content.rules.buildingByKey("mine");
    c.check("mine: есть описание рудника", mine != nullptr);
    if (!mine) return c.fails == 0 ? 0 : 1;

    auto addMine = [&](SimState& sim) {
        sim.buildings.push_back(
            makeBuilding(sim.nextBuildingId++, *mine, 2, 10, 10));
        sim.buildings.back().stock = 50;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                sim.grid.blocked[std::size_t(10 + dy) * sim.grid.width +
                                 std::size_t(10 + dx)] = 1;
    };

    // 1. Двое рабочих, один достижимый вход.
    {
        Content tc = content;
        makeMineWorld(tc, false);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.units.clear();
        sim.buildings.clear();
        addMine(sim);
        const int a = sim.nextUnitId++;
        sim.units.push_back(makeUnit(a, 0, sim.playerSide, 15, 10));
        const int b = sim.nextUnitId++;
        sim.units.push_back(makeUnit(b, 0, sim.playerSide, 16, 10));
        sim.rebuildOccupancy();
        orderHarvestAt(sim, tc, a, 10, 10, true);
        orderHarvestAt(sim, tc, b, 10, 10, true);

        int bChanges = 0;
        int lastBx = 16;
        int lastBy = 10;
        bool bWaited = false;
        bool aInside = false;
        for (int t = 0; t < 120; ++t) {
            stepSim(sim, tc);
            const UnitState* ua = sim.findUnit(a);
            const UnitState* ub = sim.findUnit(b);
            if (ua && ua->inside) aInside = true;
            if (!aInside && ub) {
                if (ub->x / kCellUnits != lastBx ||
                    ub->y / kCellUnits != lastBy) {
                    ++bChanges;
                    lastBx = ub->x / kCellUnits;
                    lastBy = ub->y / kCellUnits;
                }
                if (ub->action == UnitAction::Idle && ub->timer > 0 &&
                    !ub->inside)
                    bWaited = true;
            }
            if (aInside) break;
        }
        c.check("mine: первый рабочий вошёл", aInside);
        c.check("mine: второй не дёргается до входа первого",
                bChanges <= 1);
        c.check("mine: второй ждёт с таймером", bWaited);
    }

    // 2. Клетка периметра свободна, но путь к ней перекрыт.
    {
        Content tc = content;
        makeMineWorld(tc, true);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.units.clear();
        sim.buildings.clear();
        addMine(sim);
        const int w = sim.nextUnitId++;
        sim.units.push_back(makeUnit(w, 0, sim.playerSide, 16, 10));
        sim.rebuildOccupancy();
        orderHarvestAt(sim, tc, w, 10, 10, true);

        int changes = 0;
        int lx = 16;
        int ly = 10;
        bool waited = false;
        int maxRetry = 0;
        for (int t = 0; t < 120; ++t) {
            stepSim(sim, tc);
            const UnitState* u = sim.findUnit(w);
            if (!u) break;
            if (u->x / kCellUnits != lx || u->y / kCellUnits != ly) {
                ++changes;
                lx = u->x / kCellUnits;
                ly = u->y / kCellUnits;
            }
            if (u->action == UnitAction::Idle && u->timer > 0)
                waited = true;
            maxRetry = std::max(maxRetry, u->accessRetry);
        }
        c.check("mine: недостижимый вход — рабочий стоит", changes <= 1);
        c.check("mine: недостижимый вход — ждёт с таймером", waited);
        c.check("mine: повтор с backoff (>= 30)", maxRetry >= 30);
    }

    std::printf("итог: %s\n", c.fails == 0 ? "клик по руднику без дёрганья"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runGuardReactionTests(Content& content, std::uint32_t simSeed) {
    Checker c;

    // 1. Охрана в 5 клетках от крестьянина должна взять цель.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        UnitState g = makeUnit(sim.nextUnitId++, 13, 1, 10, 10);
        g.aiRole = AiRole::Guard;
        g.homeX = 10;
        g.homeY = 10;
        const int gid = g.id;
        sim.units.push_back(g);
        const int wid = sim.nextUnitId++;
        sim.units.push_back(makeUnit(wid, 0, 0, 10, 15));
        sim.rebuildOccupancy();
        for (int t = 0; t < 10; ++t) stepSim(sim, tc);
        const UnitState* guard = sim.findUnit(gid);
        c.check("охрана: цель в 5 клетках взята",
                guard && (guard->targetId == wid ||
                          guard->action == UnitAction::Attack));
    }

    // 2. Охрана, идущая домой, прерывает возврат при враге рядом.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        UnitState g = makeUnit(sim.nextUnitId++, 13, 1, 10, 12);
        g.aiRole = AiRole::Guard;
        g.homeX = 10;
        g.homeY = 10;
        g.action = UnitAction::Move;
        g.targetX = 10;
        g.targetY = 10;
        const int gid = g.id;
        sim.units.push_back(g);
        const int wid = sim.nextUnitId++;
        sim.units.push_back(makeUnit(wid, 0, 0, 10, 15));
        sim.rebuildOccupancy();
        for (int t = 0; t < 10; ++t) stepSim(sim, tc);
        const UnitState* guard = sim.findUnit(gid);
        c.check("охрана: возврат домой прерван врагом",
                guard && (guard->targetId == wid ||
                          guard->action == UnitAction::Attack));
    }

    // 3. Реальный уровень 2: кунг у (61,53) реагирует на крестьянина.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        int guardId = -1;
        for (const UnitState& u : sim.units) {
            if (u.alive && u.owner == 1 &&
                (u.type == 12 || u.type == 13) &&
                u.x / kCellUnits == 61 && u.y / kCellUnits == 53) {
                guardId = u.id;
                break;
            }
        }
        c.check("уровень 2: найден кунг (61,53)", guardId >= 0);
        if (guardId >= 0) {
            const int wid = sim.nextUnitId++;
            UnitState w = makeUnit(wid, 0, 0, 57, 53);
            sim.units.push_back(w);
            sim.rebuildOccupancy();
            for (int t = 0; t < 10; ++t) stepSim(sim, content);
            const UnitState* guard = sim.findUnit(guardId);
            c.check("уровень 2: кунг реагирует на крестьянина",
                    guard && (guard->targetId == wid ||
                              guard->action == UnitAction::Attack));
            c.check("уровень 2: кунг реагирует на крестьянина",
                    guard && (guard->targetId == wid ||
                              guard->action == UnitAction::Attack));
        }
    }

    std::printf("итог: %s\n", c.fails == 0 ? "охрана реагирует"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runMageBehaviorTests(Content& content, std::uint32_t simSeed) {
    Checker c;

    auto makeWorld = [&](int mode, AiRole role, int type, int mana,
                         bool woundedAlly) {
        Content tc = content;
        tc.limits.valid = false;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.mageBehavior = mode;
        sim.research[1].cleric = 3;
        sim.research[1].wizard = 3;
        UnitState mage = makeUnit(sim.nextUnitId++, type, 1, 10, 10);
        mage.aiRole = role;
        mage.mana = mana;
        const int mageId = mage.id;
        sim.units.push_back(mage);
        if (woundedAlly) {
            UnitState ally = makeUnit(sim.nextUnitId++, 4, 1, 11, 10);
            ally.aiRole = AiRole::Attacker;
            ally.hp = 10;
            sim.units.push_back(ally);
        }
        const int foeId = sim.nextUnitId++;
        sim.units.push_back(makeUnit(foeId, 4, 0, 10, 16));
        sim.rebuildOccupancy();
        stepSim(sim, tc);
        return std::tuple<SimState, int, int, Content>{std::move(sim), mageId,
                                                       foeId, std::move(tc)};
    };

    // A: только поддержка, маг не берёт цель авто-сканом.
    {
        auto [sim, mageId, foeId, tc] = makeWorld(0, AiRole(12), 5, 60, true);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги A: авто-цель не взята",
                m && m->targetId != foeId);
        c.check("маги A: лечение сработало", m && m->mana < 60);
    }

    // B: поддержка имеет приоритет над выстрелом.
    {
        auto [sim, mageId, foeId, tc] = makeWorld(1, AiRole(12), 5, 60, true);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги B: цель не перехвачена", m && m->targetId != foeId);
        c.check("маги B: лечение вместо выстрела", m && m->mana < 60);
    }

    // B: волшебник с доступным дождём не перехватывается выстрелом.
    {
        auto [sim, mageId, foeId, tc] =
            makeWorld(1, AiRole(16), 6, 120, false);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги B: волшебник кастует дождь",
                m && m->mana < 120 && m->targetId != foeId);
    }

    // B: без поддержки — обычный магический выстрел.
    {
        auto [sim, mageId, foeId, tc] =
            makeWorld(1, AiRole::Guard, 5, 60, false);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги B: без поддержки берёт цель",
                m && (m->targetId == foeId ||
                      m->action == UnitAction::Attack));
    }

    // C: страж поддерживает и не авто-сканирует.
    {
        auto [sim, mageId, foeId, tc] =
            makeWorld(2, AiRole::ClericGuard, 5, 60, true);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги C: страж не авто-сканирует", m && m->targetId != foeId);
    }

    // C: атакующий маг авто-сканирует.
    {
        auto [sim, mageId, foeId, tc] =
            makeWorld(2, AiRole::Attacker, 5, 60, false);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги C: атакующий берёт цель",
                m && (m->targetId == foeId ||
                      m->action == UnitAction::Attack));
    }

    // Игрок-маг не ограничивается режимом A.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.mageBehavior = 0;
        sim.research[1].cleric = 3;
        UnitState mage = makeUnit(sim.nextUnitId++, 5, 0, 10, 10);
        mage.mana = 60;
        const int mageId = mage.id;
        sim.units.push_back(mage);
        const int foeId = sim.nextUnitId++;
        sim.units.push_back(makeUnit(foeId, 4, 1, 10, 12));
        sim.rebuildOccupancy();
        stepSim(sim, tc);
        const UnitState* m = sim.findUnit(mageId);
        c.check("маги: игрок не ограничен настройкой",
                m && (m->targetId == foeId ||
                      m->action == UnitAction::Attack));
    }

    std::printf("итог: %s\n", c.fails == 0 ? "режимы магов работают"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}

int runSquadCorridorAttackTests(Content& content, std::uint32_t simSeed) {
    Checker c;

    // 1. Групповой приказ движения: каждому участнику назначается своя
    // клетка остановки рядом с точкой (без рангов и удержания строя).
    {
        Content tc = content;
        fillGround(tc, 32, 20);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        const int aId = sim.nextUnitId++;
        UnitState a = makeUnit(aId, 4, 0, 5, 10);
        a.hp = 5000;
        sim.units.push_back(a);
        const int bId = sim.nextUnitId++;
        UnitState b = makeUnit(bId, 4, 0, 6, 10);
        b.hp = 5000;
        sim.units.push_back(b);
        sim.rebuildOccupancy();
        const int given = orderGroupMove(sim, tc, {aId, bId}, 20, 10);
        const UnitState* a2 = sim.findUnit(aId);
        const UnitState* b2 = sim.findUnit(bId);
        const bool distinctCells =
            a2 && b2 &&
            (a2->targetX != b2->targetX ||
             a2->targetY != b2->targetY);
        const bool nearPoint =
            a2 && b2 &&
            std::max(std::abs(a2->targetX - 20),
                     std::abs(a2->targetY - 10)) <= 2 &&
            std::max(std::abs(b2->targetX - 20),
                     std::abs(b2->targetY - 10)) <= 2;
        c.check("группа: участники получают разные клетки остановки",
                given == 2 && a2 && b2 &&
                    a2->action == UnitAction::Move &&
                    b2->action == UnitAction::Move && distinctCells &&
                    nearPoint && a2->groupMove && b2->groupMove &&
                    a2->squadId >= 0 && a2->squadId == b2->squadId);
    }

    // 2. Обход запрещён: стоящий союзник своей группы держит юнита на
    // месте, затем приказ снимается по истечении времени ожидания.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.groupAllowDetour = false;
        sim.groupWaitTicks = 50;
        const int moverId = sim.nextUnitId++;
        UnitState mover = makeUnit(moverId, 4, 0, 8, 10);
        mover.hp = 5000;
        mover.groupMove = true;
        mover.squadId = 7;
        mover.action = UnitAction::Move;
        mover.targetX = 12;
        mover.targetY = 10;
        mover.path = {sim.grid.pack(9, 10), sim.grid.pack(10, 10),
                      sim.grid.pack(11, 10), sim.grid.pack(12, 10)};
        mover.pathIndex = 0;
        sim.units.push_back(mover);
        const int blockerId = sim.nextUnitId++;
        UnitState blocker = makeUnit(blockerId, 4, 0, 9, 10);
        blocker.hp = 5000;
        blocker.groupMove = true;
        blocker.squadId = 7;
        blocker.action = UnitAction::Idle;
        sim.units.push_back(blocker);
        sim.rebuildOccupancy();
        for (int t = 0; t < 20; ++t) stepSim(sim, tc);
        const UnitState* mid = sim.findUnit(moverId);
        c.check("затор группы: стоящий свой не пускает в обход",
                mid && mid->x / kCellUnits == 8 &&
                    mid->y / kCellUnits == 10 && mid->groupOrderWaiting);
        for (int t = 0; t < 60; ++t) stepSim(sim, tc);
        const UnitState* end = sim.findUnit(moverId);
        c.check("затор группы: по истечении ожидания приказ снят",
                end && end->action == UnitAction::Idle &&
                    end->targetX < 0 && !end->groupOrderWaiting &&
                    end->targetId < 0);
        orderMove(sim, moverId, 8, 12);
        for (int t = 0; t < 120; ++t) stepSim(sim, tc);
        const UnitState* revived = sim.findUnit(moverId);
        c.check("затор группы: новый приказ снова двигает юнита",
                revived && revived->y / kCellUnits >= 11);
    }

    // 2b. Новый приказ во время ожидания отменяет старое ожидание.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.groupAllowDetour = false;
        sim.groupWaitTicks = 200;
        const int moverId = sim.nextUnitId++;
        UnitState mover = makeUnit(moverId, 4, 0, 8, 10);
        mover.hp = 5000;
        mover.groupMove = true;
        mover.squadId = 8;
        mover.action = UnitAction::Move;
        mover.targetX = 12;
        mover.targetY = 10;
        mover.path = {sim.grid.pack(9, 10), sim.grid.pack(10, 10),
                      sim.grid.pack(11, 10), sim.grid.pack(12, 10)};
        sim.units.push_back(mover);
        UnitState blocker = makeUnit(sim.nextUnitId++, 4, 0, 9, 10);
        blocker.hp = 5000;
        blocker.groupMove = true;
        blocker.squadId = 8;
        sim.units.push_back(blocker);
        sim.rebuildOccupancy();
        for (int t = 0; t < 5; ++t) stepSim(sim, tc);
        const UnitState* waiting = sim.findUnit(moverId);
        const bool wasWaiting = waiting && waiting->groupOrderWaiting;
        orderMove(sim, moverId, 8, 12);
        for (int t = 0; t < 60; ++t) stepSim(sim, tc);
        const UnitState* moved = sim.findUnit(moverId);
        c.check("ожидание группы: новый приказ отменяет ожидание и двигает",
                wasWaiting && moved && moved->y / kCellUnits >= 11);
    }

    // 2c. Точка приказа непроходима: группа получает ближайшие
    // достижимые клетки вокруг неё.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        for (int y = 10; y <= 14; ++y)
            for (int x = 10; x <= 14; ++x)
                sim.grid.blocked[std::size_t(y) * std::size_t(sim.grid.width) +
                                 std::size_t(x)] = 1;
        const int aId = sim.nextUnitId++;
        UnitState a = makeUnit(aId, 4, 0, 5, 12);
        a.hp = 5000;
        sim.units.push_back(a);
        const int bId = sim.nextUnitId++;
        UnitState b = makeUnit(bId, 4, 0, 6, 12);
        b.hp = 5000;
        sim.units.push_back(b);
        sim.rebuildOccupancy();
        const int given = orderGroupMove(sim, tc, {aId, bId}, 12, 12);
        const UnitState* a2 = sim.findUnit(aId);
        const UnitState* b2 = sim.findUnit(bId);
        const bool freeTargets =
            a2 && b2 && a2->targetX >= 0 && a2->targetY >= 0 &&
            b2->targetX >= 0 && b2->targetY >= 0 &&
            sim.grid.free(a2->targetX, a2->targetY) &&
            sim.grid.free(b2->targetX, b2->targetY);
        const bool nearTarget =
            a2 && b2 &&
            std::max(std::abs(a2->targetX - 12),
                     std::abs(a2->targetY - 12)) <= 3 &&
            std::max(std::abs(b2->targetX - 12),
                     std::abs(b2->targetY - 12)) <= 3;
        c.check("недостижимая точка: группа идёт к ближайшим клеткам",
                given == 2 && freeTargets && nearTarget);
    }

    // 2d. Остановка вплотную к занятой клетке и «Стоп» центрируют юнита
    // по тайлу, даже если он замер между центрами клеток.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        const int moverId = sim.nextUnitId++;
        UnitState mover = makeUnit(moverId, 4, 0, 8, 10);
        mover.hp = 5000;
        mover.groupMove = true;
        mover.squadId = 7;
        mover.action = UnitAction::Move;
        mover.targetX = 9;
        mover.targetY = 10;
        mover.path = {sim.grid.pack(9, 10)};
        mover.x = 8 * kCellUnits + kCellUnits / 4;
        mover.y = 10 * kCellUnits + kCellUnits * 3 / 4;
        sim.units.push_back(mover);
        UnitState blocker = makeUnit(sim.nextUnitId++, 4, 0, 9, 10);
        blocker.hp = 5000;
        blocker.groupMove = true;
        blocker.squadId = 7;
        blocker.action = UnitAction::Idle;
        sim.units.push_back(blocker);
        const int stopId = sim.nextUnitId++;
        UnitState stopper = makeUnit(stopId, 4, 0, 5, 10);
        stopper.hp = 5000;
        stopper.action = UnitAction::Move;
        stopper.x = 5 * kCellUnits + kCellUnits / 4;
        stopper.y = 10 * kCellUnits + kCellUnits / 3;
        sim.units.push_back(stopper);
        sim.rebuildOccupancy();
        stepSim(sim, tc);
        const UnitState* stopped = sim.findUnit(moverId);
        c.check("остановка у занятой клетки центрирует по тайлу",
                stopped && stopped->action == UnitAction::Idle &&
                    stopped->x == 8 * kCellUnits + kCellUnits / 2 &&
                    stopped->y == 10 * kCellUnits + kCellUnits / 2 &&
                    stopped->targetX < 0);
        orderStop(sim, stopId);
        const UnitState* halted = sim.findUnit(stopId);
        c.check("Стоп центрирует юнита по тайлу",
                halted && halted->action == UnitAction::Idle &&
                    halted->x == 5 * kCellUnits + kCellUnits / 2 &&
                    halted->y == 10 * kCellUnits + kCellUnits / 2);
    }

    // 2e. Клетку остановки занимает идущий союзник группы: приказ не
    // снимается, юнит ждёт его ухода и доходит до своей клетки.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.groupAllowDetour = true;
        sim.groupMaxDetour = 12;
        sim.groupWaitTicks = 100;
        const int aId = sim.nextUnitId++;
        UnitState a = makeUnit(aId, 4, 0, 9, 10);
        a.hp = 5000;
        a.groupMove = true;
        a.squadId = 7;
        a.action = UnitAction::Move;
        a.targetX = 10;
        a.targetY = 10;
        a.path = {sim.grid.pack(10, 10)};
        a.x = 9 * kCellUnits + kCellUnits / 4;
        a.y = 10 * kCellUnits + kCellUnits / 3;
        sim.units.push_back(a);
        UnitState b = makeUnit(sim.nextUnitId++, 4, 0, 10, 10);
        b.hp = 5000;
        b.groupMove = true;
        b.squadId = 7;
        b.action = UnitAction::Move;
        b.targetX = 12;
        b.targetY = 10;
        b.path = {sim.grid.pack(10, 10), sim.grid.pack(11, 10),
                  sim.grid.pack(12, 10)};
        sim.units.push_back(b);
        sim.rebuildOccupancy();
        for (int t = 0; t < 200; ++t) stepSim(sim, tc);
        const UnitState* a2 = sim.findUnit(aId);
        c.check("остановка: клетку идущего союзника ждём и доходим",
                a2 && a2->action == UnitAction::Idle &&
                    a2->x / kCellUnits == 10 &&
                    a2->y / kCellUnits == 10 &&
                    a2->x == 10 * kCellUnits + kCellUnits / 2 &&
                    a2->y == 10 * kCellUnits + kCellUnits / 2 &&
                    a2->targetX < 0);
    }

    // 2f. Два остановившихся юнита в одной клетке расходятся: один остаётся,
    // второй получает приказ отойти в ближайшую свободную клетку.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        const int aId = sim.nextUnitId++;
        UnitState a = makeUnit(aId, 4, 0, 10, 10);
        a.hp = 5000;
        sim.units.push_back(a);
        const int bId = sim.nextUnitId++;
        UnitState b = makeUnit(bId, 4, 0, 10, 10);
        b.hp = 5000;
        sim.units.push_back(b);
        sim.rebuildOccupancy();
        for (int t = 0; t < 100; ++t) stepSim(sim, tc);
        const UnitState* a2 = sim.findUnit(aId);
        const UnitState* b2 = sim.findUnit(bId);
        const bool distinct =
            a2 && b2 &&
            (a2->x / kCellUnits != b2->x / kCellUnits ||
             a2->y / kCellUnits != b2->y / kCellUnits);
        c.check("остановившиеся в одной клетке расходятся",
                distinct && a2->action == UnitAction::Idle &&
                    b2->action == UnitAction::Idle &&
                    a2->x == a2->x / kCellUnits * kCellUnits + kCellUnits / 2 &&
                    a2->y == a2->y / kCellUnits * kCellUnits + kCellUnits / 2 &&
                    b2->x == b2->x / kCellUnits * kCellUnits + kCellUnits / 2 &&
                    b2->y == b2->y / kCellUnits * kCellUnits + kCellUnits / 2);
    }

    // 3. Обход разрешён и укладывается в лимит: юнит обходит стоящего
    // союзника своей группы и доходит до цели.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.groupAllowDetour = true;
        sim.groupMaxDetour = 12;
        sim.groupWaitTicks = 100;
        const int moverId = sim.nextUnitId++;
        UnitState mover = makeUnit(moverId, 4, 0, 8, 10);
        mover.hp = 5000;
        mover.groupMove = true;
        mover.squadId = 7;
        mover.action = UnitAction::Move;
        mover.targetX = 12;
        mover.targetY = 10;
        mover.path = {sim.grid.pack(9, 10), sim.grid.pack(10, 10),
                      sim.grid.pack(11, 10), sim.grid.pack(12, 10)};
        mover.pathIndex = 0;
        sim.units.push_back(mover);
        const int blockerId = sim.nextUnitId++;
        UnitState blocker = makeUnit(blockerId, 4, 0, 9, 10);
        blocker.hp = 5000;
        blocker.groupMove = true;
        blocker.squadId = 7;
        blocker.action = UnitAction::Idle;
        sim.units.push_back(blocker);
        sim.rebuildOccupancy();
        for (int t = 0; t < 200; ++t) stepSim(sim, tc);
        const UnitState* end = sim.findUnit(moverId);
        c.check("обход группы: укладывается в лимит — доходит до цели",
                end && end->x / kCellUnits >= 10);
    }

    // 4. Лимит обхода превышен: юнит не идёт в дальний обход, ждёт и
    // затем подходит на ближайшую клетку в пределах предела.
    {
        Content tc = content;
        fillGround(tc, 24, 24);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        sim.groupAllowDetour = true;
        sim.groupMaxDetour = 2;
        sim.groupWaitTicks = 50;
        const int moverId = sim.nextUnitId++;
        UnitState mover = makeUnit(moverId, 4, 0, 8, 10);
        mover.hp = 5000;
        mover.groupMove = true;
        mover.squadId = 7;
        mover.action = UnitAction::Move;
        mover.targetX = 12;
        mover.targetY = 10;
        mover.path = {sim.grid.pack(9, 10), sim.grid.pack(10, 10),
                      sim.grid.pack(11, 10), sim.grid.pack(12, 10)};
        mover.pathIndex = 0;
        sim.units.push_back(mover);
        const int blockerId = sim.nextUnitId++;
        UnitState blocker = makeUnit(blockerId, 4, 0, 9, 10);
        blocker.hp = 5000;
        blocker.groupMove = true;
        blocker.squadId = 7;
        blocker.action = UnitAction::Idle;
        sim.units.push_back(blocker);
        sim.rebuildOccupancy();
        for (int t = 0; t < 80; ++t) stepSim(sim, tc);
        const UnitState* end = sim.findUnit(moverId);
        const bool closer =
            end &&
            std::max(std::abs(end->x / kCellUnits - 12),
                     std::abs(end->y / kCellUnits - 10)) < 4;
        c.check("обход группы: лимит превышен — подходит ближе без дальнего обхода",
                closer && !end->groupOrderWaiting && end->targetX < 0);
    }

    // 5. Групповая атака — обычные персональные приказы на одну цель.
    {
        Content tc = content;
        fillGround(tc, 32, 20);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.playerSide = 0;
        sim.units.clear();
        sim.buildings.clear();
        const int aId = sim.nextUnitId++;
        UnitState a = makeUnit(aId, 4, 0, 5, 10);
        a.hp = 5000;
        sim.units.push_back(a);
        const int bId = sim.nextUnitId++;
        UnitState b = makeUnit(bId, 4, 0, 6, 10);
        b.hp = 5000;
        sim.units.push_back(b);
        const int foeId = sim.nextUnitId++;
        UnitState foe = makeUnit(foeId, 13, 1, 15, 10);
        foe.hp = 5000;
        sim.units.push_back(foe);
        sim.rebuildOccupancy();
        const int given = orderGroupAttack(sim, tc, {aId, bId}, foeId);
        const UnitState* a2 = sim.findUnit(aId);
        const UnitState* b2 = sim.findUnit(bId);
        c.check("группа: атака — у каждого своя цель и общий номер группы",
                given == 2 && a2 && b2 && a2->targetId == foeId &&
                    b2->targetId == foeId && !a2->autoTarget &&
                    !b2->autoTarget && a2->groupMove && b2->groupMove &&
                    a2->squadId >= 0 && a2->squadId == b2->squadId);
    }

    // 6. Группа 3–8 копейщиков против одного кунга: все должны выйти на
    // достижимые клетки удара и атаковать одновременно, не теряя цель.
    {
        const std::vector<std::pair<int, int>> starts = {
            {10, 10}, {10, 11}, {11, 10}, {11, 12},
            {12, 10}, {11, 11}, {12, 11}, {12, 12}};
        bool allOk = true;
        for (int n = 3; n <= 8; ++n) {
            Content tc = content;
            fillGround(tc, 36, 24);
            SimState sim = initSim(tc, simSeed + 20000u + unsigned(n));
            sim.aiEnabled = 0;
            sim.outcome = MissionOutcome::None;
            sim.playerSide = 0;
            sim.units.clear();
            sim.buildings.clear();
            std::vector<int> ids;
            for (int i = 0; i < n; ++i) {
                const int id = sim.nextUnitId++;
                UnitState u = makeUnit(id, 4, 0, starts[std::size_t(i)].first,
                                       starts[std::size_t(i)].second);
                u.hp = 5000;
                sim.units.push_back(u);
                ids.push_back(id);
            }
            const int foeId = sim.nextUnitId++;
            UnitState foe = makeUnit(foeId, 13, 1, 18, 10);
            foe.hp = 50000;
            foe.stance = UnitStance::Hold;
            foe.homeX = 18;
            foe.homeY = 10;
            sim.units.push_back(foe);
            sim.rebuildOccupancy();
            const int given = orderGroupAttack(sim, tc, ids, foeId);
            int maxAttack = 0;
            for (int t = 0; t < 1800; ++t) {
                stepSim(sim, tc);
                int attacking = 0;
                for (int id : ids) {
                    const UnitState* u = sim.findUnit(id);
                    if (u && u->alive && u->action == UnitAction::Attack &&
                        u->targetId == foeId)
                        ++attacking;
                }
                maxAttack = std::max(maxAttack, attacking);
            }
            if (given != n || maxAttack != n) allOk = false;
        }
        c.check("группа 3–8: все копейщики одновременно бьют одного кунга",
                allOk);
    }

    // 7. Два кунга против 3–10 копейщиков. Цель приказа — первый кунг;
    // если у него нет доступной клетки удара, лишние бойцы временно
    // переключаются на второго. После освобождения слота возвращаются
    // к приоритетной цели.
    {
        const std::vector<std::pair<int, int>> starts = {
            {10, 10}, {10, 11}, {11, 10}, {11, 12}, {12, 10},
            {11, 11}, {12, 11}, {12, 12}, {13, 10}, {13, 11}};
        bool allFight = true;
        bool extraUseSecond = true;
        bool returnToPrimary = true;
        for (int n = 3; n <= 10; ++n) {
            Content tc = content;
            fillGround(tc, 40, 24);
            SimState sim = initSim(tc, simSeed + 30000u + unsigned(n));
            sim.aiEnabled = 0;
            sim.outcome = MissionOutcome::None;
            sim.playerSide = 0;
            sim.units.clear();
            sim.buildings.clear();
            std::vector<int> ids;
            for (int i = 0; i < n; ++i) {
                const int id = sim.nextUnitId++;
                UnitState u = makeUnit(id, 4, 0, starts[std::size_t(i)].first,
                                       starts[std::size_t(i)].second);
                u.hp = 5000;
                sim.units.push_back(u);
                ids.push_back(id);
            }
            const int primaryId = sim.nextUnitId++;
            UnitState primary = makeUnit(primaryId, 13, 1, 18, 10);
            primary.hp = 50000;
            primary.stance = UnitStance::Hold;
            primary.homeX = 18;
            primary.homeY = 10;
            sim.units.push_back(primary);
            const int secondaryId = sim.nextUnitId++;
            UnitState secondary = makeUnit(secondaryId, 13, 1, 21, 10);
            secondary.hp = 50000;
            secondary.stance = UnitStance::Hold;
            secondary.homeX = 21;
            secondary.homeY = 10;
            sim.units.push_back(secondary);
            sim.rebuildOccupancy();
            const int given = orderGroupAttack(sim, tc, ids, primaryId);
            int maxTotalAttack = 0;
            int maxPrimaryAttack = 0;
            int maxSecondaryAttack = 0;
            int primaryNow = 0;
            int killId = -1;
            for (int t = 0; t < 2200; ++t) {
                stepSim(sim, tc);
                int total = 0;
                int onPrimary = 0;
                int onSecondary = 0;
                for (int id : ids) {
                    const UnitState* u = sim.findUnit(id);
                    if (!u || !u->alive ||
                        u->action != UnitAction::Attack)
                        continue;
                    const int ux = u->x / kCellUnits;
                    const int uy = u->y / kCellUnits;
                    const bool onPrimaryCell =
                        std::abs(ux - 18) <= 1 && std::abs(uy - 10) <= 1;
                    const bool onSecondaryCell =
                        std::abs(ux - 21) <= 1 && std::abs(uy - 10) <= 1;
                    if (u->targetId == primaryId) {
                        if (onPrimaryCell) {
                            ++onPrimary;
                            ++total;
                        }
                        if (killId < 0) killId = id;
                    } else if (u->targetId == secondaryId) {
                        if (onSecondaryCell) {
                            ++onSecondary;
                            ++total;
                        }
                    }
                }
                maxTotalAttack = std::max(maxTotalAttack, total);
                maxPrimaryAttack = std::max(maxPrimaryAttack, onPrimary);
                maxSecondaryAttack = std::max(maxSecondaryAttack, onSecondary);
                primaryNow = onPrimary;
            }
            if (given != n || maxTotalAttack != n) allFight = false;
            if (n <= 8) {
                if (maxPrimaryAttack != n) allFight = false;
            } else {
                if (maxPrimaryAttack != 8 || maxSecondaryAttack < n - 8)
                    extraUseSecond = false;
            }
            if (n >= 9 && killId >= 0) {
                if (UnitState* fallen = sim.findUnit(killId)) {
                    fallen->alive = false;
                    fallen->hp = 0;
                }
                bool returned = false;
                for (int t = 0; t < 800; ++t) {
                    stepSim(sim, tc);
                    int onPrimary = 0;
                    int total = 0;
                    for (int id : ids) {
                        const UnitState* u = sim.findUnit(id);
                        if (!u || !u->alive ||
                            u->action != UnitAction::Attack)
                            continue;
                        const int ux = u->x / kCellUnits;
                        const int uy = u->y / kCellUnits;
                        if (u->targetId == primaryId &&
                            std::abs(ux - 18) <= 1 &&
                            std::abs(uy - 10) <= 1) {
                            ++onPrimary;
                            ++total;
                        }
                        if (u->targetId == secondaryId &&
                            std::abs(ux - 21) <= 1 &&
                            std::abs(uy - 10) <= 1)
                            ++total;
                    }
                    if (onPrimary >= primaryNow && total >= n - 1)
                        returned = true;
                }
                if (!returned) returnToPrimary = false;
            }
        }
        c.check("группа 3–10 и 2 кунга: все копейщики сражаются",
                allFight && extraUseSecond);
        c.check("группа 9–10: лишние бойцы бьют второго кунга", extraUseSecond);
        c.check("группа: освободившийся слот возвращает к приоритетной цели",
                returnToPrimary);
    }

    std::printf("итог: %s\n", c.fails == 0 ? "групповые приказы ок"
                                           : "ЕСТЬ ОШИБКИ");
    return c.fails == 0 ? 0 : 1;
}
}  // namespace br
