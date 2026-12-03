// core/sim_ai — тактический ИИ: реализация.
#include "core/sim_ai.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "core/group.h"
#include "core/rules.h"

namespace br {

namespace {

// Роль юнита по данным каталога.
std::string roleOf(const Content& content, int type) {
    const UnitSprite* sp = content.catalog.byId(type);
    return sp ? sp->role : std::string();
}

// Военный юнит (не рабочий, не герой-без-атаки).
bool isMilitary(const Content& content, const UnitState& u) {
    const std::string role = roleOf(content, u.type);
    if (role == "worker" || role == "hero") return false;
    const UnitStats* st = content.rules.unit(u.type);
    return st && (st->attack > 0 || st->attackType != "none");
}

int nearestEnemyUnit(const SimState& state, int side, int cx, int cy,
                     int maxDist) {
    int best = -1;
    int bestDist = maxDist + 1;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner == side) continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dx = std::abs(ux - cx);
        const int dy = std::abs(uy - cy);
        const int dist = dx > dy ? dx : dy;
        if (dist < bestDist) {
            bestDist = dist;
            best = u.id;
        }
    }
    return best;
}

// Ближайшая цель игрока: сначала военные юниты, затем рабочие, затем
// здания. Именно так ИИ доводит бой до конца, а не «убил одного и ушёл».
bool playerTarget(const SimState& state, const Content& content, int playerSide,
                  int fromX, int fromY, int& outUnit, int& outBuilding, int& tx,
                  int& ty) {
    outUnit = -1;
    outBuilding = -1;
    int bestDist = 1 << 30;
    bool foundMilitary = false;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != playerSide) continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dist = std::max(std::abs(ux - fromX), std::abs(uy - fromY));
        const bool military = isMilitary(content, u);
        // Военный приоритет: даже дальний воин важнее рабочего рядом.
        if (military && !foundMilitary) {
            foundMilitary = true;
            bestDist = dist;
            outUnit = u.id;
            tx = ux;
            ty = uy;
            continue;
        }
        if (military == foundMilitary && dist < bestDist) {
            bestDist = dist;
            outUnit = u.id;
            tx = ux;
            ty = uy;
        }
    }
    if (outUnit >= 0) return true;

    bestDist = 1 << 30;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != playerSide) continue;
        const int dist = std::max(std::abs(b.cx - fromX), std::abs(b.cy - fromY));
        if (dist < bestDist) {
            bestDist = dist;
            outBuilding = b.id;
            tx = b.cx;
            ty = b.cy;
        }
    }
    return outBuilding >= 0;
}

// Рабочие: свободные — на добычу; при нехватке золота переводим лесоруба
// в шахту (иначе экономика ИИ навсегда остаётся деревянной).
void aiWorkers(SimState& state, const Content& content, int side) {
    const int wood = content.resources.indexOfRole("wood");
    const int money = content.resources.indexOfRole("money");
    const int woodAmount =
        wood >= 0 ? state.pools[std::size_t(side)].amount(side, wood) : 0;
    const int moneyAmount =
        money >= 0 ? state.pools[std::size_t(side)].amount(side, money) : 0;
    const bool needWood = woodAmount < 250;
    const bool needMoney = moneyAmount < 600;

    // Сколько рабочих уже занято шахтой и лесом.
    int miners = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) != "worker") continue;
        if (u.harvestX >= 0 && u.harvestMine) ++miners;
    }

    int assigned = 0;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) != "worker") continue;
        // Уже занятого лесоруба переводим в шахту при нехватке золота.
        if (needMoney && miners < 2 && u.harvestX >= 0 && !u.harvestMine) {
            if (orderHarvest(state, content, u.id, true)) {
                ++miners;
                continue;
            }
        }
        if (u.action != UnitAction::Idle || u.harvestPhase != 0) continue;
        if (assigned >= 2) break;
        // Один рабочий на лес, один на золото (если лес не в дефиците).
        const bool mine = needWood ? false : (assigned == 0);
        if (orderHarvest(state, content, u.id, mine)) ++assigned;
    }
}

// Найм в зданиях ИИ.
void aiProduction(SimState& state, const Content& content, int side) {
    const int money = content.resources.indexOfRole("money");
    if (money < 0) return;
    if (state.pools[std::size_t(side)].amount(side, money) < 200) return;
    int orders = 0;
    for (BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        if (b.produceType >= 0) continue;
        if (orders >= 2) break;
        const BuildingInfo* info = content.rules.building(b.type);
        if (!info || info->produces.empty()) continue;
        // Берём первого доступного по деньгам.
        for (int type : info->produces) {
            const UnitStats* st = content.rules.unit(type);
            if (!st) continue;
            if (state.pools[std::size_t(side)].amount(side, money) <
                st->hireCost + 100)
                continue;
            std::string why;
            if (orderProduce(state, content, b.id, type, &why, false)) {
                ++orders;
                break;
            }
        }
    }
}

// Армия: собрать свободных и отправить волной, но только после того, как
// враг обнаружен. До обнаружения воины стоят на своих местах (как в
// оригинале) и отвечают только авто-охраной в радиусе сканирования.
void aiArmy(SimState& state, const Content& content, int side) {
    std::vector<int> idle;
    int fromX = 0;
    int fromY = 0;
    int count = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (!isMilitary(content, u)) continue;
        fromX += u.x / kCellUnits;
        fromY += u.y / kCellUnits;
        ++count;
        if (u.action == UnitAction::Idle) idle.push_back(u.id);
    }
    if (idle.empty()) return;
    if (count > 0) {
        fromX /= count;
        fromY /= count;
    }

    // Охрана: враг рядом со зданием — атакуем без ожидания волны.
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        const int foe = nearestEnemyUnit(state, side, b.cx, b.cy, 7);
        if (foe >= 0) {
            for (int id : idle)
                orderAttack(state, id, foe);
            return;
        }
    }

    if (!state.aiAlert) return;
    if (state.aiWaveTimer > 0) return;
    if (idle.size() < 2) return;

    int targetUnit = -1;
    int targetBuilding = -1;
    int tx = 0;
    int ty = 0;
    if (!playerTarget(state, content, state.playerSide, fromX, fromY, targetUnit,
                      targetBuilding, tx, ty))
        return;

    int given = 0;
    if (targetUnit >= 0) {
        for (int id : idle)
            if (orderAttack(state, id, targetUnit)) ++given;
    } else if (targetBuilding >= 0) {
        for (int id : idle)
            if (orderAttackBuilding(state, id, targetBuilding)) ++given;
    }
    if (given > 0) {
        state.aiWaveSize = given;
        state.aiWaveTimer = 150 + randomBelow(state, 100);
        state.events.push_back(
            "ИИ: волна из " + std::to_string(given) + " юнитов атакует " +
            (targetUnit >= 0 ? "юнит " + std::to_string(targetUnit)
                             : "здание " + std::to_string(targetBuilding)));
    }
}

}  // namespace

void updateAI(SimState& state, const Content& content) {
    if (!state.aiEnabled || state.outcome != MissionOutcome::None) return;
    if (state.aiWaveTimer > 0) --state.aiWaveTimer;

    // Решения принимаем не каждый тик: 50 Гц для планировщика слишком часто.
    if ((state.tick & 7) != 3) return;

    for (int side = 0; side < 2; ++side) {
        if (side == state.playerSide) continue;

        // Обнаружение: воины стоят, пока не увидят юнита игрока (или пока
        // по ним не ударят — тогда retaliateId уже выставлен).
        if (!state.aiAlert) {
            bool spotted = false;
            for (const UnitState& u : state.units) {
                if (!u.alive || u.owner != side) continue;
                if (u.retaliateId >= 0) {
                    spotted = true;
                    break;
                }
                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                if (nearestEnemyUnit(state, side, ux, uy, 6) >= 0) {
                    spotted = true;
                    break;
                }
            }
            if (spotted) {
                state.aiAlert = 1;
                state.events.push_back("ИИ: противник обнаружен");
            }
        }

        aiWorkers(state, content, side);
        // Найм и волны — пореже, чтобы не тратить ресурсы каждый тик.
        if ((state.tick % 48) == 3) aiProduction(state, content, side);
        if ((state.tick % 16) == 3) aiArmy(state, content, side);
    }
}

}  // namespace br
