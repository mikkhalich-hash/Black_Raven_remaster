// core/sim_produce — найм юнитов и исследования: реализация.
#include "core/sim_internal.h"
#include "core/level.h"
#include "core/building_access.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace br {

namespace {

// Идентификаторы ветвей в порядке tech.json.
const char* const kBranchIds[7] = {"archer", "blade", "shield",
                                   "horse", "cleric_spells",
                                   "wizard_spells", "development"};

// Прибавка уровня ветки.
static void addResearchLevel(SimState& state, int side, int branch) {
    if (side < 0 || side > 1) return;
    SideResearch& r = state.research[std::size_t(side)];
    switch (branch) {
        case 0: ++r.archer; break;
        case 1: ++r.blade; break;
        case 2: ++r.shield; break;
        case 3: ++r.horse; break;
        case 4: ++r.cleric; break;
        case 5: ++r.wizard; break;
        case 6: ++r.development; break;
        default: break;
    }
}

// Предел слотов юнитов стороны (как в оригинале: 48 людей, 48 кунгов,
// 6 пленных). См. DEVELOPMENT_SPEC-v4, модуль 1.
int unitCapacity(int owner) {
    return owner == 2 ? 6 : 48;
}

// Сколько живых юнитов стороны уже есть.
int unitCount(const SimState& state, int owner) {
    int count = 0;
    for (const UnitState& u : state.units)
        if (u.alive && u.owner == owner) ++count;
    return count;
}

// Лимит еды: 4 * (число готовых изб) + 1. Применяется к типам < 18.
int foodLimit(const SimState& state, const Content& content, int owner) {
    int houses = 0;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != owner || b.buildProgress > 0) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && (info->key == "hut" || info->key == "shack")) ++houses;
    }
    return 4 * houses + 1;
}

// Сколько еды занято: юниты типа < 18 плюс заказанные в очередь.
int foodUsed(const SimState& state, int owner) {
    int used = 0;
    for (const UnitState& u : state.units)
        if (u.alive && u.owner == owner && u.type < 18) ++used;
    for (const BuildingState& b : state.buildings)
        if (b.alive && b.owner == owner) {
            if (b.produceType >= 0 && b.produceType < 18) ++used;
            for (int t : b.queue)
                if (t < 18) ++used;
        }
    return used;
}

// Запускает производство (списывает деньги и лес). Возвращает false, если
// не хватает ресурсов.
std::vector<std::pair<int, int>> hireCosts(const Content& content,
                                           const UnitStats& st) {
    std::vector<std::pair<int, int>> costs;
    if (content.resources.moneyIndex >= 0 && st.hireCost > 0)
        costs.emplace_back(content.resources.moneyIndex, st.hireCost);
    if (content.resources.woodIndex >= 0 && st.hireWood > 0)
        costs.emplace_back(content.resources.woodIndex, st.hireWood);
    return costs;
}

bool startProduction(SimState& state, const Content& content, BuildingState& b,
                     int unitType, std::string* reason) {
    const UnitStats* st = content.rules.unit(unitType);
    if (!st) {
        if (reason) *reason = "неизвестный юнит";
        return false;
    }
    const int side = b.owner & 1;
    // ИИ берёт техпрофиль из k*-блока (sides[1]) — см. limitsIndexForSide.
    if (!isUnitAllowedByFortCap(
            content.limits, limitsIndexForSide(side, state.playerSide),
            unitType)) {
        if (reason) *reason = "недоступно в этой миссии (уровень крепости)";
        return false;
    }
    const std::string missingReq =
        missingUnitRequirement(state, content, side, unitType);
    if (!missingReq.empty()) {
        if (reason) *reason = missingReq;
        return false;
    }
    const std::vector<std::pair<int, int>> costs = hireCosts(content, *st);
    if (!costs.empty()) {
        int missing = -1;
        if (state.pools[std::size_t(side)].spend(side, costs, &missing) !=
            SpendResult::Ok) {
            if (reason)
                *reason = (missing == content.resources.woodIndex)
                              ? "не хватает леса"
                              : "не хватает денег";
            return false;
        }
    }
    b.produceType = unitType;
    b.produceTicksLeft = st->hireTicks > 0 ? st->hireTicks : 100;
    return true;
}

}  // namespace

bool startAiProduction(SimState& state, const Content& content,
                       BuildingState& b, int unitType, std::string* reason) {
    return startProduction(state, content, b, unitType, reason);
}

bool hasReadyBuildingKey(const SimState& state, const Content& content,
                         int side, const std::string& key) {
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        const BuildingInfo* bi = content.rules.building(b.type);
        if (bi && bi->key == key) return true;
    }
    return false;
}

std::string missingUnitRequirement(const SimState& state,
                                   const Content& content, int side,
                                   int unitType) {
    const UnitStats* st = content.rules.unit(unitType);
    if (!st) return {};
    for (const std::string& key : st->requiredBuildings) {
        if (hasReadyBuildingKey(state, content, side, key)) continue;
        const char* needName = key.c_str();
        for (const BuildingInfo& bi : content.rules.buildings) {
            if (bi.key == key) {
                needName = bi.name.c_str();
                break;
            }
        }
        return std::string("нужно: ") + needName;
    }
    return {};
}

// Сколько уровней изучено. Описание — в sim.h.
int researchLevel(const SimState& state, int side, int branch) {
    if (side < 0 || side > 1) return 0;
    const SideResearch& r = state.research[std::size_t(side)];
    switch (branch) {
        case 0: return r.archer;
        case 1: return r.blade;
        case 2: return r.shield;
        case 3: return r.horse;
        case 4: return r.cleric;
        case 5: return r.wizard;
        case 6: return r.development;
        default: return 0;
    }
}

// Запуск исследования. Описание — в sim.h.
bool requestResearch(SimState& state, const Content& content, int side,
                     int branch, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (side < 0 || side > 1) return fail("неверная сторона");
    if (branch < 0 || branch > 6) return fail("неверная ветка");
    if (state.researchTicks.size() < 14) state.researchTicks.assign(14, 0);
    if (state.researchTicks[std::size_t(side * 7 + branch)] > 0)
        return fail("уже изучается");

    // techLevelFor принимает ЦЕЛЕВОЙ уровень (1..N): следующий после текущего.
    const int level = researchLevel(state, side, branch);
    const int cap =
        researchCap(content.tech, content.limits, side, kBranchIds[branch]);
    if (cap <= 0) return fail("ветка недоступна в этой миссии");
    if (level >= cap) return fail("ветка изучена полностью");
    const TechStep step =
        techLevelFor(content.tech, kBranchIds[branch], level + 1);
    if (step.level != level + 1 || step.time <= 0)
        return fail("ветка изучена полностью");

    const int moneyIdx = content.resources.moneyIndex;
    if (moneyIdx >= 0 && step.cost > 0) {
        const std::pair<int, int> costs[1] = {{moneyIdx, step.cost}};
        int missing = -1;
        if (state.pools[std::size_t(side)].spend(side, costs, &missing) !=
            SpendResult::Ok)
            return fail("не хватает денег");
    }

    state.researchTicks[std::size_t(side * 7 + branch)] = step.time;
    return true;
}

// Отменяет текущее исследование и возвращает его стоимость в золоте.
bool cancelResearch(SimState& state, const Content& content, int side,
                    int branch) {
    if (side < 0 || side > 1 || branch < 0 || branch > 6) return false;
    const std::size_t idx = std::size_t(side * 7 + branch);
    if (idx >= state.researchTicks.size() || state.researchTicks[idx] <= 0)
        return false;

    const int level = researchLevel(state, side, branch);
    const TechStep step =
        techLevelFor(content.tech, kBranchIds[branch], level + 1);
    const int moneyIdx = content.resources.moneyIndex;
    if (moneyIdx >= 0 && step.cost > 0 &&
        std::size_t(side) < state.pools.size()) {
        state.pools[std::size_t(side)].add(side, moneyIdx, step.cost);
    }
    state.researchTicks[idx] = 0;
    state.events.push_back(std::string("исследование отменено: ") +
                           kBranchIds[branch]);
    return true;
}

// Один шаг исследований: таймеры и рост уровней.
void updateResearch(SimState& state) {
    if (state.researchTicks.size() < 14) state.researchTicks.assign(14, 0);
    for (int side = 0; side < 2; ++side)
        for (int b = 0; b < 7; ++b) {
            int& left = state.researchTicks[std::size_t(side * 7 + b)];
            if (left <= 0) continue;
            --left;
            if (left > 0) continue;
            addResearchLevel(state, side, b);
            if (side == state.playerSide) {
                state.led[4] = 100;
                for (const BuildingState& bld : state.buildings)
                    if (bld.alive && bld.owner == side && bld.type >= 0) {
                        state.ledX[4] = bld.cx;
                        state.ledY[4] = bld.cy;
                        break;
                    }
            }
            state.events.push_back(std::string("исследование готово: ") +
                                   kBranchIds[b]);
        }
}

bool canQueueProduce(const SimState& state, const Content& content,
                     int buildingId, int unitType, std::string* reason,
                     bool checkFood) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };

    const BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive) return fail("здание не найдено");
    if (b->buildProgress > 0) return fail("здание ещё строится");

    const UnitStats* st = content.rules.unit(unitType);
    if (!st) return fail("неизвестный юнит");
    if (!content.catalog.byId(unitType)) return fail("нет спрайта юнита");

    // hTOWER/kTOWER: крепость на раннем уровне не готовит продвинутых юнитов.
    // Для ИИ лимит берётся из k*-блока (sides[1]).
    if (!isUnitAllowedByFortCap(
            content.limits,
            limitsIndexForSide(b->owner & 1, state.playerSide), unitType))
        return fail("недоступно в этой миссии (уровень крепости)");

    if (const BuildingInfo* bi = content.rules.building(b->type);
        bi && !bi->produces.empty()) {
        bool allowed = false;
        for (int t : bi->produces)
            if (t == unitType) allowed = true;
        if (!allowed) return fail("этот юнит здесь не готовят");
    }

    // Технологические требования из units.json проверяются и в симуляции,
    // а не только фильтрацией кнопок в HUD.
    const std::string missingReq =
        missingUnitRequirement(state, content, b->owner & 1, unitType);
    if (!missingReq.empty()) {
        if (reason) *reason = missingReq;
        return false;
    }

    // Глубина очереди на одно здание — до 99 (включая текущего).
    const int queued = (b->produceType >= 0 ? 1 : 0) + int(b->queue.size());
    if (queued >= 99) return fail("очередь заполнена (99)");

    // Свободные слоты юнитов стороны (учитываем все активные очереди стороны).
    int totalQueuedSide = 0;
    for (const BuildingState& sb : state.buildings) {
        if (!sb.alive || sb.owner != b->owner) continue;
        if (sb.produceType >= 0) ++totalQueuedSide;
        totalQueuedSide += int(sb.queue.size());
    }
    if (unitCount(state, b->owner) + totalQueuedSide >= unitCapacity(b->owner))
        return fail("нет свободных слотов юнитов");

    // Еда: типы < 18 (крестьяне, воины, маги) ограничены избами.
    if (checkFood && unitType < 18) {
        const int limit = foodLimit(state, content, b->owner);
        int wouldUse = foodUsed(state, b->owner);
        if (unitType < 18) ++wouldUse;
        if (wouldUse > limit) return fail("не хватает еды (стройте избы)");
    }

    // Ресурсы: текущий заказ уже оплачен при старте, а за все ожидающие
    // в b->queue списание произойдёт при их запуске — поэтому проверяем,
    // хватает ли ресурсов на (ожидающие в очереди + 1 новый заказ).
    {
        const int side = b->owner & 1;
        const int pendingCount = int(b->queue.size()) + 1;
        std::vector<std::pair<int, int>> costs = hireCosts(content, *st);
        for (auto& c : costs) c.second *= pendingCount;
        int missing = -1;
        if (!costs.empty() &&
            state.pools[std::size_t(side)].canAfford(side, costs, &missing) !=
                SpendResult::Ok) {
            return fail(missing == content.resources.woodIndex ? "не хватает леса"
                                                               : "не хватает денег");
        }
    }
    return true;
}

// Приказ производить юнита. Описание — в sim.h.
bool orderProduce(SimState& state, const Content& content, int buildingId,
                  int unitType, std::string* reason, bool checkFood) {
    if (!canQueueProduce(state, content, buildingId, unitType, reason,
                         checkFood))
        return false;

    BuildingState* b = state.findBuilding(buildingId);
    if (!b) return false;

    if (b->produceType < 0 && b->queue.empty())
        return startProduction(state, content, *b, unitType, reason);
    b->queue.push_back(unitType);
    return true;
}

// Отмена последнего заказа найма.
bool cancelProduceOrder(SimState& state, const Content& content, int buildingId,
                        std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive) return fail("здание не найдено");
    if (!b->queue.empty()) {
        b->queue.pop_back();
        return true;
    }
    if (b->produceType < 0) return fail("очередь пуста");

    // Осознанное отступление от оригинала (prcBLT код 2): отмена текущего
    // производства возвращает полную стоимость заказа — деньги и лес.
    // Ожидающие в queue заказы не оплачены до запуска и возврата не требуют.
    const UnitStats* st = content.rules.unit(b->produceType);
    const int side = b->owner & 1;
    if (st && std::size_t(side) < state.pools.size()) {
        for (const auto& cost : hireCosts(content, *st))
            state.pools[std::size_t(side)].add(side, cost.first, cost.second);
    }
    b->produceType = -1;
    b->produceTicksLeft = 0;
    return true;
}

namespace {

BuildingState* queueTarget(SimState& state, int buildingId,
                           std::string* reason) {
    BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive) {
        if (reason) *reason = "здание не найдено";
        return nullptr;
    }
    return b;
}

bool validateWaitIndex(const BuildingState& b, int index,
                       std::string* reason) {
    if (index < 0 || index >= int(b.queue.size())) {
        if (reason) *reason = "заказ не найден";
        return false;
    }
    return true;
}

}  // namespace

bool moveQueuedProduceToFront(SimState& state, int buildingId, int index,
                              std::string* reason) {
    BuildingState* b = queueTarget(state, buildingId, reason);
    if (!b || !validateWaitIndex(*b, index, reason)) return false;
    if (index > 0) {
        const int order = b->queue[std::size_t(index)];
        b->queue.erase(b->queue.begin() + std::ptrdiff_t(index));
        b->queue.insert(b->queue.begin(), order);
    }
    return true;
}

bool moveQueuedProduceToEnd(SimState& state, int buildingId, int index,
                            std::string* reason) {
    BuildingState* b = queueTarget(state, buildingId, reason);
    if (!b || !validateWaitIndex(*b, index, reason)) return false;
    if (index + 1 < int(b->queue.size())) {
        const int order = b->queue[std::size_t(index)];
        b->queue.erase(b->queue.begin() + std::ptrdiff_t(index));
        b->queue.push_back(order);
    }
    return true;
}

bool removeQueuedProduceAt(SimState& state, int buildingId, int index,
                           std::string* reason) {
    BuildingState* b = queueTarget(state, buildingId, reason);
    if (!b || !validateWaitIndex(*b, index, reason)) return false;
    b->queue.erase(b->queue.begin() + std::ptrdiff_t(index));
    return true;
}

// Один шаг производства: таймер, появление юнита, запуск следующего заказа.
void updateProduce(SimState& state, const Content& content) {
    // Очередь не теряет заказ, если в момент запуска не хватило денег/леса:
    // первый ожидающий остаётся в queue и запускается автоматически, как
    // только ресурсы появились. Постоянные причины (нет здания и т.п.)
    // по-прежнему снимают заказ с сообщением.
    auto resumeFront = [&](BuildingState& b, bool reportBlocked) -> bool {
        if (b.queue.empty()) return false;
        const int next = b.queue.front();
        std::string why;
        if (startProduction(state, content, b, next, &why)) {
            b.queue.erase(b.queue.begin());
            return true;
        }
        if (why == "не хватает денег" || why == "не хватает леса") {
            if (reportBlocked)
                state.events.push_back("очередь ждёт оплаты: " + why);
            return false;
        }
        b.queue.erase(b.queue.begin());
        if (reportBlocked)
            state.events.push_back("очередь остановлена: " + why);
        return false;
    };

    for (BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        if (b.produceType < 0) {
            if (!b.queue.empty() && b.buildProgress <= 0)
                resumeFront(b, false);
            continue;
        }
        if (b.buildProgress > 0) continue;
        if (b.produceTicksLeft > 0) {
            --b.produceTicksLeft;
            continue;
        }

        // Ищем свободную клетку вокруг здания (вне его блока).
        int sx = -1;
        int sy = -1;
        // Кольца от периметра блока: r = 1 — вплотную к footprint
        // (3×3 это прежнее r = 2 от центра, 2×2 — реальный периметр),
        // дальше — на случай занятости соседних клеток.
        const BuildingFootprint fp = buildingFootprintAt(b.cx, b.cy, b.size);
        for (int r = 1; r <= 4 && sx < 0; ++r) {
            for (int y = fp.y0 - r; y <= fp.y1 + r && sx < 0; ++y)
                for (int x = fp.x0 - r; x <= fp.x1 + r && sx < 0; ++x) {
                    if (buildingFootprintDistance(fp, x, y) != r) continue;
                    if (!state.grid.free(x, y)) continue;
                    bool busy = false;
                    for (const UnitState& u : state.units)
                        if (u.alive && u.x / kCellUnits == x && u.y / kCellUnits == y)
                            busy = true;
                    if (busy) continue;
                    sx = x;
                    sy = y;
                }
        }
        if (sx < 0) continue;   // места нет — ждём

        UnitState u;
        u.id = state.nextUnitId++;
        u.type = b.produceType;
        u.owner = b.owner;
        u.x = sx * kCellUnits + kCellUnits / 2;
        u.y = sy * kCellUnits + kCellUnits / 2;
        u.direction = 0;
        const UnitStats* st = content.rules.unit(u.type);
        u.hp = st && st->health > 0 ? st->health : 50;
        u.action = UnitAction::Idle;
        u.inside = false;
        if (u.owner != state.playerSide) {
            u.homeX = sx;
            u.homeY = sy;
            const UnitSprite* sp = content.catalog.byId(u.type);
            const std::string role = sp ? sp->role : std::string();
            if (role == "worker")
                u.aiRole = AiRole::Lumberjack;
            else if (isSiegeUnit(content, u.type))
                // P1.6: осадные не ждут сбора — сразу в атаку.
                u.aiRole = AiRole::Attacker;
            else
                u.aiRole = AiRole::WaveRecruit;
        }
        state.units.push_back(u);
        const bool aiSiege =
            u.owner != state.playerSide && isSiegeUnit(content, u.type);
        if (!aiSiege && b.rallyX >= 0 && b.rallyY >= 0 &&
            orderMove(state, u.id, b.rallyX, b.rallyY)) {
            if (UnitState* nu = state.findUnit(u.id)) {
                nu->waypoints.clear();
                for (const auto& wp : b.rallyWaypoints)
                    nu->waypoints.emplace_back(wp.first, wp.second);
            }
        }
        state.events.push_back("готов юнит " + std::to_string(u.id));
        if (u.owner == state.playerSide) {
            state.led[4] = 100;
            state.ledX[4] = sx;
            state.ledY[4] = sy;
        }

        b.produceType = -1;
        b.produceTicksLeft = 0;
        // Следующий заказ из очереди запускается сразу, а при нехватке
        // ресурсов остаётся первым в очереди и ждёт автоматического запуска.
        if (!b.queue.empty()) resumeFront(b, true);
    }
}

}  // namespace br
