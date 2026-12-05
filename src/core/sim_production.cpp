// core/sim_production — стройка, найм и исследования: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/rules.h, core/tech.h,
//   core/resources.h.
// ============================================================================
// ПАМЯТКА ДЛЯ РАЗРАБОТКИ (ОТСТУПЛЕНИЯ ОТ ОРИГИНАЛА И ПРЕДПОСЫЛКИ)
// ============================================================================
// 1. Цены и требования юнитов/зданий загружаются из assets/data/units.json
//    и buildings.json. В оригинале цены найма были зашиты в кнопки меню.
// 2. Очередь найма до 99 юнитов; ресурсы бронируются проверкой canAfford,
//    а не списываются заранее за всю очередь.
// 3. Недоступные слоты найма/подменю сохраняют позицию в сетке 2x3, чтобы
//    кнопка «Щит» оставалась в 6-м слоте.
// 4. Ветка development добавлена в Главный дом; её стартовый уровень
//    синхронизируется с maxB2 в initSim.
// 5. При проверке стройки размер площадки берётся из BuildingInfo::size,
//    а не из кода кнопки (исправление mayBLT).
// 6. Следующая сессия: проверить kmaxB1/kmaxB2 в level_json.cpp и экономику
//    миссий при ценах 400..900 и избе 300/250.
// ============================================================================

#include "core/sim_internal.h"

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace br {

namespace {

// Сколько клеток занимает здание и где его центр.
//
// Вход: size — 3 или 2. Выход: сдвиги от центра к клеткам блока.
int buildingCells(int size, int dxdy[9][2]) {
    if (size >= 3) {
        int n = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                dxdy[n][0] = dx;
                dxdy[n][1] = dy;
                ++n;
            }
        return n;
    }
    dxdy[0][0] = -1; dxdy[0][1] = -1;
    dxdy[1][0] = 0;  dxdy[1][1] = -1;
    dxdy[2][0] = -1; dxdy[2][1] = 0;
    dxdy[3][0] = 0;  dxdy[3][1] = 0;
    return 4;
}

// Идентификаторы ветвей в порядке tech.json.
const char* const kBranchIds[7] = {"archer", "blade", "shield", "horse",
                                   "cleric_spells", "wizard_spells",
                                   "development"};

// Допустимый грунт под застройку (Глава 04 §5: MAP ∈ 1..6 или 17..25).
bool isBuildableGround(int tile) {
    const int t = tile & 0x7F;
    return (t >= 1 && t <= 6) || (t >= 17 && t <= 25);
}

// Дорога стороны в кольце периметра вокруг площадки.
bool hasPerimeterRoad(const MapData& map, int cx, int cy, int size, int side) {
    const int roadTile = (side == 1) ? 8 : 7;
    const int x0 = (size >= 3) ? (cx - 2) : (cx - 2);
    const int y0 = (size >= 3) ? (cy - 2) : (cy - 2);
    const int x1 = (size >= 3) ? (cx + 2) : (cx + 1);
    const int y1 = (size >= 3) ? (cy + 2) : (cy + 1);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;
            const bool inside =
                (size >= 3)
                    ? (x >= cx - 1 && x <= cx + 1 && y >= cy - 1 && y <= cy + 1)
                    : (x >= cx - 1 && x <= cx && y >= cy - 1 && y <= cy);
            if (inside) continue;
            if ((map.tile(std::uint16_t(x), std::uint16_t(y)) & 0x7F) ==
                roadTile)
                return true;
        }
    }
    return false;
}

// Лимиты построек стороны (Глава 04 §5: ≤ 32 зданий, ≤ 9 изб).
bool checkBuildingLimits(const SimState& state, const Content& content,
                         const BuildingInfo& info, int side,
                         std::string* reason) {
    int total = 0;
    int houses = 0;
    const bool isHouse = (info.key == "hut" || info.key == "shack");
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        ++total;
        const BuildingInfo* bi = content.rules.building(b.type);
        if (bi && (bi->key == "hut" || bi->key == "shack")) ++houses;
    }
    if (total >= 32) {
        if (reason) *reason = "достигнут предел зданий (32)";
        return false;
    }
    if (isHouse && houses >= 9) {
        if (reason) *reason = "достигнут предел изб (9)";
        return false;
    }
    return true;
}

// Рядом должна быть своя дорога или своё здание (для постройки дороги).
bool nearOwnRoadOrBuilding(const SimState& state, const Content& content,
                           int side, int cx, int cy) {
    const int roadTile = (side == 1) ? 8 : 7;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int x = cx + dx;
            const int y = cy + dy;
            if (x < 0 || y < 0 || x >= content.map.width ||
                y >= content.map.height)
                continue;
            if ((content.map.tile(std::uint16_t(x), std::uint16_t(y)) &
                 0x7F) == roadTile)
                return true;
        }
    }
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        const int half = b.size >= 3 ? 1 : 1;
        if (cx >= b.cx - half - 1 && cx <= b.cx + half + 1 &&
            cy >= b.cy - half - 1 && cy <= b.cy + half + 1)
            return true;
    }
    return false;
}

// Сбрасывает накопленные попадания при перестройке клетки.
void clearWallHitsAt(SimState& state, int width, int cx, int cy) {
    const int packed = cy * width + cx;
    for (std::size_t i = 0; i < state.wallHits.size(); ++i) {
        if (state.wallHits[i].first == packed) {
            state.wallHits.erase(state.wallHits.begin() +
                                 std::ptrdiff_t(i));
            return;
        }
    }
}

// Клетка в пределах |dx| < 5 и |dy| < 5 от живого здания стороны.
bool withinWallRangeOfBuilding(const SimState& state, int side, int cx,
                               int cy) {
    constexpr int kMaxWallDist = 4;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        const int x0 = b.cx - 1;
        const int y0 = b.cy - 1;
        const int x1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
        const int y1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
        const int dx = (cx < x0) ? (x0 - cx) : (cx > x1 ? (cx - x1) : 0);
        const int dy = (cy < y0) ? (y0 - cy) : (cy > y1 ? (cy - y1) : 0);
        if (dx <= kMaxWallDist && dy <= kMaxWallDist) return true;
    }
    return false;
}

// Сохраняет груз рабочего на время постройки/достройки здания.
void stashWorkerCargo(UnitState& u, const Content& content) {
    const bool carrying = (u.carryKind >= 0 && u.carryAmount > 0) ||
                          u.type == 1 || u.type == 2 ||
                          u.type == 10 || u.type == 11;
    if (carrying) {
        const bool isGold = (u.carryKind == content.resources.moneyIndex &&
                             content.resources.moneyIndex >= 0) ||
                            u.type == 2 || u.type == 11;
        u.stashedCarryType = u.type;
        u.stashedCarryKind =
            (u.carryKind >= 0)
                ? u.carryKind
                : (isGold ? content.resources.moneyIndex
                          : content.resources.woodIndex);
        u.stashedCarryAmount = u.carryAmount > 0 ? u.carryAmount : 100;
        u.stashedHarvestX = u.harvestX;
        u.stashedHarvestY = u.harvestY;
        u.stashedHarvestOriginX =
            (u.harvestOriginX >= 0) ? u.harvestOriginX : u.harvestX;
        u.stashedHarvestOriginY =
            (u.harvestOriginY >= 0) ? u.harvestOriginY : u.harvestY;
        u.stashedHarvestMine = u.harvestMine || isGold;
    } else {
        u.stashedCarryType = -1;
        u.stashedCarryKind = -1;
        u.stashedCarryAmount = 0;
        u.stashedHarvestX = -1;
        u.stashedHarvestY = -1;
        u.stashedHarvestOriginX = -1;
        u.stashedHarvestOriginY = -1;
        u.stashedHarvestMine = false;
    }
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

// hTOWER/kTOWER: сколько слотов вооружения доступно в крепости.
bool isUnitAllowedByFortCap(const Content& content, int side, int unitType) {
    if (!content.limits.valid || (side != 0 && side != 1)) return true;
    const int towerCap = content.limits.sides[side].tower;
    if (towerCap <= 0) return true;
    int rank = 0;
    if (unitType == 4 || unitType == 13) rank = 1;
    else if (unitType == 3 || unitType == 12) rank = 2;
    else if (unitType == 8 || unitType == 17) rank = 3;
    else if (unitType == 7 || unitType == 16) rank = 4;
    return rank == 0 || rank <= towerCap;
}

// hmaxB1/hmaxB2 и уровень ветки development для продвинутых зданий.
bool isBuildingAllowedForSide(const SimState& state, const Content& content,
                              const BuildingInfo& info, int side,
                              std::string* reason) {
    if (side != 0 && side != 1) return true;
    int b1Rank = 0;
    if (info.key == "hut" || info.key == "shack") b1Rank = 1;
    else if (info.key == "sawmill" || info.key == "sawmill_kungi") b1Rank = 2;

    int b2Rank = 0;
    if (info.key == "church" || info.key == "shrine") b2Rank = 1;
    else if (info.key == "smith" || info.key == "smith_kungi") b2Rank = 2;
    else if (info.key == "stable" || info.key == "pen") b2Rank = 3;
    else if (info.key == "tower" || info.key == "tower_kungi") b2Rank = 4;

    if (content.limits.valid) {
        const SideLimits& lim = content.limits.sides[side];
        if ((b1Rank > 0 && lim.maxB1 < b1Rank) ||
            (b2Rank > 0 && lim.maxB2 < b2Rank)) {
            if (reason) *reason = "постройка недоступна в этой миссии";
            return false;
        }
    }
    if (b2Rank > 0) {
        const int dev = researchIndex(content.tech, "development");
        if (dev >= 0) {
            const int needLevel = (b2Rank >= 4) ? 3 : (b2Rank >= 3 ? 2 : 1);
            if (researchLevel(state, side, dev) < needLevel) {
                if (reason) *reason = "не изучено";
                return false;
            }
        }
    }
    return true;
}

}  // namespace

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
    const TechStep step = techLevelFor(content.tech, kBranchIds[branch], level + 1);
    if (step.level <= level || step.time <= 0)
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

// Набор затрат на найм: деньги и лес (лучники/катапульты).
std::vector<std::pair<int, int>> hireCosts(const Content& content,
                                           const UnitStats& st) {
    std::vector<std::pair<int, int>> costs;
    if (content.resources.moneyIndex >= 0 && st.hireCost > 0)
        costs.emplace_back(content.resources.moneyIndex, st.hireCost);
    if (content.resources.woodIndex >= 0 && st.hireWood > 0)
        costs.emplace_back(content.resources.woodIndex, st.hireWood);
    return costs;
}

// Запускает производство (списывает деньги и лес). Возвращает false, если
// не хватает ресурсов.
bool startProduction(SimState& state, const Content& content, BuildingState& b,
                     int unitType, std::string* reason) {
    const UnitStats* st = content.rules.unit(unitType);
    if (!st) {
        if (reason) *reason = "неизвестный юнит";
        return false;
    }
    const int side = b.owner & 1;
    if (!isUnitAllowedByFortCap(content, side, unitType)) {
        if (reason) *reason = "недоступно в этой миссии (уровень крепости)";
        return false;
    }
    for (const std::string& req : st->requiredBuildings) {
        if (!hasReadyBuildingKey(state, content, side, req)) {
            if (reason) *reason = "требуется здание: " + req;
            return false;
        }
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
    if (!isUnitAllowedByFortCap(content, b->owner & 1, unitType))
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
    for (const std::string& req : st->requiredBuildings) {
        if (!hasReadyBuildingKey(state, content, b->owner & 1, req)) {
            const std::string why = "требуется здание: " + req;
            if (reason) *reason = why;
            return false;
        }
    }

    // Во время активного заказа в очередь добавляется только текущий тип юнита.
    if (b->produceType >= 0 && b->produceType != unitType)
        return fail("здание уже готовит другого юнита");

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

    if (b->produceType < 0)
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

    // prcBLT код 2: отмена текущего производства не возвращает деньги/лес.
    b->produceType = -1;
    b->produceTicksLeft = 0;
    return true;
}

// Отменяет строящееся здание, освобождает строителей и возвращает ресурсы:
// 100% на стадии досок, 80% на стадии каркаса.
bool cancelBuildingConstruction(SimState& state, const Content& content,
                                int buildingId) {
    BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive || b->buildProgress <= 0) return false;

    const BuildingInfo* info = content.rules.building(b->type);
    if (!info) return false;

    const int total =
        (info->buildTicks > 0 ? info->buildTicks : 100) * kBuildTimeScale;
    const bool stageBoards = (b->buildProgress * 2 > total);
    const int refundPercent = stageBoards ? 100 : 80;

    const int side = b->owner & 1;
    if (side >= 0 && std::size_t(side) < state.pools.size()) {
        if (content.resources.moneyIndex >= 0 && info->costMoney > 0)
            state.pools[std::size_t(side)].add(
                side, content.resources.moneyIndex,
                (info->costMoney * refundPercent) / 100);
        if (content.resources.woodIndex >= 0 && info->costWood > 0)
            state.pools[std::size_t(side)].add(
                side, content.resources.woodIndex,
                (info->costWood * refundPercent) / 100);
    }

    // Снимаем приказ стройки со всех рабочих и возвращаем отложенный груз.
    for (UnitState& u : state.units) {
        if (!u.alive || u.buildId != buildingId) continue;
        u.attackPhase = 0;
        u.buildType = -1;
        u.buildId = -1;
        u.buildTicksLeft = 0;
        u.targetX = -1;
        u.targetY = -1;
        u.path.clear();
        u.pathIndex = 0;
        if (u.stashedCarryType >= 0) {
            if (u.baseType < 0)
                u.baseType = (u.stashedCarryType >= 9 &&
                              u.stashedCarryType <= 11) ? 9 : 0;
            u.type = u.stashedCarryType;
            u.carryKind = u.stashedCarryKind;
            u.carryAmount = u.stashedCarryAmount;
            u.harvestMine = u.stashedHarvestMine;
            u.harvestX = u.stashedHarvestX;
            u.harvestY = u.stashedHarvestY;
            u.harvestOriginX = u.stashedHarvestOriginX;
            u.harvestOriginY = u.stashedHarvestOriginY;
            u.harvestPhase = 2;
            u.harvestTimer = 0;
            u.stashedCarryType = -1;
            u.stashedCarryKind = -1;
            u.stashedCarryAmount = 0;
            u.stashedHarvestX = -1;
            u.stashedHarvestY = -1;
            u.stashedHarvestOriginX = -1;
            u.stashedHarvestOriginY = -1;
            u.stashedHarvestMine = false;
        }
        u.action = UnitAction::Idle;
    }

    b->alive = false;
    b->canceled = true;
    b->hp = 0;
    b->buildProgress = 0;
    state.razedBuildings.push_back(*b);
    state.events.push_back("стройка отменена (возврат " +
                           std::to_string(refundPercent) + "%)");
    return true;
}

// Один шаг производства: таймер, появление юнита, запуск следующего заказа.
void updateProduce(SimState& state, const Content& content) {
    for (BuildingState& b : state.buildings) {
        if (!b.alive || b.produceType < 0) continue;
        if (b.buildProgress > 0) continue;
        if (b.produceTicksLeft > 0) {
            --b.produceTicksLeft;
            continue;
        }

        // Ищем свободную клетку вокруг здания (вне его блока).
        int sx = -1;
        int sy = -1;
        const int need = b.size / 2 + 1;
        for (int r = need; r <= need + 3 && sx < 0; ++r) {
            for (int dy = -r; dy <= r && sx < 0; ++dy)
                for (int dx = -r; dx <= r && sx < 0; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int x = b.cx + dx;
                    const int y = b.cy + dy;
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
            u.aiRole = (role == "worker") ? AiRole::Lumberjack
                                          : AiRole::WaveRecruit;
        }
        state.units.push_back(u);
        state.events.push_back("готов юнит " + std::to_string(u.id));
        if (u.owner == state.playerSide) {
            state.led[4] = 100;
            state.ledX[4] = sx;
            state.ledY[4] = sy;
        }

        b.produceType = -1;
        b.produceTicksLeft = 0;
        // Следующий заказ из очереди запускается сразу.
        if (!b.queue.empty()) {
            const int next = b.queue.front();
            b.queue.erase(b.queue.begin());
            std::string why;
            if (!startProduction(state, content, b, next, &why))
                state.events.push_back("очередь остановлена: " + why);
        }
    }
}

// Проверка площадки. Описание — в sim.h.
bool canPlaceBuilding(const SimState& state, const Content& content,
                      int buildType, int cx, int cy, int side) {
    const BuildingInfo* info = content.rules.building(buildType);
    if (!info || info->tile <= 0) return false;

    int cells[9][2];
    const int n = buildingCells(info->size, cells);
    for (int i = 0; i < n; ++i) {
        const int x = cx + cells[i][0];
        const int y = cy + cells[i][1];
        if (x < 0 || y < 0 || x >= state.grid.width || y >= state.grid.height)
            return false;
        if (!state.grid.free(x, y)) return false;
        if (!isBuildableGround(
                content.map.tile(std::uint16_t(x), std::uint16_t(y))))
            return false;
        for (const UnitState& u : state.units)
            if (u.alive && u.x / kCellUnits == x && u.y / kCellUnits == y)
                return false;
    }

    if (side >= 0) {
        if (!isBuildingAllowedForSide(state, content, *info, side, nullptr))
            return false;
        if (!hasPerimeterRoad(content.map, cx, cy, info->size, side))
            return false;
        if (!checkBuildingLimits(state, content, *info, side, nullptr))
            return false;
    }
    return true;
}

// Приказ строить. Описание — в sim.h.
bool orderBuild(SimState& state, const Content& content, int unitId,
                int buildType, int cx, int cy, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };

    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;

    const UnitSprite* sp = content.catalog.byId(u->type);
    if (!sp || sp->role != "worker") return false;

    const BuildingInfo* info = content.rules.building(buildType);
    if (!info || info->tile <= 0) return fail("неизвестное здание");

    const int side = u->owner & 1;
    if (!isBuildingAllowedForSide(state, content, *info, side, reason))
        return false;
    if (!checkBuildingLimits(state, content, *info, side, reason))
        return false;

    // Площадка: проходима, свободна от юнитов и на допустимом грунте.
    int cells[9][2];
    const int n = buildingCells(info->size, cells);
    for (int i = 0; i < n; ++i) {
        const int x = cx + cells[i][0];
        const int y = cy + cells[i][1];
        if (x < 0 || y < 0 || x >= state.grid.width ||
            y >= state.grid.height)
            return fail("площадка вне карты");
        if (!state.grid.free(x, y)) return fail("площадка занята");
        if (!isBuildableGround(
                content.map.tile(std::uint16_t(x), std::uint16_t(y))))
            return fail("неподходящий грунт");
        for (const UnitState& other : state.units)
            if (other.alive && other.x / kCellUnits == x &&
                other.y / kCellUnits == y)
                return fail("площадка занята юнитом");
    }

    if (!hasPerimeterRoad(content.map, cx, cy, info->size, side))
        return fail("нужна дорога рядом с площадкой");

    // Стоимость: деньги и лес из buildings.json. Нулевая позиция не вредит:
    // canAfford пропускает пары с количеством 0.
    const std::pair<int, int> costs[2] = {
        {content.resources.moneyIndex, info->costMoney},
        {content.resources.woodIndex, info->costWood}};
    {
        int missing = -1;
        if (state.pools[std::size_t(side)].spend(side, costs, &missing) !=
            SpendResult::Ok)
            return fail(missing == 1 ? "не хватает леса" : "не хватает денег");
    }

    u->buildType = buildType;
    // Базовый множитель времени стройки (согласован с починкой 5 HP/сек).
    const int totalBuildTicks =
        (info->buildTicks > 0 ? info->buildTicks : 100) * kBuildTimeScale;
    u->buildTicksLeft = totalBuildTicks;
    u->repairBuildingId = -1;
    u->targetId = -1;

    // Если рабочий уже нёс груз (лес или золото) — запоминаем его до вызова
    // moveOrderInternal (который вызовет cancelHarvest), чтобы рабочий дошёл
    // с грузом до площадки, положил его на время стройки, а затем сдал.
    stashWorkerCargo(*u, content);
    u->harvestX = -1;
    u->retaliateId = -1;
    u->action = UnitAction::Build;
    moveOrderInternal(state, unitId, cx, cy, false);
    // moveOrderInternal сбрасывает действие — возвращаем стройку.
    if (UnitState* x = state.findUnit(unitId)) {
        x->action = UnitAction::Build;
        x->buildType = buildType;
        x->buildTicksLeft = totalBuildTicks;
        if (x->stashedCarryType >= 0) {
            if (x->baseType < 0) x->baseType = x->type;
            x->type = x->stashedCarryType;
        }
    }
    return true;
}

// Можно ли построить частокол. Описание — в sim.h.
bool canPlaceWall(const SimState& state, const Content& content, int side,
                  int cx, int cy) {
    if (side < 0 || side > 1) return false;
    if (content.limits.valid && content.limits.sides[side].wall == 0)
        return false;
    if (cx < 0 || cy < 0 || cx >= state.grid.width || cy >= state.grid.height)
        return false;
    if (!state.grid.free(cx, cy)) return false;
    if (!isBuildableGround(
            content.map.tile(std::uint16_t(cx), std::uint16_t(cy))))
        return false;
    for (const UnitState& u : state.units)
        if (u.alive && u.x / kCellUnits == cx && u.y / kCellUnits == cy)
            return false;
    return withinWallRangeOfBuilding(state, side, cx, cy);
}

// Постройка частокола. Описание — в sim.h.
bool orderBuildWall(SimState& state, const Content& content, int side,
                    int cx, int cy, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (side < 0 || side > 1) return fail("неверная сторона");
    if (content.limits.valid && content.limits.sides[side].wall == 0)
        return fail("частокол недоступен в этой миссии");
    if (!canPlaceWall(state, content, side, cx, cy))
        return fail("нельзя построить частокол здесь");

    constexpr int kWallMoney = 100;
    constexpr int kWallWood = 75;
    const std::pair<int, int> costs[2] = {
        {content.resources.moneyIndex, kWallMoney},
        {content.resources.woodIndex, kWallWood}};
    int missing = -1;
    if (state.pools[std::size_t(side)].spend(side, costs, &missing) !=
        SpendResult::Ok)
        return fail("не хватает ресурсов");

    const std::size_t idx =
        std::size_t(cy) * std::size_t(state.grid.width) + std::size_t(cx);
    if (idx < state.grid.blocked.size()) state.grid.blocked[idx] = 1;
    clearWallHitsAt(state, int(content.map.width), cx, cy);
    state.builtTiles.push_back(BuiltTile{cx, cy, 66, true});
    state.events.push_back("построен частокол");
    return true;
}

// Можно ли построить дорогу. Описание — в sim.h.
bool canPlacePath(const SimState& state, const Content& content, int side,
                  int cx, int cy) {
    if (side < 0 || side > 1) return false;
    if (cx < 0 || cy < 0 || cx >= state.grid.width || cy >= state.grid.height)
        return false;
    if (!state.grid.free(cx, cy)) return false;
    if (!isBuildableGround(
            content.map.tile(std::uint16_t(cx), std::uint16_t(cy))))
        return false;
    for (const UnitState& u : state.units)
        if (u.alive && u.x / kCellUnits == cx && u.y / kCellUnits == cy)
            return false;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        const int x0 = b.cx - 1;
        const int y0 = b.cy - 1;
        const int x1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
        const int y1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
        if (cx >= x0 && cx <= x1 && cy >= y0 && cy <= y1) return false;
    }
    return nearOwnRoadOrBuilding(state, content, side, cx, cy);
}

// Постройка дороги. Описание — в sim.h.
bool orderBuildPath(SimState& state, const Content& content, int side,
                    int cx, int cy, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (side < 0 || side > 1) return fail("неверная сторона");
    if (!canPlacePath(state, content, side, cx, cy))
        return fail("нельзя проложить дорогу здесь");

    constexpr int kRoadCost = 50;
    const int moneyIdx = content.resources.moneyIndex;
    if (moneyIdx >= 0) {
        const std::pair<int, int> costs[1] = {{moneyIdx, kRoadCost}};
        int missing = -1;
        if (state.pools[std::size_t(side)].spend(side, costs, &missing) !=
            SpendResult::Ok)
            return fail("не хватает денег");
    }

    const int roadTile = (side == 1) ? 8 : 7;
    clearWallHitsAt(state, int(content.map.width), cx, cy);
    state.builtTiles.push_back(BuiltTile{cx, cy, roadTile, false});
    state.events.push_back("построена дорога");
    return true;
}

// Один шаг стройки.
//
// Логика:
//   1. Рабочий с действием Build идёт к центру площадки (orderMove подбирает
//      достижимую клетку рядом — центр блока непроходим).
//   2. Подойдя, стоит и считает тики, «замахиваясь молотком».
//   3. По нулю добавляется здание, клетки блока закрываются для пути, а
//      запись уходит в newBuildings: игра запишет тайлы в карту.
//
// Вход: state; content.
void updateBuild(SimState& state, const Content& content) {
    auto abandonBuild = [](UnitState& x) {
        x.attackPhase = 0;
        x.buildType = -1;
        x.buildId = -1;
        x.buildTicksLeft = 0;
        x.targetX = -1;
        x.targetY = -1;
        if (x.stashedCarryType >= 0) {
            if (x.baseType < 0)
                x.baseType = (x.stashedCarryType >= 9 &&
                              x.stashedCarryType <= 11) ? 9 : 0;
            x.type = x.stashedCarryType;
            x.carryKind = x.stashedCarryKind;
            x.carryAmount = x.stashedCarryAmount;
            x.harvestMine = x.stashedHarvestMine;
            x.harvestX = x.stashedHarvestX;
            x.harvestY = x.stashedHarvestY;
            x.harvestOriginX = x.stashedHarvestOriginX;
            x.harvestOriginY = x.stashedHarvestOriginY;
            x.harvestPhase = 2;
            x.harvestTimer = 0;
            x.path.clear();
            x.pathIndex = 0;
            x.stashedCarryType = -1;
            x.stashedCarryKind = -1;
            x.stashedCarryAmount = 0;
            x.stashedHarvestX = -1;
            x.stashedHarvestY = -1;
            x.stashedHarvestOriginX = -1;
            x.stashedHarvestOriginY = -1;
            x.stashedHarvestMine = false;
        }
        x.action = UnitAction::Idle;
    };

    for (UnitState& u : state.units) {
        // Признак стройки — buildType: пока рабочий идёт, действие равно
        // Move, иначе система движения его не поведёт.
        if (!u.alive || u.buildType < 0) continue;

        const BuildingInfo* info = content.rules.building(u.buildType);
        if (!info) {
            u.action = UnitAction::Idle;
            u.buildType = -1;
            continue;
        }

        const int cx = u.targetX;
        const int cy = u.targetY;
        if (cx < 0 || cy < 0 || cx >= state.grid.width ||
            cy >= state.grid.height) {
            abandonBuild(u);
            continue;
        }
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dx = ux > cx ? ux - cx : cx - ux;
        const int dy = uy > cy ? uy - cy : cy - uy;
        const int need = info->size / 2 + 1;
        if (dx > need || dy > need || !alignedToCellCenter(u)) {
            // Ещё идём: приказ отдаём один раз, дальше ведёт движение.
            if (u.action != UnitAction::Move)
                moveOrderInternal(state, u.id, cx, cy, true);
            continue;
        }
        snapToCellCenter(u);
        const int targetPxX = (info->size == 2) ? (cx * kCellUnits) : cellCenter(cx);
        const int targetPxY = (info->size == 2) ? (cy * kCellUnits) : cellCenter(cy);
        u.direction = dirBetween(targetPxX - u.x, targetPxY - u.y);
        // В момент начала стройки снимаем брёвна/мешок, чтобы пошла анимация работы.
        if (u.stashedCarryType >= 0 && u.type == u.stashedCarryType) {
            u.type = (u.baseType >= 0) ? u.baseType
                                       : ((u.type >= 9 && u.type <= 11) ? 9 : 0);
        }
        if (u.action != UnitAction::Build) u.action = UnitAction::Build;

        // Две стадии стройки: 0 — площадка с материалами (79 / 108),
        // 1 — недостроенное здание (80..85 / 94..99 / 109 / 111).
        const int stages = 2;
        const int total =
            (info->buildTicks > 0 ? info->buildTicks : 100) * kBuildTimeScale;

        // Первый тик стройки: здание появляется сразу, но с прогрессом —
        // так видно стадии, и в него нельзя встать.
        if (u.buildId < 0) {
            // Проверяем, не заложил ли уже другой рабочий здание в этой клетке,
            // пока текущий рабочий шёл издалека.
            BuildingState* existing = nullptr;
            for (BuildingState& eb : state.buildings) {
                if (eb.alive && eb.cx == cx && eb.cy == cy) {
                    existing = &eb;
                    break;
                }
            }
            if (existing) {
                if (existing->buildProgress > 0 &&
                    existing->type == u.buildType &&
                    existing->owner == (u.owner & 1)) {
                    u.buildId = existing->id;
                    u.buildTicksLeft = existing->buildProgress;
                } else {
                    // Здание в этой клетке уже достроено (или площадка занята
                    // другим) — дубликат не создаём и возвращаем 100% затрат.
                    const int side = u.owner & 1;
                    if (side >= 0 && std::size_t(side) < state.pools.size()) {
                        if (content.resources.moneyIndex >= 0 &&
                            info->costMoney > 0)
                            state.pools[std::size_t(side)].add(
                                side, content.resources.moneyIndex,
                                info->costMoney);
                        if (content.resources.woodIndex >= 0 &&
                            info->costWood > 0)
                            state.pools[std::size_t(side)].add(
                                side, content.resources.woodIndex,
                                info->costWood);
                    }
                    abandonBuild(u);
                    continue;
                }
            }
        }
        if (u.buildId < 0) {
                BuildingState b;
                b.id = state.nextBuildingId++;
                b.type = u.buildType;
                b.owner = u.owner & 1;
                b.cx = cx;
                b.cy = cy;
                b.size = info->size;
                b.hp = info->health > 0 ? info->health : 100;
                b.buildProgress =
                    u.buildTicksLeft > 0 ? u.buildTicksLeft : total;
                if (info->key == "mine")
                    b.stock = content.resources.mineStockTrips;
                state.buildings.push_back(b);
                u.buildId = b.id;

                int cells[9][2];
                const int n = buildingCells(info->size, cells);
                for (int i = 0; i < n; ++i) {
                    const int x = cx + cells[i][0];
                    const int y = cy + cells[i][1];
                    if (x < 0 || y < 0 || x >= state.grid.width ||
                        y >= state.grid.height)
                        continue;
                    state.grid.blocked[std::size_t(y) *
                                           std::size_t(state.grid.width) +
                                       std::size_t(x)] = 1;
                }

                NewBuilding nb;
                nb.type = b.type;
                nb.owner = b.owner;
                nb.cx = cx;
                nb.cy = cy;
                nb.size = info->size;
                nb.stage = 0;
                state.newBuildings.push_back(nb);
        }

        BuildingState* site = state.findBuilding(u.buildId);
        if (!site) {
            u.action = UnitAction::Idle;
            u.buildType = -1;
            u.buildId = -1;
            continue;
        }

        // Здание достроил другой рабочий. Последний строитель
        // (buildTicksLeft == 0) должен ещё записать финальный тайл.
        if (site->buildProgress <= 0 && u.buildTicksLeft > 0) {
            abandonBuild(u);
            continue;
        }

        if (u.buildTicksLeft > 0) {
            const int before = site->buildProgress;
            --u.buildTicksLeft;
            if (site->buildProgress > 0) --site->buildProgress;
            // Синхронизируем таймер помощника с общим прогрессом здания.
            if (u.buildTicksLeft > site->buildProgress)
                u.buildTicksLeft = site->buildProgress;
            u.attackPhase = ((total - u.buildTicksLeft) % 8) < 3 ? 1 : 0;

            // Смена стадии — сообщаем игре, чтобы она переписала тайл.
            const int stageBefore = (before * stages <= total) ? 1 : 0;
            const int stageNow =
                (site->buildProgress * stages <= total) ? 1 : 0;
            if (site->buildProgress > 0 && stageNow != stageBefore) {
                NewBuilding nb;
                nb.type = site->type;
                nb.owner = site->owner;
                nb.cx = cx;
                nb.cy = cy;
                nb.size = info->size;
                nb.stage = stageNow;
                state.newBuildings.push_back(nb);
            }
            continue;
        }

        // Готово: финальные тайлы и запись для карты.
        u.attackPhase = 0;
        site->buildProgress = 0;

        NewBuilding nb;
        nb.type = site->type;
        nb.owner = site->owner;
        nb.cx = cx;
        nb.cy = cy;
        nb.size = info->size;
        nb.stage = -1;
        state.newBuildings.push_back(nb);
        state.events.push_back("здание построено: " + info->name);
        if (site->owner == state.playerSide) {
            state.led[1] = 100;
            state.ledX[1] = cx;
            state.ledY[1] = cy;
        }

        // Остальные строители этой площадки могли ещё идти к ней.
        // Снимаем их приказ, иначе они создадут вторую стройку на том же месте.
        for (UnitState& other : state.units) {
            if (&other == &u) continue;
            if (other.buildId == site->id ||
                (other.buildId < 0 && other.buildType == site->type &&
                 (other.owner & 1) == (site->owner & 1) &&
                 ((other.targetX == cx && other.targetY == cy) ||
                  (other.targetX < 0 && other.targetY < 0)))) {
                // Второй строитель больше не нужен — возвращаем его оплату.
                const int otherSide = other.owner & 1;
                if (otherSide >= 0 &&
                    std::size_t(otherSide) < state.pools.size()) {
                    if (content.resources.moneyIndex >= 0 &&
                        info->costMoney > 0)
                        state.pools[std::size_t(otherSide)].add(
                            otherSide, content.resources.moneyIndex,
                            info->costMoney);
                    if (content.resources.woodIndex >= 0 &&
                        info->costWood > 0)
                        state.pools[std::size_t(otherSide)].add(
                            otherSide, content.resources.woodIndex,
                            info->costWood);
                }
                abandonBuild(other);
            }
        }

        u.buildType = -1;
        u.buildId = -1;
        u.buildTicksLeft = 0;
        u.targetX = -1;
        u.targetY = -1;

        // Если перед стройкой рабочий нёс груз — поднимает его, относит
        // в ближайшее доступное здание и возвращается к добыче.
        if (u.stashedCarryType >= 0) {
            if (u.baseType < 0)
                u.baseType = (u.stashedCarryType >= 9 && u.stashedCarryType <= 11) ? 9 : 0;
            u.type = u.stashedCarryType;
            u.carryKind = u.stashedCarryKind;
            u.carryAmount = u.stashedCarryAmount;
            u.harvestMine = u.stashedHarvestMine;
            u.harvestX = u.stashedHarvestX;
            u.harvestY = u.stashedHarvestY;
            u.harvestOriginX = u.stashedHarvestOriginX;
            u.harvestOriginY = u.stashedHarvestOriginY;
            u.harvestPhase = 2;   // фаза 2: нести груз к ближайшему зданию
            u.harvestTimer = 0;
            u.path.clear();
            u.pathIndex = 0;
            u.action = UnitAction::Idle;   // updateHarvest сам направит к ближайшему складу

            u.stashedCarryType = -1;
            u.stashedCarryKind = -1;
            u.stashedCarryAmount = 0;
            u.stashedHarvestX = -1;
            u.stashedHarvestY = -1;
            u.stashedHarvestOriginX = -1;
            u.stashedHarvestOriginY = -1;
        } else {
            u.action = UnitAction::Idle;
        }
    }
}

bool orderRepair(SimState& state, const Content& content, int unitId,
                 int buildingId, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return fail("рабочий не найден");

    const UnitSprite* sp = content.catalog.byId(u->type);
    if (!sp || sp->role != "worker") return fail("чинить может только рабочий");

    BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive) return fail("здание не найдено");
    if (b->owner != u->owner) return fail("чужое здание");

    const BuildingInfo* info = content.rules.building(b->type);
    if (!info || info->key == "mine" || info->health <= 0)
        return fail("это здание нельзя чинить");

    // Недостроенное здание: возобновляем стройку без повторного списания
    // ресурсов; груз в руках откладывается на время достройки.
    if (b->buildProgress > 0) {
        stashWorkerCargo(*u, content);
        u->harvestX = -1;
        u->targetId = -1;
        u->targetBuildingId = -1;
        u->repairBuildingId = -1;
        u->retaliateId = -1;
        const int remTicks = b->buildProgress;
        const int bType = b->type;
        const int bId = b->id;
        const int bx = b->cx;
        const int by = b->cy;
        moveOrderInternal(state, unitId, bx, by, false);
        if (UnitState* x = state.findUnit(unitId)) {
            x->action = UnitAction::Build;
            x->buildType = bType;
            x->buildId = bId;
            x->buildTicksLeft = remTicks;
            x->targetX = bx;
            x->targetY = by;
            if (x->stashedCarryType >= 0) {
                if (x->baseType < 0) x->baseType = x->type;
                x->type = x->stashedCarryType;
            }
        }
        return true;
    }

    // Починка готового здания с золотом или деревом в руках запрещена.
    const bool carrying = (u->carryKind >= 0 && u->carryAmount > 0) ||
                          u->type == 1 || u->type == 2 ||
                          u->type == 10 || u->type == 11;
    if (carrying) return fail("сначала сдайте или бросьте груз");

    if (b->hp >= info->health) return fail("здание не повреждено");

    if (u->harvestX >= 0) cancelHarvest(state, unitId);
    u->targetId = -1;
    u->targetBuildingId = -1;
    u->buildType = -1;
    u->buildId = -1;
    u->repairBuildingId = buildingId;
    u->action = UnitAction::Repair;

    moveOrderInternal(state, unitId, b->cx, b->cy, false);
    u->action = UnitAction::Repair;
    u->repairBuildingId = buildingId;
    return true;
}

void updateRepair(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.repairBuildingId < 0) continue;

        BuildingState* target = state.findBuilding(u.repairBuildingId);

        const BuildingInfo* info =
            target ? content.rules.building(target->type) : nullptr;
        if (!target || !target->alive || !info ||
            target->hp >= info->health || target->buildProgress > 0) {
            u.repairBuildingId = -1;
            if (u.action == UnitAction::Repair) u.action = UnitAction::Idle;
            continue;
        }

        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dx = std::abs(ux - target->cx);
        const int dy = std::abs(uy - target->cy);
        const int need = target->size / 2 + 1;
        if (dx > need || dy > need || !alignedToCellCenter(u)) {
            if (u.action != UnitAction::Move) {
                moveOrderInternal(state, u.id, target->cx, target->cy, false);
                u.repairBuildingId = target->id;
            }
            continue;
        }

        snapToCellCenter(u);
        u.action = UnitAction::Repair;
        u.direction = dirBetween(target->cx * kCellUnits - u.x,
                                 target->cy * kCellUnits - u.y);
        u.attackPhase = (state.tick % 8) < 3 ? 1 : 0;

        // Темп починки: +1 HP раз в 10 тиков (5 HP/сек при 50 Гц), чтобы
        // ремонт не восстанавливал 250 HP за пару секунд.
        constexpr int kRepairPeriod = 10;
        if ((state.tick % kRepairPeriod) != 0) continue;

        // Починка: +1 HP за шаг; игрок платит 2 золота и 3 леса,
        // ИИ ремонтирует бесплатно.
        if (u.owner == state.playerSide) {
            const int side = u.owner & 1;
            if (content.resources.moneyIndex < 0 ||
                content.resources.woodIndex < 0) {
                u.repairBuildingId = -1;
                u.action = UnitAction::Idle;
                continue;
            }
            const std::pair<int, int> costs[2] = {
                {content.resources.moneyIndex, 2},
                {content.resources.woodIndex, 3}};
            if (state.pools[std::size_t(side)].spend(side, costs) !=
                SpendResult::Ok) {
                state.events.push_back("не хватает ресурсов для ремонта");
                u.repairBuildingId = -1;
                u.action = UnitAction::Idle;
                continue;
            }
        }

        ++target->hp;
        if (target->hp >= info->health) {
            target->hp = info->health;
            u.attackPhase = 0;
            u.repairBuildingId = -1;
            u.action = UnitAction::Idle;
            state.events.push_back("здание отремонтировано: " + info->name);
        }
    }
}

}  // namespace br
