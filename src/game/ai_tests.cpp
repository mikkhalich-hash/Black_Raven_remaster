// game/ai_tests — проверка тактического ИИ.
#include "game/ai_tests.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "core/sim.h"
#include "core/sim_ai.h"
#include "core/sim_internal.h"

namespace br {

namespace {

// Военный юнит по роли (у кунгов типы 12..17, не только 3..8).
bool isMilitaryUnit(const Content& content, const UnitState& u) {
    const UnitSprite* sp = content.catalog.byId(u.type);
    if (!sp) return false;
    return sp->role != "worker" && sp->role != "hero";
}

}  // namespace

int runAITests(Content& content, std::uint32_t simSeed) {
    if (!content.levelFile.fromJson) {
        std::printf("ИИ: нужен JSON-уровень (--level N)\n");
        return 1;
    }
    SimState sim = initSim(content, simSeed);
    if (!sim.aiEnabled) {
        std::printf("ИИ: не включился для уровня\n");
        return 1;
    }
    const int side = sim.playerSide == 0 ? 1 : 0;

    // Чтобы проверить наступление, подводим своего воина к врагу: до этого
    // ИИ обязан стоять (см. --ai-hold-test).
    int playerMil = -1;
    int enemyMil = -1;
    for (const UnitState& u : sim.units) {
        if (!u.alive) continue;
        if (u.owner == sim.playerSide && isMilitaryUnit(content, u) &&
            playerMil < 0)
            playerMil = u.id;
        if (u.owner == side && isMilitaryUnit(content, u) && enemyMil < 0)
            enemyMil = u.id;
    }
    if (playerMil >= 0 && enemyMil >= 0) {
        for (UnitState& u : sim.units) {
            if (u.id == enemyMil) {
                for (UnitState& p : sim.units) {
                    if (p.id != playerMil) continue;
                    p.x = u.x + kCellUnits;
                    p.y = u.y;
                    p.hp = 500;   // чтобы дожил до реакции ИИ
                }
            }
        }
    } else {
        std::printf("ИИ: нет военных юнитов для проверки\n");
        return 1;
    }

    // Запоминаем стартовые позиции врага.
    struct Pos {
        int id;
        int x;
        int y;
    };
    std::vector<Pos> before;
    for (const UnitState& u : sim.units)
        if (u.alive && u.owner == side)
            before.push_back({u.id, u.x / kCellUnits, u.y / kCellUnits});

    bool waveEvent = false;
    bool hired = false;
    int waveCount = 0;
    int firstWaveTick = -1;
    const std::size_t unitsStart = sim.units.size();
    // Есть ли у ИИ здания, где вообще можно нанимать: на миссии 1 враг
    // без базы, и требовать найм нельзя.
    bool aiCanHire = false;
    for (const BuildingState& b : sim.buildings) {
        if (!b.alive || b.owner != side) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && !info->produces.empty()) aiCanHire = true;
    }
    for (int t = 0; t < 3000; ++t) {
        stepSim(sim, content);
        for (const std::string& ev : sim.events) {
            if (ev.find("ИИ: волна") != std::string::npos) {
                waveEvent = true;
                ++waveCount;
                if (firstWaveTick < 0) firstWaveTick = sim.tick;
            }
            if (ev.find("готов юнит") != std::string::npos) hired = true;
        }
    }
    // Диагностика: чем располагает ИИ к концу прогона.
    {
        const int money = content.resources.indexOfRole("money");
        const int wood = content.resources.indexOfRole("wood");
        std::printf("  ИИ: деньги %d, лес %d, юнитов %zu\n",
                    sim.pools[std::size_t(side)].amount(side, money),
                    sim.pools[std::size_t(side)].amount(side, wood),
                    sim.units.size());
        for (const BuildingState& b : sim.buildings) {
            if (!b.alive || b.owner != side) continue;
            const BuildingInfo* info = content.rules.building(b.type);
            std::printf("  ИИ-здание %d %s: очередь %d/%zu\n", b.id,
                        info ? info->key.c_str() : "?", b.produceType,
                        b.queue.size());
        }
        int aiCombat = 0;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == side && isMilitaryUnit(content, u))
                ++aiCombat;
        std::printf("  метрики: боевых %d, волн %d, первая %d, "
                    "starved %d, harvest %d%%, aggression %d%%\n",
                    aiCombat, waveCount, firstWaveTick,
                    sim.ai[side].starvedTicks,
                    sim.ai[side].harvestPercent,
                    sim.ai[side].aggressionPercent);
    }

    int moved = 0;
    for (const Pos& p : before) {
        for (const UnitState& u : sim.units) {
            if (u.id != p.id) continue;
            if (u.x / kCellUnits != p.x || u.y / kCellUnits != p.y) ++moved;
        }
    }

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    check("вражеские юниты были на карте", !before.empty());
    check("часть врагов сменила позицию", moved > 0);
    check("ИИ отправил волну", waveEvent);
    check("ИИ кого-то нанял", !aiCanHire || hired ||
                                  sim.units.size() > unitsStart);
    std::printf("  сдвинулось врагов: %d из %zu\n", moved, before.size());
    std::printf("итог: %s\n", fails == 0 ? "ИИ работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// ИИ не наступает, пока не увидит игрока: военные юниты вдали стоят.
int runAIHoldTests(Content& content, std::uint32_t simSeed) {
    if (!content.levelFile.fromJson) {
        std::printf("ИИ: нужен JSON-уровень\n");
        return 1;
    }
    SimState sim = initSim(content, simSeed);
    const int side = sim.playerSide == 0 ? 1 : 0;

    struct Pos {
        int id;
        int x;
        int y;
    };
    std::vector<Pos> far;
    for (const UnitState& u : sim.units) {
        if (!u.alive || u.owner != side) continue;
        if (!isMilitaryUnit(content, u)) continue;   // только военные
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        int best = 1 << 30;
        for (const UnitState& p : sim.units) {
            if (!p.alive || p.owner != sim.playerSide) continue;
            const int dx = std::abs(p.x / kCellUnits - ux);
            const int dy = std::abs(p.y / kCellUnits - uy);
            const int d = dx > dy ? dx : dy;
            if (d < best) best = d;
        }
        if (best > 10) far.push_back({u.id, ux, uy});
    }

    for (int t = 0; t < 600; ++t) stepSim(sim, content);

    int moved = 0;
    for (const Pos& p : far) {
        for (const UnitState& u : sim.units) {
            if (u.id != p.id) continue;
            if (u.x / kCellUnits != p.x || u.y / kCellUnits != p.y) ++moved;
        }
    }
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    check("есть дальние военные юниты", !far.empty());
    check("до обнаружения никто не ушёл", moved == 0);
    check("флаг тревоги не выставлен", sim.ai[side].alert == 0);
    std::printf("  дальних: %zu, сдвинулось: %d\n", far.size(), moved);
    std::printf("итог: %s\n", fails == 0 ? "ИИ держит позицию"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// ИИ умеет бить здания: подводим воина к дому игрока и проверяем урон.
int runAIBuildingTests(Content& content, std::uint32_t simSeed) {
    SimState sim = initSim(content, simSeed);
    const int side = sim.playerSide == 0 ? 1 : 0;

    int attackerId = -1;
    for (const UnitState& u : sim.units)
        if (u.alive && u.owner == side && isMilitaryUnit(content, u) &&
            attackerId < 0)
            attackerId = u.id;
    int buildingId = -1;
    int bx = 0;
    int by = 0;
    for (const BuildingState& b : sim.buildings)
        if (b.alive && b.owner == sim.playerSide) {
            buildingId = b.id;
            bx = b.cx;
            by = b.cy;
            break;
        }
    if (attackerId < 0 || buildingId < 0) {
        std::printf("ИИ-здание: нет воина или дома\n");
        return 1;
    }

    // Убираем юнитов игрока, чтобы проверить именно удар по зданию,
    // а не бой с охраной.
    for (UnitState& u : sim.units)
        if (u.owner == sim.playerSide) {
            u.alive = false;
            u.hp = 0;
        }

    // Ставим воина на свободную клетку рядом с домом и даём запас HP,
    // чтобы проверять урон по зданию, а не гибель от охраны.
    for (UnitState& u : sim.units) {
        if (u.id != attackerId) continue;
        u.hp = 1000;
        for (int r = 1; r <= 4; ++r) {
            bool placed = false;
            for (int dy = -r; dy <= r && !placed; ++dy)
                for (int dx = -r; dx <= r && !placed; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int x = bx + dx;
                    const int y = by + dy;
                    if (!sim.grid.free(x, y)) continue;
                    u.x = x * kCellUnits + kCellUnits / 2;
                    u.y = y * kCellUnits + kCellUnits / 2;
                    placed = true;
                }
            if (placed) break;
        }
    }

    int hpBefore = 0;
    for (const BuildingState& b : sim.buildings)
        if (b.id == buildingId) hpBefore = b.hp;
    const bool ordered = orderAttackBuilding(sim, attackerId, buildingId);
    for (int t = 0; t < 500; ++t) stepSim(sim, content);

    int hpAfter = 0;
    bool alive = false;
    for (const BuildingState& b : sim.buildings)
        if (b.id == buildingId) {
            hpAfter = b.hp;
            alive = b.alive;
        }

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    check("приказ атаковать дом принят", ordered);
    check("дом получил урон", !alive || hpAfter < hpBefore);
    check("разрушение попало в список",
          alive || !sim.razedBuildings.empty());
    std::printf("  HP дома: %d -> %d\n", hpBefore, hpAfter);
    std::printf("итог: %s\n", fails == 0 ? "удары по зданиям работают"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// После уничтожения военных цель волны — здание (selNEW); юнитов ИИ
// добивает локальным сканом боя. Если зданий нет — цель живой юнит.
int runAITargetTests(Content& content, std::uint32_t simSeed) {
    const int side = content.mission.human == 0 ? 1 : 0;
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // 1. Военных игрока нет, но есть здания и рабочий — цель здание.
    {
        SimState sim = initSim(content, simSeed);
        int worker = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != sim.playerSide) continue;
            if (isMilitaryUnit(content, u)) {
                u.alive = false;
                u.hp = 0;
            } else if (worker < 0) {
                worker = u.id;
            }
        }
        sim.ai[side].alert = 1;
        sim.ai[side].waveTimer = 0;
        bool targetsBuilding = false;
        for (int t = 0; t < 400 && !targetsBuilding; ++t) {
            stepSim(sim, content);
            if (sim.ai[side].targetBuildingId >= 0 &&
                sim.ai[side].targetUnitId == -1)
                targetsBuilding = true;
        }
        check("при живом рабочем цель — здание",
              worker >= 0 && targetsBuilding);
    }

    // 2. Зданий игрока нет — цель живой юнит (рабочий).
    {
        SimState sim = initSim(content, simSeed);
        int worker = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != sim.playerSide) continue;
            if (isMilitaryUnit(content, u)) {
                u.alive = false;
                u.hp = 0;
            } else if (worker < 0) {
                worker = u.id;
                u.hp = 1000;   // чтобы дожил до выбора цели
            }
        }
        for (BuildingState& b : sim.buildings)
            if (b.owner == sim.playerSide) b.alive = false;
        sim.ai[side].alert = 1;
        sim.ai[side].waveTimer = 0;
        bool targetsWorker = false;
        for (int t = 0; t < 400 && !targetsWorker; ++t) {
            stepSim(sim, content);
            if (sim.ai[side].targetUnitId == worker) targetsWorker = true;
        }
        check("без зданий цель — юнит", worker >= 0 && targetsWorker);
    }

    // 3. Авто-апгрейд ИИ (UP_TIM): при LEVEL + TIC_UP >= 53 уровень растёт.
    {
        SimState sim = initSim(content, simSeed);
        sim.research[side].blade = 0;
        sim.research[side].archer = 2;  // чтобы 750 ушли в клинок, а не в лук
        // Теперь апгрейд платный и требует кузню: даём здание и деньги.
        const BuildingInfo* smith = content.rules.buildingByKey("smith");
        if (!smith) smith = content.rules.buildingByKey("smith_kungi");
        if (smith) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = smith->id;
            b.owner = side;
            b.size = smith->size;
            b.hp = smith->health;
            b.alive = true;
            sim.buildings.push_back(b);
        }
        const int moneyIdx = content.resources.moneyIndex;
        if (moneyIdx >= 0) sim.pools[side].add(side, moneyIdx, 1000);
        sim.ai[side].upgradeCounter = 52;
        sim.tick = 97;
        stepSim(sim, content);
        check("UP_TIM: технологии ИИ растут за ресурсы",
              sim.research[side].blade == 1 && smith != nullptr);
    }

    // 4. Платная волна: без денег слот не тратится, после оплаты — стартует.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        const int moneyIdx = content.resources.moneyIndex;
        if (moneyIdx >= 0) {
            const int have = sim.pools[aiSide].amount(aiSide, moneyIdx);
            if (have > 0) sim.pools[aiSide].add(aiSide, moneyIdx, -have);
        }
        sim.ai[aiSide].waveRemaining = 1;
        sim.ai[aiSide].waveTimer = 0;
        sim.ai[aiSide].starvedTicks = 0;
        sim.tick = 5;
        updateAI(sim, content);
        check("платная волна: без денег слот сохранён и есть ожидание",
              sim.ai[aiSide].waveRemaining == 1 &&
                  sim.ai[aiSide].starvedTicks > 0);

        if (moneyIdx >= 0) sim.pools[aiSide].add(aiSide, moneyIdx, 2000);
        sim.ai[aiSide].waveTimer = 0;
        sim.tick = 13;
        updateAI(sim, content);
        check("платная волна: после оплаты юнит запущен",
              sim.ai[aiSide].waveRemaining == 0);
    }

    // 5. Лимит волновых бойцов: при перевесе ИИ новая волна не стартует.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        const int moneyIdx = content.resources.moneyIndex;
        if (moneyIdx >= 0) sim.pools[aiSide].add(aiSide, moneyIdx, 2000);
        UnitState player;
        player.id = sim.nextUnitId++;
        player.type = 4;
        player.owner = sim.playerSide;
        player.hp = 100;
        player.alive = true;
        sim.units.push_back(player);
        for (int i = 0; i < 20; ++i) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = 13;
            u.owner = aiSide;
            u.hp = 100;
            u.alive = true;
            u.aiRole = AiRole::Attacker;
            u.x = (20 + (i % 5)) * kCellUnits + kCellUnits / 2;
            u.y = (20 + (i / 5)) * kCellUnits + kCellUnits / 2;
            sim.units.push_back(u);
        }
        sim.ai[aiSide].waveRemaining = 0;
        sim.ai[aiSide].waveTimer = 0;
        sim.tick = 5;
        sim.rebuildOccupancy();
        updateAI(sim, content);
        check("лимит волн: перевес ИИ блокирует новую волну",
              sim.ai[aiSide].waveRemaining == 0 &&
                  sim.ai[aiSide].waveTimer == 64);
    }

    // 6. Последний боец волны, заказанный через обычное производство,
    // должен быть поднят в атаку вместе со своей волной, а не ждать
    // следующей. Проверяем реальный ненулевой таймер производства.
    {
        SimState sim = initSim(content, simSeed ^ 0x51A7u);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        const int aiSide = sim.aiSide();
        const int moneyIdx = content.resources.moneyIndex;
        if (moneyIdx >= 0) sim.pools[aiSide].add(aiSide, moneyIdx, 2000);
        AiState& ai = sim.ai[aiSide];
        ai.waveRemaining = 1;
        ai.waveTimer = 0;
        ai.waveUnitType = -1;
        ai.starvedTicks = 0;
        sim.tick = 5;
        sim.rebuildOccupancy();
        updateAI(sim, content);

        BuildingState* producer = nullptr;
        const int firstNewId = sim.nextUnitId;
        for (BuildingState& b : sim.buildings) {
            if (b.alive && b.owner == aiSide && b.produceType >= 0 &&
                b.produceTicksLeft > 0) {
                producer = &b;
                break;
            }
        }
        int plannedType = -1;
        if (producer) {
            plannedType = producer->produceType;
            producer->produceTicksLeft = 5;
        }

        const UnitState* waveUnit = nullptr;
        for (int t = 0; t < 24; ++t) {
            stepSim(sim, content);
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == aiSide && u.id >= firstNewId)
                    waveUnit = &u;
        }
        check("волна: последний заказанный боец поднят в свою волну",
              plannedType >= 0 && waveUnit &&
                  waveUnit->aiRole == AiRole::Attacker);
    }

    std::printf("итог: %s\n", fails == 0 ? "цели ИИ корректны" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Техпрофиль ИИ: pntINI в оригинале всегда читает k*-блок (sides[1]),
// независимо от MASTER. В кампании за кунгов игрок — сторона 1, ИИ играет
// за людей (сторона 0); старый код отдавал ИИ h*-профиль sides[0].
//
// Проверка синтетическая: блоки h* и k* заполняются разными значениями,
// поэтому подмена профиля видна и не зависит от данных конкретной карты.
int runAILimitProfileTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // 0. Реальные данные загруженного уровня: у ИИ профиль из k*-блока.
    // На кунговом уровне (MASTER=1) это ловит подмену на h*-блок.
    if (content.limits.valid) {
        SimState real = initSim(content, simSeed);
        const int aiSide = real.aiSide();
        check("реальный уровень: ИИ получает k* maxC/maxW",
              real.research[aiSide].cleric ==
                      content.limits.sides[kComputerLimitsIndex].maxCleric &&
                  real.research[aiSide].wizard ==
                      content.limits.sides[kComputerLimitsIndex].maxWizard);
    }

    // 1. Маппинг «сторона -> блок лимитов».
    check("limits: игрок-люди -> h*", limitsIndexForSide(0, 0) == 0);
    check("limits: игрок-кунги -> k*", limitsIndexForSide(1, 1) == 1);
    check("limits: ИИ-кунги (MASTER=0) -> k*",
          limitsIndexForSide(1, 0) == kComputerLimitsIndex);
    check("limits: ИИ-люди (MASTER=1) -> k*",
          limitsIndexForSide(0, 1) == kComputerLimitsIndex);
    check("limits: демо (playerSide=-1) -> k* у обеих сторон",
          limitsIndexForSide(0, -1) == kComputerLimitsIndex &&
              limitsIndexForSide(1, -1) == kComputerLimitsIndex);
    check("limits: недопустимая сторона -> -1",
          limitsIndexForSide(2, 0) == -1);

    // 2. Синтетический профиль: игрок — кунги (MASTER=1), ИИ — люди (0).
    Content c = content;
    c.limits.valid = true;
    c.mission.human = 1;
    SideLimits& h = c.limits.sides[0];   // блок людей
    SideLimits& k = c.limits.sides[1];   // блок кунгов
    h = SideLimits{};
    k = SideLimits{};
    h.tower = 1;
    h.archer = 1;
    h.horse = 0;
    h.shield = 1;
    h.blade = 2;
    h.maxCleric = 0;
    h.maxWizard = 0;
    h.maxB1 = 1;
    h.maxB2 = 0;
    k.tower = 4;
    k.archer = 2;
    k.horse = 3;
    k.shield = 2;
    k.blade = 1;
    k.maxCleric = 3;
    k.maxWizard = 2;
    k.maxB1 = 2;
    k.maxB2 = 4;

    SimState sim = initSim(c, simSeed);
    check("профиль: игрок — кунги", sim.playerSide == 1);
    check("профиль: ИИ играет за людей", sim.aiSide() == 0);
    check("игрок-кунги: archer из h* (cARC), horse пока из k*",
          sim.research[1].archer == h.archer &&
              sim.research[1].horse == k.horse);
    check("ИИ: archer/blade/shield/horse из k* (не h*)",
          sim.research[0].archer == k.archer &&
              sim.research[0].blade == k.blade &&
              sim.research[0].shield == k.shield &&
              sim.research[0].horse == k.horse);
    check("ИИ: cleric/wizard из k* maxC/maxW (не h*)",
          sim.research[0].cleric == k.maxCleric &&
              sim.research[0].wizard == k.maxWizard);

    // 3. Лимит крепости нанимаемого юнита: у ИИ — kTOWER.
    const char* const fortBlocked =
        "недоступно в этой миссии (уровень крепости)";
    auto readyBuilding = [](SimState& s, const Content& rulesContent,
                            int owner) -> int {
        for (const BuildingState& b : s.buildings)
            if (b.alive && b.owner == owner && b.buildProgress == 0)
                return b.id;
        const BuildingInfo* info = nullptr;
        for (const BuildingInfo& bi : rulesContent.rules.buildings)
            if (bi.key == "fort") {
                info = &bi;
                break;
            }
        // Для проверки лимита крепости годится любое здание: проверка
        // hTOWER/kTOWER идёт раньше проверки списка produces.
        if (!info && !rulesContent.rules.buildings.empty())
            info = &rulesContent.rules.buildings.front();
        if (!info) return -1;
        BuildingState b;
        b.id = s.nextBuildingId++;
        b.type = info->id;
        b.owner = owner;
        b.size = info->size;
        b.hp = info->health;
        b.alive = true;
        s.buildings.push_back(b);
        return b.id;
    };

    // kTOWER=4 > hTOWER=1: катапульта людей (тип 7, ранг 4) для ИИ разрешена.
    const int aiFort = readyBuilding(sim, c, sim.aiSide());
    check("ИИ: есть крепость для проверки найма", aiFort >= 0);
    if (aiFort >= 0) {
        std::string why;
        canQueueProduce(sim, c, aiFort, 7, &why, false);
        check("ИИ: kTOWER=4 разрешает катапульту (hTOWER=1 не мешает)",
              why != fortBlocked);
    }

    // Обратный случай: hTOWER=4, kTOWER=1 — ИИ всё равно ограничен k*.
    Content c2 = c;
    c2.limits.sides[0].tower = 4;
    c2.limits.sides[1].tower = 1;
    SimState sim2 = initSim(c2, simSeed);
    const int aiFort2 = readyBuilding(sim2, c2, sim2.aiSide());
    if (aiFort2 >= 0) {
        std::string why;
        canQueueProduce(sim2, c2, aiFort2, 7, &why, false);
        check("ИИ: kTOWER=1 блокирует катапульту (hTOWER=4 не спасает)",
              why == fortBlocked);
    }

    // 4. Сторона игрока не изменилась: при MASTER=0 игрок — люди (h*),
    // хотя k* больше.
    Content c3 = c;
    c3.mission.human = 0;
    c3.limits.sides[0].tower = 1;
    c3.limits.sides[1].tower = 4;
    SimState sim3 = initSim(c3, simSeed);
    check("игрок-люди: archer из h*-блока",
          sim3.research[0].archer == c3.limits.sides[0].archer);
    check("ИИ-кунги: archer из k*-блока",
          sim3.research[1].archer == c3.limits.sides[1].archer);
    const int playerFort = readyBuilding(sim3, c3, 0);
    if (playerFort >= 0) {
        std::string why;
        canQueueProduce(sim3, c3, playerFort, 7, &why, false);
        check("игрок: hTOWER=1 блокирует катапульту (k* не подменяет)",
              why == fortBlocked);
    }
    const int aiFort3 = readyBuilding(sim3, c3, 1);
    if (aiFort3 >= 0) {
        std::string why;
        canQueueProduce(sim3, c3, aiFort3, 16, &why, false);
        check("ИИ-кунги: kTOWER=4 разрешает катапульту", why != fortBlocked);
    }

    std::printf("итог: %s\n", fails == 0 ? "лимиты ИИ корректны"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Маги ИИ не должны останавливать собственный отход (updateAiMageReactions).
//
// Сценарий: маг ИИ уже идёт в точку отхода (дом охраны или точку сбора),
// враг в радиусе < 10. Раньше на следующем тике срабатывал бросок 7/8 и
// orderStop сбрасывал приказ — маг топтался на месте. Теперь начатый отход
// не прерывается, а неотступающий маг с шансом 1/2 останавливается и
// удерживает позицию (см. §2.23 плана ИИ).
int runAIMageRetreatTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Scenario {
        int action = -1;
        int targetX = -1;
        int targetY = -1;
        int wantX = -1;
        int wantY = -1;
        bool ready = false;
    };

    auto freeCell = [](const SimState& s, int cx, int cy, int& outX,
                       int& outY) -> bool {
        for (int r = 0; r <= 16; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (r > 0 && std::abs(dx) != r && std::abs(dy) != r)
                        continue;
                    const int x = cx + dx;
                    const int y = cy + dy;
                    if (x < 1 || y < 1 || x >= s.grid.width - 1 ||
                        y >= s.grid.height - 1)
                        continue;
                    if (!s.grid.free(x, y)) continue;
                    outX = x;
                    outY = y;
                    return true;
                }
            }
        }
        return false;
    };

    // useHome — отход домой, иначе к точке сбора. targetIsRetreat — маг
    // уже идёт в точку отхода; false — идёт в другую клетку (контроль
    // сохранения «замирания»).
    auto runScenario = [&](std::uint32_t seed, bool useHome,
                           bool targetIsRetreat, bool enemyNear,
                           int ticks) -> Scenario {
        SimState sim = initSim(content, seed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();

        const int aiSide = sim.aiSide();
        const int enemySide = sim.playerSide;

        int mx = -1;
        int my = -1;   // где стоит маг
        int rx = -1;
        int ry = -1;   // точка отхода
        int ox = -1;
        int oy = -1;   // другая цель движения
        if (!freeCell(sim, 20, 20, mx, my) ||
            !freeCell(sim, 26, 24, rx, ry) ||
            !freeCell(sim, 16, 27, ox, oy))
            return Scenario{};

        UnitState mage;
        mage.id = sim.nextUnitId++;
        mage.type = (aiSide == 0) ? 6 : 15;   // волшебник людей/кунгов
        mage.owner = aiSide;
        mage.alive = true;
        mage.action = UnitAction::Move;
        mage.aiRole =
            useHome ? AiRole::WizardGuard : AiRole::WizardAttack;
        mage.homeX = useHome ? rx : -1;
        mage.homeY = useHome ? ry : -1;
        mage.x = mx * kCellUnits + kCellUnits / 2;
        mage.y = my * kCellUnits + kCellUnits / 2;
        mage.targetX = targetIsRetreat ? rx : ox;
        mage.targetY = targetIsRetreat ? ry : oy;
        mage.hp = 100;
        if (const UnitStats* st = content.rules.unit(mage.type))
            mage.hp = st->health > 0 ? st->health : 100;
        sim.units.push_back(mage);
        sim.ai[aiSide].rallyX = useHome ? -1 : rx;
        sim.ai[aiSide].rallyY = useHome ? -1 : ry;

        if (enemyNear) {
            int fx = -1;
            int fy = -1;
            UnitState foe;
            foe.id = sim.nextUnitId++;
            foe.type = (enemySide == 0) ? 3 : 12;
            foe.owner = enemySide;
            foe.alive = true;
            foe.action = UnitAction::Idle;
            foe.hp = 60;
            if (freeCell(sim, mx + 2, my + 2, fx, fy)) {
                foe.x = fx * kCellUnits + kCellUnits / 2;
                foe.y = fy * kCellUnits + kCellUnits / 2;
                sim.units.push_back(foe);
            }
        }
        sim.rebuildOccupancy();

        for (int t = 0; t < ticks; ++t) updateAI(sim, content);

        Scenario out;
        out.wantX = mage.targetX;
        out.wantY = mage.targetY;
        for (const UnitState& u : sim.units) {
            if (u.id != mage.id) continue;
            out.action = int(u.action);
            out.targetX = u.targetX;
            out.targetY = u.targetY;
            out.ready = true;
        }
        return out;
    };

    // A. Отход домой: 16 зёрен — ни одно не должно сбросить приказ.
    int homeKept = 0;
    constexpr int kSeeds = 16;
    for (int i = 0; i < kSeeds; ++i) {
        const Scenario s = runScenario(
            simSeed + std::uint32_t(i) + 1u, /*useHome=*/true,
            /*targetIsRetreat=*/true, /*enemyNear=*/true, /*ticks=*/3);
        if (s.ready && s.action == int(UnitAction::Move) &&
            s.targetX == s.wantX && s.targetY == s.wantY)
            ++homeKept;
    }
    check("маг не прерывает отход домой (16 зёрен)", homeKept == kSeeds);

    // B. Отход к точке сбора (у атакующего мага нет дома).
    int rallyKept = 0;
    for (int i = 0; i < kSeeds; ++i) {
        const Scenario s = runScenario(
            simSeed + std::uint32_t(i) + 101u, /*useHome=*/false,
            /*targetIsRetreat=*/true, /*enemyNear=*/true, /*ticks=*/3);
        if (s.ready && s.action == int(UnitAction::Move) &&
            s.targetX == s.wantX && s.targetY == s.wantY)
            ++rallyKept;
    }
    check("маг не прерывает отход к точке сбора (16 зёрен)",
          rallyKept == kSeeds);

    // C. Контроль: маг идёт НЕ в точку отхода — с шансом 1/2 он остановится.
    int frozen = 0;
    for (int i = 0; i < kSeeds; ++i) {
        const Scenario s = runScenario(
            simSeed + std::uint32_t(i) + 201u, /*useHome=*/true,
            /*targetIsRetreat=*/false, /*enemyNear=*/true, /*ticks=*/1);
        if (s.ready && s.action == int(UnitAction::Idle)) ++frozen;
    }
    check("неотступающий маг может остановиться", frozen > 0);

    std::printf("итог: %s\n", fails == 0 ? "отход магов работает"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Стартовые рабочие ИИ: NEWenm сбрасывает «грузовой» тип 1/2/10/11 на
// пустой 0/9. Иначе рабочий стартует со спрайтом несущего и
// isCarryingCargo() считает его гружёным при carryAmount == 0.
//
// Проверка синтетическая: в копию content подставляются записи карты для
// обеих кампаний (ИИ-кунги 10/11 и ИИ-люди 1/2). Рабочие игрока не
// трогаются — проверяется, что их тип сохраняется.
int runAIStartWorkerTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Expected {
        int owner = 0;
        int fromType = 0;
        int wantType = 0;
        AiRole wantRole = AiRole::Guard;
        bool ai = false;
        const char* label = "";
    };

    auto runSide = [&](int playerSide, const std::vector<Expected>& list) {
        Content c = content;
        c.mission.human = playerSide;
        c.map.units.clear();
        for (std::size_t i = 0; i < list.size(); ++i) {
            UnitRecord rec;
            rec.owner = std::uint8_t(list[i].owner);
            rec.type = std::uint8_t(list[i].fromType);
            rec.x = std::uint8_t(8 + i % 16);
            rec.y = std::uint8_t(8 + i / 16);
            c.map.units.push_back(rec);
        }
        SimState sim = initSim(c, simSeed);
        check("сценарий: все стартовые юниты созданы",
              sim.units.size() == list.size());
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Expected& e = list[i];
            const UnitState* u = sim.findUnit(int(i));
            bool ok = u && u->alive && u->owner == e.owner &&
                      u->type == e.wantType;
            if (ok && e.ai) {
                ok = int(u->aiRole) == int(e.wantRole) &&
                     !isCarryingCargo(*u);
            }
            check(e.label, ok);
        }
    };

    // Игрок — люди (MASTER=0), ИИ — кунги: грузовые типы 10/11.
    runSide(0, {
        {1, 10, 9, AiRole::Lumberjack, true,
         "ИИ-лесоруб 10 -> 9, Lumberjack"},
        {1, 11, 9, AiRole::Miner, true, "ИИ-рудокоп 11 -> 9, Miner"},
        {1, 9, 9, AiRole::Builder, true, "ИИ-ремонтник 9 -> 9, Builder"},
        {0, 1, 1, AiRole::Guard, false, "рабочий игрока 1 не меняется"},
    });

    // Игрок — кунги (MASTER=1), ИИ — люди: грузовые типы 1/2.
    runSide(1, {
        {0, 1, 0, AiRole::Lumberjack, true,
         "ИИ-лесоруб 1 -> 0, Lumberjack"},
        {0, 2, 0, AiRole::Miner, true, "ИИ-рудокоп 2 -> 0, Miner"},
        {0, 0, 0, AiRole::Builder, true, "ИИ-ремонтник 0 -> 0, Builder"},
        {1, 10, 10, AiRole::Guard, false, "рабочий игрока 10 не меняется"},
    });

    std::printf("итог: %s\n", fails == 0 ? "стартовые рабочие ИИ корректны"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Заклинания магов ИИ: таблица ролей 10..17 (WWIZARD.A80).
//
// Проверяются ключевые отличия от прежнего кода:
//  * некромант (14) НЕ лечит 16 и НЕ накладывает пояс 18: это заклинания
//    священника (5); некромант владеет только 19..21/подъёмом скелетов;
//  * WizardGuard (11) при maxWizard>=2 кастует дождь/смерч;
//  * призыв ур. 3 доступен охраннику и роли 17+.
int runAIMageSpellTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct World {
        Content c;
        SimState sim;
    };

    auto makeWorld = [&](int maxCleric, int maxWizard) -> World {
        Content c = content;
        c.mission.human = 0;   // игрок — люди, ИИ — кунги (side 1)
        c.limits.valid = true;
        c.limits.sides[kComputerLimitsIndex].maxCleric = maxCleric;
        c.limits.sides[kComputerLimitsIndex].maxWizard = maxWizard;
        SimState sim = initSim(c, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        return World{std::move(c), std::move(sim)};
    };

    auto addUnit = [&](SimState& sim, int owner, int type, int cx, int cy,
                       AiRole role, int mana) -> int {
        UnitState un;
        un.id = sim.nextUnitId++;
        un.type = type;
        un.owner = owner;
        un.alive = true;
        un.action = UnitAction::Idle;
        un.aiRole = role;
        un.x = cx * kCellUnits + kCellUnits / 2;
        un.y = cy * kCellUnits + kCellUnits / 2;
        un.mana = mana;
        if (const UnitStats* st = content.rules.unit(type))
            un.hp = st->health > 0 ? st->health : 50;
        sim.units.push_back(un);
        return un.id;
    };

    auto hasEvent = [](const SimState& s, const char* needle) {
        for (const std::string& e : s.events)
            if (e.find(needle) != std::string::npos) return true;
        return false;
    };

    // A. Некромант не может лечить раненого союзника заклинанием 16;
    //    это по-прежнему делает священник (5).
    {
        World w = makeWorld(3, 3);
        const int mageId =
            addUnit(w.sim, 1, 14, 20, 20, AiRole::ClericAttack, 60);
        const int allyId = addUnit(w.sim, 1, 4, 22, 20, AiRole::Attacker, 0);
        w.sim.findUnit(allyId)->hp = 10;
        w.sim.rebuildOccupancy();
        const bool necroHeal =
            orderSpell(w.sim, w.c, mageId, 16, allyId, 0, 0);
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        const UnitState* ally = w.sim.findUnit(allyId);
        check("некромант не лечит союзника (16)",
              !necroHeal && mage && ally && ally->hp == 10 &&
                  mage->mana == 60 && !hasEvent(w.sim, "лечение"));

        World pw = makeWorld(3, 3);
        const int priestId =
            addUnit(pw.sim, 1, 5, 20, 20, AiRole::ClericAttack, 60);
        const int patientId =
            addUnit(pw.sim, 1, 4, 22, 20, AiRole::Attacker, 0);
        pw.sim.findUnit(patientId)->hp = 10;
        updateAI(pw.sim, pw.c);
        const UnitState* priest = pw.sim.findUnit(priestId);
        const UnitState* patient = pw.sim.findUnit(patientId);
        check("священник лечит союзника (16)",
              priest && patient && patient->hp > 10 &&
                  priest->mana < 60 && hasEvent(pw.sim, "лечение"));
    }

    // B. Некромант роль 14+ и maxCleric>=3 не получает пояс 18:
    //    пояс принадлежит священнику (5), а не некроманту.
    {
        World w = makeWorld(3, 3);
        const int mageId =
            addUnit(w.sim, 1, 14, 20, 20, AiRole(14), 239);
        const int allyId = addUnit(w.sim, 1, 4, 22, 20, AiRole::Attacker, 0);
        w.sim.rebuildOccupancy();
        const bool necroBelt =
            orderSpell(w.sim, w.c, mageId, 18, allyId, 0, 0);
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        const UnitState* ally = w.sim.findUnit(allyId);
        check("некромант не накладывает пояс (18)",
              !necroBelt && mage && ally && ally->auraTicks == 0 &&
                  mage->mana == 239 && !hasEvent(w.sim, "огненный пояс"));
    }

    // C. WizardGuard при maxWizard>=2 кастует смерч/дождь (14),
    //    а не призыв ур. 1.
    {
        World w = makeWorld(3, 2);
        const int mageId =
            addUnit(w.sim, 1, 15, 20, 20, AiRole::WizardGuard, 120);
        addUnit(w.sim, 0, 3, 26, 20, AiRole::Guard, 0);
        w.sim.rebuildOccupancy();
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        const bool field =
            !w.sim.spellFields.empty() && w.sim.spellFields[0].spell == 14;
        check("WizardGuard кастует смерч (14), не призыв",
              mage && field && mage->mana == 80 && hasEvent(w.sim, "смерч"));
    }

    // C2. Смерч ИИ ждёт такт TIC & 7, не создавая поле заранее.
    {
        World w = makeWorld(3, 2);
        const int mageId =
            addUnit(w.sim, 1, 15, 20, 20, AiRole::WizardGuard, 120);
        addUnit(w.sim, 0, 3, 26, 20, AiRole::Guard, 0);
        w.sim.rebuildOccupancy();
        w.sim.tick = 1;
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        check("WizardGuard ждёт такт смерча, поле не создано",
              mage && mage->pendingSpellId == 14 && mage->mana == 120 &&
                  w.sim.spellFields.empty());
        w.sim.tick = 8;
        updateManualSpells(w.sim, w.c);
        mage = w.sim.findUnit(mageId);
        check("WizardGuard кастует смерч после такта TIC & 7",
              mage && mage->pendingSpellId < 0 && mage->mana == 80 &&
                  !w.sim.spellFields.empty());
    }

    // D. Призыв ур. 3: WizardGuard и maxWizard>=3.
    {
        World w = makeWorld(3, 3);
        const int mageId =
            addUnit(w.sim, 1, 15, 20, 20, AiRole::WizardGuard, 239);
        w.sim.rebuildOccupancy();
        const std::size_t before = w.sim.units.size();
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        check("WizardGuard призывает ур. 3 (15)",
              mage && w.sim.units.size() == before + 1 && mage->mana == 0 &&
                  hasEvent(w.sim, "призван"));
    }

    // E. Роль 16 без 3-го уровня: призыв ур. 1 (13), а не демон (15).
    {
        World w = makeWorld(3, 2);
        const int mageId =
            addUnit(w.sim, 1, 15, 20, 20, AiRole(16), 239);
        w.sim.rebuildOccupancy();
        const std::size_t before = w.sim.units.size();
        updateAI(w.sim, w.c);
        const UnitState* mage = w.sim.findUnit(mageId);
        bool summonedSpider = false;
        for (const UnitState& u : w.sim.units)
            if (u.summoned && u.type == 18) summonedSpider = true;
        check("роль 16 при maxWizard=2 призывает ур. 1 (13)",
              mage && w.sim.units.size() == before + 1 && mage->mana == 179 &&
                  summonedSpider);
    }

    std::printf("итог: %s\n", fails == 0 ? "заклинания магов ИИ корректны"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// P5: недостижимая цель не должна запускать A* каждый тик.
//
// Если orderMove не построил путь (цель за стеной/водой), атакующий остаётся
// Idle и раньше пересчитывал маршрут каждый тик. Теперь неудача ставит
// u.timer = 16 (2 такта pntACT), и до его истечения приказ не повторяется.
int runAITargetRetryTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto addUnit = [&](SimState& sim, int owner, int type, int cx, int cy,
                       AiRole role) -> int {
        UnitState un;
        un.id = sim.nextUnitId++;
        un.type = type;
        un.owner = owner;
        un.alive = true;
        un.action = UnitAction::Idle;
        un.aiRole = role;
        un.x = cx * kCellUnits + kCellUnits / 2;
        un.y = cy * kCellUnits + kCellUnits / 2;
        if (const UnitStats* st = content.rules.unit(type))
            un.hp = st->health > 0 ? st->health : 50;
        sim.units.push_back(un);
        return un.id;
    };

    // 1. Цель окружена непроходимой стеной: orderMove не строит путь.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        // Приоритет цели теперь у зданий (selNEW), поэтому для проверки
        // именно юнита-цели убираем здания игрока.
        for (BuildingState& b : sim.buildings)
            if (b.owner == sim.playerSide) b.alive = false;
        const int w = sim.grid.width;
        const int h = sim.grid.height;
        check("карта пригодна для сценария", w > 25 && h > 25);
        if (w > 25 && h > 25) {
            const int ax = 5;
            const int ay = 5;
            const int ex = 20;
            const int ey = 20;
            // 13×13 стена: и цель, и все клетки вокруг неё (включая
            // запасные кольца orderMove до радиуса 6) непроходимы.
            for (int dy = -6; dy <= 6; ++dy)
                for (int dx = -6; dx <= 6; ++dx) {
                    const int x = ex + dx;
                    const int y = ey + dy;
                    if (x < 0 || y < 0 || x >= w || y >= h) continue;
                    sim.grid.blocked[std::size_t(y) * std::size_t(w) +
                                     std::size_t(x)] = 1;
                }
            const int attackerId =
                addUnit(sim, sim.aiSide(), 13, ax, ay, AiRole::Attacker);
            addUnit(sim, sim.playerSide, 4, ex, ey, AiRole::Guard);
            sim.rebuildOccupancy();

            updateAI(sim, content);
            const UnitState* attacker = sim.findUnit(attackerId);
            check("недостижимая цель: приказ не построен (Idle)",
                  attacker && attacker->action == UnitAction::Idle);
            check("недостижимая цель: повтор отложен на 16 тиков",
                  attacker && attacker->timer == 16);

            stepSim(sim, content);   // тик уменьшает таймер на 1
            attacker = sim.findUnit(attackerId);
            check("кулдаун уменьшается (16 -> 15), приказ не повторён",
                  attacker && attacker->timer == 15 &&
                      attacker->action == UnitAction::Idle);
        }
    }

    // 2. Достижимая цель: атакующий идёт, таймер не ставится.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        for (BuildingState& b : sim.buildings)
            if (b.owner == sim.playerSide) b.alive = false;
        // Убираем рельеф, чтобы маршрут точно был.
        std::fill(sim.grid.blocked.begin(), sim.grid.blocked.end(),
                  std::uint8_t{0});
        const int attackerId =
            addUnit(sim, sim.aiSide(), 13, 5, 5, AiRole::Attacker);
        addUnit(sim, sim.playerSide, 4, 10, 10, AiRole::Guard);
        sim.rebuildOccupancy();

        updateAI(sim, content);
        const UnitState* attacker = sim.findUnit(attackerId);
        check("достижимая цель: атакующий получил приказ идти",
              attacker && attacker->action == UnitAction::Move);
        check("достижимая цель: таймер повтора не выставлен",
              attacker && attacker->timer == 0);
    }

    std::printf("итог: %s\n", fails == 0 ? "повтор приказа без спама A*"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Мелкие расхождения с оригиналом:
//  1. REpeon: заказ рабочего отодвигает волну на 160 тиков;
//  2. ZAMENA: пост охранника подменяется и при levTYP == 0;
//  3. OUTme: призванные существа (type >= 18) не паникуют.
int runAISmallFixesTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto addUnit = [&](SimState& sim, int owner, int type, int cx, int cy,
                       AiRole role) -> int {
        UnitState un;
        un.id = sim.nextUnitId++;
        un.type = type;
        un.owner = owner;
        un.alive = true;
        un.action = UnitAction::Idle;
        un.aiRole = role;
        un.x = cx * kCellUnits + kCellUnits / 2;
        un.y = cy * kCellUnits + kCellUnits / 2;
        if (const UnitStats* st = content.rules.unit(type))
            un.hp = st->health > 0 ? st->health : 50;
        sim.units.push_back(un);
        return un.id;
    };

    // 1. REpeon: при заказе рабочего pntDEL += 20 (160 тиков волны).
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        const int moneyIdx = content.resources.moneyIndex;
        if (moneyIdx >= 0) sim.pools[aiSide].add(aiSide, moneyIdx, 1000);
        const BuildingInfo* mainInfo = content.rules.buildingByKey("main");
        if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
        check("REpeon: есть шаблон главного здания", mainInfo != nullptr);
        if (mainInfo) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = mainInfo->id;
            b.owner = aiSide;
            b.size = mainInfo->size;
            b.hp = mainInfo->health;
            b.alive = true;
            sim.buildings.push_back(b);
            sim.ai[aiSide].waveTimer = 100;
            sim.tick = 53;   // окно updateAiMaintenance (tick & 63 == 53)
            updateAI(sim, content);
            const int workerType = (aiSide == 0) ? 0 : 9;
            bool producing = false;
            for (const BuildingState& x : sim.buildings)
                if (x.alive && x.owner == aiSide &&
                    x.produceType == workerType)
                    producing = true;
            check("REpeon: рабочий поставлен в производство", producing);
            check("REpeon: волна отодвинута на 160 тиков",
                  sim.ai[aiSide].waveTimer == 100 - 1 + 160);
        }
    }

    // 2. ZAMENA: пост занимает WaveRecruit, levTYP влияет только на роль
    //    самого охранника.
    struct HelpWorld {
        SimState sim;
        int side = 0;
        int guard = -1;
        int wave = -1;
        int enemy = -1;
    };
    auto makeHelpWorld = [&]() -> HelpWorld {
        HelpWorld w;
        w.sim = initSim(content, simSeed);
        w.sim.aiEnabled = 1;
        w.sim.outcome = MissionOutcome::None;
        w.sim.units.clear();
        w.side = w.sim.aiSide();
        const int enemySide = w.sim.playerSide;
        w.guard = addUnit(w.sim, w.side, 13, 20, 20, AiRole::Guard);
        w.wave = addUnit(w.sim, w.side, 13, 22, 20, AiRole::WaveRecruit);
        w.enemy = addUnit(w.sim, enemySide, 4, 20, 21, AiRole::Guard);
        w.sim.findUnit(w.guard)->homeX = 20;
        w.sim.findUnit(w.guard)->homeY = 20;
        w.sim.rebuildOccupancy();
        return w;
    };

    {
        HelpWorld w = makeHelpWorld();
        triggerHelpMe(w.sim, w.side, 20, 20, w.enemy, 6, /*levTyp=*/0);
        const UnitState* guard = w.sim.findUnit(w.guard);
        const UnitState* wave = w.sim.findUnit(w.wave);
        check("ZAMENA (levTYP=0): пост занят WaveRecruit",
              wave && wave->aiRole == AiRole::Guard &&
                  wave->homeX == 20 && wave->homeY == 20);
        check("ZAMENA (levTYP=0): охранник остался Guard",
              guard && guard->aiRole == AiRole::Guard);
    }
    {
        HelpWorld w = makeHelpWorld();
        triggerHelpMe(w.sim, w.side, 20, 20, w.enemy, 6, /*levTyp=*/1);
        const UnitState* guard = w.sim.findUnit(w.guard);
        const UnitState* wave = w.sim.findUnit(w.wave);
        check("ZAMENA (levTYP=1): пост занят WaveRecruit",
              wave && wave->aiRole == AiRole::Guard && wave->homeX == 20);
        check("ZAMENA (levTYP=1): охранник стал Attacker",
              guard && guard->aiRole == AiRole::Attacker &&
                  guard->homeX == -1);
    }

    // 3. OUTme: призванное существо (type >= 18) не поддаётся панике.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        const int normal =
            addUnit(sim, aiSide, 13, 20, 20, AiRole::Attacker);
        const int summoned =
            addUnit(sim, aiSide, 18, 21, 20, AiRole::Attacker);
        sim.rebuildOccupancy();

        bool acted = false;
        for (int i = 0; i < 2000 && !acted; ++i) {
            triggerAiRetreat(sim, aiSide, 20, 20);
            const UnitState* n = sim.findUnit(normal);
            if (n && n->aiRole == AiRole::WaveRecruit) acted = true;
        }
        const UnitState* s = sim.findUnit(summoned);
        check("OUTme: паника сработала", acted);
        check("OUTme: призванный тип 18 не паникует",
              s && s->aiRole == AiRole::Attacker);
    }

    std::printf("итог: %s\n", fails == 0 ? "мелкие правки ИИ работают"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

// Балансировка агрессивности ИИ:
//  * selTAR сначала выбирает здание игрока, юнит — только если зданий нет;
//  * при levTYP == 2 в атаку выдёргиваются только охранники в радиусе 28
//    от точки сбора или сил игрока (3 попытки на норме, 6 на сложной).
int runAIAggressionTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-60s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto addUnit = [&](SimState& sim, int owner, int type, int cx, int cy,
                       AiRole role) -> int {
        UnitState un;
        un.id = sim.nextUnitId++;
        un.type = type;
        un.owner = owner;
        un.alive = true;
        un.action = UnitAction::Idle;
        un.aiRole = role;
        un.x = cx * kCellUnits + kCellUnits / 2;
        un.y = cy * kCellUnits + kCellUnits / 2;
        if (const UnitStats* st = content.rules.unit(type))
            un.hp = st->health > 0 ? st->health : 50;
        sim.units.push_back(un);
        return un.id;
    };

    // 1. Есть и здание, и юнит игрока — цель здание.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        // Оставляем только одно здание игрока, чтобы выбор был однозначен.
        for (BuildingState& b : sim.buildings)
            if (b.owner != aiSide) b.alive = false;
        const BuildingInfo* bi = content.rules.buildingByKey("hut");
        if (!bi) bi = content.rules.buildingByKey("fort");
        if (!bi && !content.rules.buildings.empty())
            bi = &content.rules.buildings.front();
        check("есть шаблон здания для цели", bi != nullptr);
        if (bi) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = bi->id;
            b.owner = sim.playerSide;
            b.size = bi->size;
            b.hp = bi->health;
            b.alive = true;
            b.cx = 12;
            b.cy = 12;
            sim.buildings.push_back(b);
            addUnit(sim, sim.playerSide, 4, 14, 12, AiRole::Guard);
            sim.rebuildOccupancy();
            updateAI(sim, content);
            const AiState& ai = sim.ai[aiSide];
            check("selTAR: при здании и юните выбран дом",
                  ai.targetBuildingId >= 0 && ai.targetUnitId == -1);
        }
    }

    // 2. Зданий у игрока нет — цель живой юнит.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        for (BuildingState& b : sim.buildings)
            if (b.owner != aiSide) b.alive = false;
        addUnit(sim, sim.playerSide, 4, 14, 12, AiRole::Guard);
        sim.rebuildOccupancy();
        updateAI(sim, content);
        const AiState& ai = sim.ai[aiSide];
        check("selTAR: без зданий выбран юнит",
              ai.targetUnitId >= 0 && ai.targetBuildingId == -1);
    }

    // 3. levTYP == 2: дальний охранник (> 20 от сил игрока) не выдёргивается,
    //    ближний (<= 20) — да. Точка сбора намеренно не участвует.
    {
        Content c = content;
        c.limits.valid = true;
        c.limits.levTyp = 2;

        int nearPromoted = 0;
        int farPromoted = 0;
        constexpr int kSeeds = 32;
        for (int i = 0; i < kSeeds; ++i) {
            SimState sim = initSim(c, simSeed + std::uint32_t(i) + 1u);
            sim.aiEnabled = 1;
            sim.outcome = MissionOutcome::None;
            sim.units.clear();
            const int aiSide = sim.aiSide();
            // Никаких зданий игрока: дальность считается до его юнитов.
            for (BuildingState& b : sim.buildings)
                if (b.owner != aiSide) b.alive = false;
            const int nearId =
                addUnit(sim, aiSide, 13, 20, 30, AiRole::Guard);
            const int farId =
                addUnit(sim, aiSide, 13, 25, 8, AiRole::Guard);
            // Якорь — юнит игрока: ближний охранник в 5 клетках, дальний в 22
            // (между новым радиусом 20 и старым 28).
            addUnit(sim, sim.playerSide, 4, 25, 30, AiRole::Guard);
            sim.ai[aiSide].rallyX = -1;
            sim.ai[aiSide].rallyY = -1;
            // Волна уже собрана и ждёт только завершения (здесь — без
            // незавершённого производства); проверяем засаду levTYP=2.
            sim.ai[aiSide].waveRemaining = 0;
            sim.ai[aiSide].waveAwaitingPromotion = true;
            sim.ai[aiSide].waveTimer = 0;
            sim.tick = 5;   // окно pntACT: updateAiWaves
            sim.rebuildOccupancy();

            updateAI(sim, c);
            const UnitState* nearU = sim.findUnit(nearId);
            const UnitState* farU = sim.findUnit(farId);
            if (nearU && nearU->aiRole == AiRole::Attacker) ++nearPromoted;
            if (farU && farU->aiRole == AiRole::Attacker) ++farPromoted;
        }
        check("levTYP=2: дальний охранник (> 20) не выдёргивается",
              farPromoted == 0);
        check("levTYP=2: ближний охранник (<= 20) выдёргивается",
              nearPromoted > 0);
    }

    // 4. Охрана замечает рабочего на дороге и не убегает сразу, если он
    //    спрятался в руднике.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        for (BuildingState& b : sim.buildings) b.alive = false;
        const int aiSide = sim.aiSide();
        const int homeX = 25;
        const int homeY = 30;
        const int guardId = addUnit(sim, aiSide, 13, 30, 30, AiRole::Guard);
        if (UnitState* guard = sim.findUnit(guardId)) {
            guard->homeX = homeX;
            guard->homeY = homeY;
            guard->timer = 0;
        }
        // Рабочий ровно в 6 клетках: старый guardScan = 4 его не видел.
        const int workerId =
            addUnit(sim, sim.playerSide, 0, 36, 30, AiRole::Guard);
        sim.ai[aiSide].waveTimer = 100000;
        sim.ai[aiSide].waveRemaining = 0;
        for (int y = 15; y <= 45; ++y)
            for (int x = 15; x <= 45; ++x)
                if (x >= 0 && y >= 0 && x < sim.grid.width &&
                    y < sim.grid.height)
                    sim.grid.blocked[std::size_t(y) * sim.grid.width +
                                     std::size_t(x)] = 0;
        sim.rebuildOccupancy();

        updateCombat(sim, content);
        const UnitState* guard = sim.findUnit(guardId);
        check("охрана ИИ замечает рабочего в 6 клетках",
              guard && guard->targetId == workerId);

        if (UnitState* worker = sim.findUnit(workerId)) worker->inside = true;
        updateCombat(sim, content);
        guard = sim.findUnit(guardId);
        check("охрана сбрасывает цель на вошедшего в рудник",
              guard && guard->targetId == -1);
        check("охрана держит позицию (timer == 45)",
              guard && guard->timer == 45);

        updateAI(sim, content);
        guard = sim.findUnit(guardId);
        check("охрана не возвращается на пост сразу",
              guard && guard->action == UnitAction::Idle);

        if (UnitState* g = sim.findUnit(guardId)) g->timer = 0;
        updateAI(sim, content);
        guard = sim.findUnit(guardId);
        check("после задержки охрана возвращается на пост",
              guard && (guard->action == UnitAction::Move ||
                        (guard->x / kCellUnits == homeX &&
                         guard->y / kCellUnits == homeY)));
    }

    // 5. Узкий коридор: второй воин не дёргается, а ждёт, пока передний
    //    освободит проход.
    {
        Content tc = content;
        tc.map.width = 24;
        tc.map.height = 24;
        tc.map.tiles.assign(24 * 24, 1);
        for (int x = 4; x <= 17; ++x) {
            tc.map.tiles[11 * 24 + x] = 66;
            tc.map.tiles[13 * 24 + x] = 66;
        }
        for (int y = 11; y <= 13; ++y) {
            tc.map.tiles[y * 24 + 4] = 66;
            tc.map.tiles[y * 24 + 17] = 66;
        }
        tc.map.tiles[12 * 24 + 16] = 66;   // за врагом прохода нет

        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        sim.buildings.clear();
        const int enemyId =
            addUnit(sim, sim.aiSide(), 13, 15, 12, AiRole::Guard);
        const int frontId =
            addUnit(sim, sim.playerSide, 4, 12, 12, AiRole::Guard);
        const int backId =
            addUnit(sim, sim.playerSide, 4, 8, 12, AiRole::Guard);
        for (int id : {frontId, backId, enemyId}) {
            if (UnitState* u = sim.findUnit(id)) u->hp = 5000;
        }
        // Передний воин стоит на месте (не реагирует), враг тоже пассивен:
        // проверяем именно ожидание заднего в заторе.
        if (UnitState* front = sim.findUnit(frontId))
            front->stance = UnitStance::MoveOnly;
        if (UnitState* foe = sim.findUnit(enemyId))
            foe->stance = UnitStance::MoveOnly;
        sim.rebuildOccupancy();
        orderAttack(sim, backId, enemyId);

        if (UnitState* front = sim.findUnit(frontId)) {
            front->alive = false;
            front->hp = 0;
        }
        sim.rebuildOccupancy();
        bool reached = false;
        for (int t = 0; t < 400 && !reached; ++t) {
            stepSim(sim, tc);
            const UnitState* back = sim.findUnit(backId);
            const UnitState* foe = sim.findUnit(enemyId);
            if (back && foe && back->targetId == enemyId &&
                (back->action == UnitAction::Attack ||
                 (std::max(std::abs(back->x / kCellUnits -
                                    foe->x / kCellUnits),
                           std::abs(back->y / kCellUnits -
                                    foe->y / kCellUnits)) <= 1)))
                reached = true;
        }
        check("узкий проход: после освобождения второй воин атакует",
              reached);
    }

    // 6. Прямая проверка updateMovement: в заторе боец получает паузу,
    //    а не перестраивает маршрут каждый тик.
    {
        Content tc = content;
        tc.map.width = 20;
        tc.map.height = 20;
        tc.map.tiles.assign(20 * 20, 1);
        for (int x = 3; x <= 15; ++x) {
            tc.map.tiles[9 * 20 + x] = 66;
            tc.map.tiles[11 * 20 + x] = 66;
        }
        for (int y = 9; y <= 11; ++y) {
            tc.map.tiles[y * 20 + 3] = 66;
            tc.map.tiles[y * 20 + 15] = 66;
        }

        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 0;
        sim.units.clear();
        sim.buildings.clear();
        const int frontId =
            addUnit(sim, sim.playerSide, 4, 10, 10, AiRole::Guard);
        const int backId =
            addUnit(sim, sim.playerSide, 4, 8, 10, AiRole::Guard);
        const int foeId =
            addUnit(sim, sim.aiSide(), 13, 12, 10, AiRole::Guard);
        for (int id : {frontId, backId, foeId})
            if (UnitState* u = sim.findUnit(id)) {
                u->hp = 5000;
                u->stance = UnitStance::MoveOnly;
            }
        if (UnitState* back = sim.findUnit(backId)) {
            back->action = UnitAction::Move;
            back->targetId = foeId;
            back->targetX = 11;
            back->targetY = 10;
            back->path = {sim.grid.pack(9, 10), sim.grid.pack(10, 10),
                          sim.grid.pack(11, 10)};
            back->pathIndex = 0;
        }
        sim.rebuildOccupancy();

        bool stopped = false;
        for (int t = 0; t < 40 && !stopped; ++t) {
            updateMovement(sim, tc);
            const UnitState* back = sim.findUnit(backId);
            stopped = back && back->action == UnitAction::Idle &&
                      back->timer == 15;
        }
        check("узкий проход: updateMovement ставит паузу 15", stopped);

        if (UnitState* front = sim.findUnit(frontId)) {
            front->alive = false;
            front->hp = 0;
        }
        if (UnitState* back = sim.findUnit(backId)) {
            back->timer = 0;
            back->action = UnitAction::Idle;
        }
        sim.rebuildOccupancy();
        orderMove(sim, backId, 11, 10);
        for (int t = 0; t < 60; ++t) updateMovement(sim, tc);
        const UnitState* back = sim.findUnit(backId);
        check("узкий проход: после освобождения путь свободен",
              back && back->x / kCellUnits >= 10);
    }

    // 7. Завершение волны поднимает только WaveRecruit, а не весь
    //    осадный гарнизон. Это регрессия уровня 8: три стартовые
    //    катапульты-охранника не должны одновременно срываться в атаку.
    {
        Content c = content;
        c.limits.valid = true;
        c.limits.sides[1].tower = 4;
        c.limits.levTyp = 0;
        SimState sim = initSim(c, simSeed + 9101u);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        const std::vector<std::pair<int, int>> siegePositions = {
            {20, 20}, {26, 26}, {32, 32}};
        std::vector<int> guardIds;
        for (std::size_t i = 0; i < siegePositions.size(); ++i) {
            const int id = addUnit(sim, aiSide, 16,
                                   siegePositions[i].first,
                                   siegePositions[i].second, AiRole::Guard);
            guardIds.push_back(id);
            if (UnitState* u = sim.findUnit(id)) {
                u->homeX = siegePositions[i].first;
                u->homeY = siegePositions[i].second;
            }
        }
        const int waveId =
            addUnit(sim, aiSide, 13, 24, 24, AiRole::WaveRecruit);
        AiState& ai = sim.ai[aiSide & 1];
        ai.waveRemaining = 0;
        ai.waveAwaitingPromotion = true;
        ai.waveTimer = 0;
        ai.waveUnitType = 13;
        sim.tick = 5;
        sim.rebuildOccupancy();
        updateAI(sim, c);
        bool guardsStay = true;
        for (int id : guardIds) {
            const UnitState* u = sim.findUnit(id);
            if (!u || u->aiRole != AiRole::Guard) guardsStay = false;
        }
        check("волна: стартовые катапульты-охранники не подняты",
              guardsStay);
        const UnitState* wave = sim.findUnit(waveId);
        check("волна: WaveRecruit переведён в атаку",
              wave && wave->aiRole == AiRole::Attacker);
    }

    // 8. Произведённая осадная катапульта по-прежнему сразу Attacker:
    //    исправление волны не должно отбирать у неё немедленную атаку.
    {
        Content c = content;
        SimState sim = initSim(c, simSeed + 9102u);
        sim.aiEnabled = 0;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        const int aiSide = sim.aiSide();
        BuildingState* producer = nullptr;
        for (BuildingState& b : sim.buildings) {
            if (b.alive && b.owner == aiSide && b.buildProgress <= 0) {
                producer = &b;
                break;
            }
        }
        check("производство ИИ: есть готовое здание", producer != nullptr);
        bool producedSiege = false;
        if (producer) {
            const std::uint32_t before = sim.nextUnitId;
            producer->produceType = 16;
            producer->produceTicksLeft = 0;
            updateProduce(sim, c);
            for (const UnitState& u : sim.units) {
                if (u.id >= int(before) && u.owner == aiSide &&
                    u.type == 16 && u.aiRole == AiRole::Attacker)
                    producedSiege = true;
            }
        }
        check("производство ИИ: катапульта сразу Attacker", producedSiege);
    }

    std::printf("итог: %s\n", fails == 0 ? "агрессивность ИИ сбалансирована"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

int runAIWavesRequireProducerTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-64s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    const BuildingInfo* hut = content.rules.buildingByKey("hut");
    if (!hut) hut = content.rules.buildingByKey("shack");
    const BuildingInfo* producer = content.rules.buildingByKey("fort");
    if (!producer || producer->produces.empty()) {
        producer = nullptr;
        for (const BuildingInfo& b : content.rules.buildings)
            if (!b.produces.empty()) {
                producer = &b;
                break;
            }
    }
    check("есть хижина без produces", hut && hut->produces.empty());
    check("есть здание с produces", producer != nullptr);
    if (!hut || !producer) return fails == 0 ? 0 : 1;

    auto setup = [&](const BuildingInfo* extra) -> SimState {
        Content tc = content;
        tc.limits.valid = true;
        tc.limits.levTyp = 2;
        tc.map.width = 24;
        tc.map.height = 24;
        tc.map.tiles.assign(24 * 24, 1);
        SimState sim = initSim(tc, simSeed);
        sim.aiEnabled = 1;
        sim.outcome = MissionOutcome::None;
        sim.units.clear();
        sim.buildings.clear();
        const int side = sim.aiSide();
        BuildingState h;
        h.id = sim.nextBuildingId++;
        h.type = hut->id;
        h.owner = side;
        h.size = hut->size;
        h.hp = hut->health;
        h.alive = true;
        h.cx = 10;
        h.cy = 10;
        sim.buildings.push_back(h);
        if (extra) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = extra->id;
            b.owner = side;
            b.size = extra->size;
            b.hp = extra->health;
            b.alive = true;
            b.cx = 14;
            b.cy = 10;
            sim.buildings.push_back(b);
        }
        UnitState guard;
        guard.id = sim.nextUnitId++;
        guard.type = 13;
        guard.owner = side;
        guard.hp = 100;
        guard.alive = true;
        guard.action = UnitAction::Idle;
        guard.aiRole = AiRole::Guard;
        guard.x = 12 * kCellUnits + kCellUnits / 2;
        guard.y = 10 * kCellUnits + kCellUnits / 2;
        sim.units.push_back(guard);
        UnitState recruit = guard;
        recruit.id = sim.nextUnitId++;
        recruit.aiRole = AiRole::WaveRecruit;
        recruit.x = 13 * kCellUnits + kCellUnits / 2;
        sim.units.push_back(recruit);
        sim.ai[side].waveRemaining = 1;
        sim.ai[side].waveTimer = 0;
        sim.tick = 5;
        sim.rebuildOccupancy();
        updateAI(sim, tc);
        return sim;
    };

    {
        SimState sim = setup(nullptr);
        const int side = sim.aiSide();
        bool guardStill = false;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == side && u.aiRole == AiRole::Guard)
                guardStill = true;
        check("без producer волна не собирается (waveRemaining == 0)",
              sim.ai[side].waveRemaining == 0);
        check("без producer охрана остаётся Guard", guardStill);
    }
    {
        SimState sim = setup(producer);
        const int side = sim.aiSide();
        bool attacker = false;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == side &&
                u.aiRole == AiRole::Attacker)
                attacker = true;
        check("с producer волна отправляет Attacker", attacker);
    }

    std::printf("итог: %s\n", fails == 0 ? "волны требуют producer"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
