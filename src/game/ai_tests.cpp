// game/ai_tests — проверка тактического ИИ.
#include "game/ai_tests.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/sim.h"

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
            if (ev.find("ИИ: волна") != std::string::npos) waveEvent = true;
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

// После уничтожения военных ИИ переключается на рабочих и здания.
int runAITargetTests(Content& content, std::uint32_t simSeed) {
    const int side = content.mission.human == 0 ? 1 : 0;
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // 1. Военных игрока нет — цель рабочий.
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
        bool targetsWorker = false;
        for (int t = 0; t < 400 && !targetsWorker; ++t) {
            stepSim(sim, content);
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == side && u.targetId == worker)
                    targetsWorker = true;
        }
        check("ИИ атакует рабочего", targetsWorker);
    }

    // 2. Юнитов игрока нет — цель здание.
    {
        SimState sim = initSim(content, simSeed);
        for (UnitState& u : sim.units)
            if (u.owner == sim.playerSide) {
                u.alive = false;
                u.hp = 0;
            }
        sim.ai[side].alert = 1;
        sim.ai[side].waveTimer = 0;
        bool targetsBuilding = false;
        for (int t = 0; t < 400 && !targetsBuilding; ++t) {
            stepSim(sim, content);
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == side && u.targetBuildingId >= 0)
                    targetsBuilding = true;
        }
        check("ИИ атакует здание", targetsBuilding);
    }

    // 3. Авто-апгрейд ИИ (UP_TIM): при LEVEL + TIC_UP >= 53 уровень растёт.
    {
        SimState sim = initSim(content, simSeed);
        sim.research[side].blade = 0;
        sim.ai[side].upgradeCounter = 52;
        sim.tick = 97;
        stepSim(sim, content);
        check("UP_TIM: технологии ИИ автоматически растут",
              sim.research[side].blade == 1);
    }

    std::printf("итог: %s\n", fails == 0 ? "цели ИИ корректны" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br