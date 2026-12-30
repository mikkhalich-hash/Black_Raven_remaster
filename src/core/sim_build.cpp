// core/sim_build — стройка, дороги, частокол и ремонт: реализация.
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

// Допустимый грунт под застройку (Глава 04 §5: MAP ∈ 1..6 или 17..25).
bool isBuildableGround(int tile) {
    const int t = tile;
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
            if ((map.tile(std::uint16_t(x), std::uint16_t(y))) ==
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
            if ((content.map.tile(std::uint16_t(x), std::uint16_t(y))) == roadTile)
                return true;
        }
    }
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        const int x0 = b.cx - 1;
        const int y0 = b.cy - 1;
        const int x1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
        const int y1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
        if (cx >= x0 - 1 && cx <= x1 + 1 && cy >= y0 - 1 && cy <= y1 + 1)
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

void clearBuildHelperFrac(SimState& state, int buildingId) {
    for (std::size_t i = 0; i < state.buildHelperFrac.size(); ++i) {
        if (state.buildHelperFrac[i].first == buildingId) {
            state.buildHelperFrac.erase(
                state.buildHelperFrac.begin() + std::ptrdiff_t(i));
            return;
        }
    }
}

int addBuildHelperFrac(SimState& state, int buildingId, int addMille) {
    for (auto& kv : state.buildHelperFrac) {
        if (kv.first == buildingId) {
            kv.second += addMille;
            const int whole = kv.second / 1000;
            kv.second %= 1000;
            return whole;
        }
    }
    const int whole = addMille / 1000;
    const int rem = addMille % 1000;
    if (rem > 0)
        state.buildHelperFrac.emplace_back(buildingId, rem);
    return whole;
}

// Эффективность помощника стройки в промилле от скорости ремонта.
int helperSpeedMille(int helperRank) {
    if (helperRank <= 1) return 750;
    if (helperRank == 2) return 500;
    if (helperRank == 3) return 250;
    if (helperRank == 4) return 125;
    return 50;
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
    const bool carrying = isCarryingCargo(u);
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

// Возвращает отложенный груз рабочего после завершения или отмены стройки.
void restoreWorkerCargo(UnitState& u) {
    if (u.stashedCarryType < 0) return;
    if (u.baseType < 0)
        u.baseType = (u.stashedCarryType >= 9 && u.stashedCarryType <= 11)
                         ? 9 : 0;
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
    u.path.clear();
    u.pathIndex = 0;

    u.stashedCarryType = -1;
    u.stashedCarryKind = -1;
    u.stashedCarryAmount = 0;
    u.stashedHarvestX = -1;
    u.stashedHarvestY = -1;
    u.stashedHarvestOriginX = -1;
    u.stashedHarvestOriginY = -1;
    u.stashedHarvestMine = false;
}

// hmaxB1/hmaxB2 и уровень ветки development для продвинутых зданий.
bool isBuildingAllowedForSide(const SimState& state, const Content& content,
                              const BuildingInfo& info, int side,
                              std::string* reason) {
    if (side != 0 && side != 1) return true;
    if (!isBuildingAllowedByLevel(content.limits, side, info.key)) {
        if (reason) *reason = "постройка недоступна в этой миссии";
        return false;
    }

    const int needLevel = requiredDevelopmentLevel(info.key);
    if (needLevel > 0) {
        const int dev = researchIndex(content.tech, "development");
        if (dev >= 0 && researchLevel(state, side, dev) < needLevel) {
            if (reason) *reason = "не изучено";
            return false;
        }
    }
    return true;
}

}  // namespace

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
        u.buildSiteX = -1;
        u.buildSiteY = -1;
        u.targetX = -1;
        u.targetY = -1;
        u.path.clear();
        u.pathIndex = 0;
        restoreWorkerCargo(u);
        u.action = UnitAction::Idle;
    }

    b->alive = false;
    b->canceled = true;
    b->hp = 0;
    b->buildProgress = 0;
    clearBuildHelperFrac(state, buildingId);
    state.razedBuildings.push_back(*b);
    state.events.push_back("стройка отменена (возврат " +
                           std::to_string(refundPercent) + "%)");
    return true;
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
        // Прямая проверка пересечения с живыми зданиями: grid.blocked может
        // разойтись с state.buildings, и тогда новый блок затирает центр
        // соседнего здания (оставляя битую кайму 120..127).
        for (const BuildingState& b : state.buildings) {
            if (!b.alive) continue;
            const int bx0 = b.cx - 1;
            const int by0 = b.cy - 1;
            const int bx1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
            const int by1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
            if (x >= bx0 && x <= bx1 && y >= by0 && y <= by1)
                return false;
        }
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
        // См. canPlaceBuilding: не полагаемся только на grid.blocked.
        for (const BuildingState& b : state.buildings) {
            if (!b.alive) continue;
            const int bx0 = b.cx - 1;
            const int by0 = b.cy - 1;
            const int bx1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
            const int by1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
            if (x >= bx0 && x <= bx1 && y >= by0 && y <= by1)
                return fail("площадка занята зданием");
        }
    }

    if (!hasPerimeterRoad(content.map, cx, cy, info->size, side))
        return fail("нужна дорога рядом с площадкой");

    // Клетка подхода к площадке: не центр (он может быть занят/непроходим),
    // а свободная достижимая клетка периметра. Центр площадки хранится
    // отдельно в buildSiteX/Y, чтобы updateBuild не путал его с целью хода.
    auto orderSiteApproach = [&](int uid) -> bool {
        BuildingState site;
        site.alive = true;
        site.cx = cx;
        site.cy = cy;
        site.size = info->size;
        BuildingAccess access;
        if (findBuildingAccess(state, site, uid, BuildingUse::Construction,
                               nullptr, false, 0, -1, -1, access)) {
            const UnitState* unit = state.findUnit(uid);
            const bool sameCell =
                unit && unit->x / kCellUnits == access.x &&
                unit->y / kCellUnits == access.y;
            if (!sameCell)
                return moveOrderInternal(state, uid, access.x, access.y,
                                         false);
        }
        return moveOrderInternal(state, uid, cx, cy, false);
    };

    // Проверяем, не назначен ли уже другой рабочий на эту же площадку
    // (или пересекающуюся с ней), пока фундамент ещё не заложен.
    const int x0 = cx - 1;
    const int y0 = cy - 1;
    const int x1 = (info->size >= 3) ? (cx + 1) : cx;
    const int y1 = (info->size >= 3) ? (cy + 1) : cy;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.id == u->id ||
            (other.owner & 1) != side)
            continue;
        if (other.buildType < 0 || other.buildId >= 0) continue;
        const BuildingInfo* otherInfo =
            content.rules.building(other.buildType);
        if (!otherInfo) continue;
        const int osx = (other.buildSiteX >= 0) ? other.buildSiteX
                                                : other.targetX;
        const int osy = (other.buildSiteY >= 0) ? other.buildSiteY
                                                : other.targetY;
        const int ox0 = osx - 1;
        const int oy0 = osy - 1;
        const int ox1 = (otherInfo->size >= 3) ? (osx + 1) : osx;
        const int oy1 = (otherInfo->size >= 3) ? (osy + 1) : osy;
        const bool overlaps =
            !(x1 < ox0 || ox1 < x0 || y1 < oy0 || oy1 < y0);
        if (overlaps) {
            if (osx != cx || osy != cy || other.buildType != buildType) {
                return fail("площадка уже занята другой стройкой");
            }
            // Второй строитель не оплачивает здание повторно.
            stashWorkerCargo(*u, content);
            u->harvestX = -1;
            u->retaliateId = -1;
            u->repairBuildingId = -1;
            u->targetId = -1;
            u->buildCostPending = true;
            // Помощник идёт к площадке, но не должен встать в её центр
            // раньше основного строителя: см. «уступаем место» в updateBuild.
            const bool moved = orderSiteApproach(unitId);
            if (UnitState* x = state.findUnit(unitId)) {
                x->action = moved ? UnitAction::Move
                                  : UnitAction::Repair;
                x->repairBuildingId = -1;
                x->buildSiteX = cx;
                x->buildSiteY = cy;
                x->buildCostPending = true;
                if (x->stashedCarryType >= 0) {
                    if (x->baseType < 0) x->baseType = x->type;
                    x->type = x->stashedCarryType;
                }
            }
            return true;
        }
    }

    u->queuedMove = false;
    u->buildType = buildType;
    u->buildSiteX = cx;
    u->buildSiteY = cy;
    // Стоимость спишется при закладке площадки (первый тик updateBuild).
    u->buildCostPending = true;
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
    orderSiteApproach(unitId);
    // moveOrderInternal сбрасывает действие — возвращаем стройку.
    if (UnitState* x = state.findUnit(unitId)) {
        x->action = UnitAction::Build;
        x->buildType = buildType;
        x->buildSiteX = cx;
        x->buildSiteY = cy;
        x->buildTicksLeft = totalBuildTicks;
        x->buildCostPending = true;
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
    // Есть ли вообще незаложенная площадка: без неё проверка «уступи
    // место» не нужна и не должна сканировать всех юнитов каждый тик.
    bool hasPendingSite = false;
    for (const UnitState& o : state.units) {
        if (o.alive && o.buildType >= 0 && o.buildId < 0 &&
            (o.buildSiteX >= 0 || o.targetX >= 0)) {
            hasPendingSite = true;
            break;
        }
    }
    auto abandonBuild = [](UnitState& x) {
        x.attackPhase = 0;
        x.buildType = -1;
        x.buildId = -1;
        x.buildTicksLeft = 0;
        x.buildSiteX = -1;
        x.buildSiteY = -1;
        x.buildCostPending = false;
        x.targetX = -1;
        x.targetY = -1;
        restoreWorkerCargo(x);
        x.action = UnitAction::Idle;
    };

    for (std::size_t ui = 0; ui < state.units.size(); ++ui) {
        UnitState& u = state.units[ui];
        // Признак стройки — buildType: пока рабочий идёт, действие равно
        // Move, иначе система движения его не поведёт.
        if (!u.alive) continue;
        if (u.buildType < 0) {
            // Помощник, идущий к ещё не заложенной площадке, уступает место
            // основному строителю: останавливается, не доходя до центра,
            // иначе перекроет клетку, куда тому нужно встать. targetX/Y
            // сохраняем — по ним updateRepair привяжет помощника, когда
            // фундамент появится.
            if (hasPendingSite && u.action == UnitAction::Move &&
                (u.buildSiteX >= 0 || u.targetX >= 0) &&
                (u.buildSiteY >= 0 || u.targetY >= 0)) {
                const int usx = (u.buildSiteX >= 0) ? u.buildSiteX
                                                    : u.targetX;
                const int usy = (u.buildSiteY >= 0) ? u.buildSiteY
                                                    : u.targetY;
                bool sitePending = false;
                for (const UnitState& o : state.units) {
                    if (!o.alive || o.id == u.id || o.buildType < 0) continue;
                    const int osx = (o.buildSiteX >= 0) ? o.buildSiteX
                                                        : o.targetX;
                    const int osy = (o.buildSiteY >= 0) ? o.buildSiteY
                                                        : o.targetY;
                    if (osx == usx && osy == usy) {
                        sitePending = true;
                        break;
                    }
                }
                const int dxs = std::abs(u.x / kCellUnits - usx);
                const int dys = std::abs(u.y / kCellUnits - usy);
                if (sitePending && dxs <= 3 && dys <= 3) {
                    u.path.clear();
                    u.pathIndex = 0;
                    // Repair (а не Idle): по этому действию updateRepair
                    // привяжет помощника к зданию, когда появится фундамент.
                    u.action = UnitAction::Repair;
                }
            }
            continue;
        }

        const BuildingInfo* info = content.rules.building(u.buildType);
        if (!info) {
            u.action = UnitAction::Idle;
            u.buildType = -1;
            u.buildCostPending = false;
            continue;
        }

        const int cx = (u.buildSiteX >= 0) ? u.buildSiteX : u.targetX;
        const int cy = (u.buildSiteY >= 0) ? u.buildSiteY : u.targetY;
        if (cx < 0 || cy < 0 || cx >= state.grid.width ||
            cy >= state.grid.height) {
            abandonBuild(u);
            continue;
        }
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        // Дистанция считается до блока (footprint) здания, а не до якоря:
        // у 2×2 якорь — правый нижний угол, и квадрат ±(size/2+1) вокруг
        // него давал с востока/юга лишнюю пустую клетку.
        if (buildingFootprintDistance(cx, cy, info->size, ux, uy) > 1 ||
            !alignedToCellCenter(u)) {
            // Ещё идём: цель движения — свободная клетка периметра, а не
            // центр площадки (он может быть занят фундаментом/другим).
            if (u.action != UnitAction::Move) {
                BuildingState site;
                site.alive = true;
                site.cx = cx;
                site.cy = cy;
                site.size = info->size;
                BuildingAccess access;
                if (findBuildingAccess(state, site, u.id,
                                       BuildingUse::Construction, nullptr,
                                       false, 0, -1, -1, access))
                    moveOrderInternal(state, u.id, access.x, access.y, true);
                else
                    moveOrderInternal(state, u.id, cx, cy, true);
            }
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
                    // Чужая уже заложенная (и потому оплаченная) площадка:
                    // отложенная оплата этого приказа больше не нужна.
                    u.buildCostPending = false;
                } else {
                    // Здание уже построено: если повреждено — переводим
                    // подошедшего рабочего в ремонт, иначе освобождаем.
                    const int existingId = existing->id;
                    const bool damaged = existing->alive &&
                                         existing->hp < info->health;
                    abandonBuild(u);
                    if (damaged)
                        orderRepair(state, content, u.id, existingId);
                    continue;
                }
            }
        }
        if (u.buildId < 0) {
                // Стоимость списывается ровно один раз — в момент закладки
                // стройматериалов. Для старых сейвов с уже оплаченным
                // приказом buildCostPending равен false и оплата пропускается.
                if (u.buildCostPending) {
                    const int side = u.owner & 1;
                    const std::pair<int, int> costs[2] = {
                        {content.resources.moneyIndex, info->costMoney},
                        {content.resources.woodIndex, info->costWood}};
                    int missing = -1;
                    const bool paid =
                        side >= 0 &&
                        std::size_t(side) < state.pools.size() &&
                        state.pools[std::size_t(side)].spend(side, costs,
                                                              &missing) ==
                            SpendResult::Ok;
                    if (!paid) {
                        state.events.push_back(
                            missing == content.resources.woodIndex
                                ? "стройка остановлена: не хватает леса"
                                : "стройка остановлена: не хватает денег");
                        // Ресурсы не списаны, площадка не создана: возвращать
                        // нечего. Рабочий просто снимает приказ и свободен.
                        abandonBuild(u);
                        continue;
                    }
                    u.buildCostPending = false;
                }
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
            u.buildCostPending = false;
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
            if (site->buildProgress > 0) --site->buildProgress;
            // Синхронизируем таймер с общим прогрессом: помощники могли
            // уменьшить его быстрее.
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
        clearBuildHelperFrac(state, site->id);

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
            const int osx = (other.buildSiteX >= 0) ? other.buildSiteX
                                                    : other.targetX;
            const int osy = (other.buildSiteY >= 0) ? other.buildSiteY
                                                    : other.targetY;
            if (other.buildId == site->id ||
                (other.buildId < 0 && other.buildType == site->type &&
                 (other.owner & 1) == (site->owner & 1) &&
                 ((osx == cx && osy == cy) ||
                  (other.targetX < 0 && other.targetY < 0)))) {
                const int siteId = site->id;
                const bool damaged = site->hp < info->health;
                abandonBuild(other);
                if (damaged)
                    orderRepair(state, content, other.id, siteId);
            }
        }

        u.buildType = -1;
        u.buildId = -1;
        u.buildTicksLeft = 0;
        u.buildSiteX = -1;
        u.buildSiteY = -1;
        u.buildCostPending = false;
        u.targetX = -1;
        u.targetY = -1;

        // Если перед стройкой рабочий нёс груз — поднимает его, относит
        // в ближайшее доступное здание и возвращается к добыче.
        restoreWorkerCargo(u);
        u.action = UnitAction::Idle;
        advanceQueuedOrder(state, content, u);
    }
}

bool handoffPrimaryBuilder(SimState& state, int departingUnitId,
                           int buildingId, int siteX, int siteY) {
    // 1. Площадка уже заложена.
    if (buildingId >= 0) {
        BuildingState* site = state.findBuilding(buildingId);
        if (!site || !site->alive || site->buildProgress <= 0) return false;

        for (const UnitState& u : state.units) {
            if (u.alive && u.id != departingUnitId &&
                u.buildId == buildingId && u.buildType >= 0) {
                return true;
            }
        }

        int bestIdx = -1;
        for (std::size_t i = 0; i < state.units.size(); ++i) {
            const UnitState& u = state.units[i];
            if (!u.alive || u.id == departingUnitId) continue;
            if (u.repairBuildingId != buildingId) continue;
            if (bestIdx < 0 ||
                u.id < state.units[std::size_t(bestIdx)].id)
                bestIdx = int(i);
        }
        if (bestIdx >= 0) {
            UnitState& promoted = state.units[std::size_t(bestIdx)];
            promoted.repairBuildingId = -1;
            promoted.buildType = site->type;
            promoted.buildId = site->id;
            promoted.buildTicksLeft = site->buildProgress;
            promoted.buildSiteX = site->cx;
            promoted.buildSiteY = site->cy;
            promoted.buildCostPending = false;
            promoted.targetX = site->cx;
            promoted.targetY = site->cy;
            promoted.action = UnitAction::Build;
            return true;
        }
        return false;
    }

    // 2. Фундамент ещё не заложен.
    if (siteX < 0 || siteY < 0) return false;
    const UnitState* departing = state.findUnit(departingUnitId);
    if (!departing || departing->buildType < 0) return false;

    for (const UnitState& u : state.units) {
        const int usx = (u.buildSiteX >= 0) ? u.buildSiteX : u.targetX;
        const int usy = (u.buildSiteY >= 0) ? u.buildSiteY : u.targetY;
        if (u.alive && u.id != departingUnitId && u.buildType >= 0 &&
            u.buildId < 0 && usx == siteX && usy == siteY) {
            return true;
        }
    }

    int bestIdx = -1;
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        const UnitState& u = state.units[i];
        if (!u.alive || u.id == departingUnitId) continue;
        const int usx = (u.buildSiteX >= 0) ? u.buildSiteX : u.targetX;
        const int usy = (u.buildSiteY >= 0) ? u.buildSiteY : u.targetY;
        if (u.repairBuildingId < 0 && u.buildType < 0 &&
            usx == siteX && usy == siteY &&
            (u.action == UnitAction::Repair ||
             u.action == UnitAction::Move)) {
            if (bestIdx < 0 ||
                u.id < state.units[std::size_t(bestIdx)].id)
                bestIdx = int(i);
        }
    }
    if (bestIdx >= 0) {
        UnitState& promoted = state.units[std::size_t(bestIdx)];
        promoted.buildType = departing->buildType;
        promoted.buildId = -1;
        promoted.buildSiteX = siteX;
        promoted.buildSiteY = siteY;
        promoted.buildTicksLeft = departing->buildTicksLeft;
        promoted.buildCostPending = departing->buildCostPending;
        promoted.action = UnitAction::Build;
    }
    return bestIdx >= 0;
}

bool releaseBuildForNewOrder(SimState& state, UnitState& u) {
    if (u.buildType < 0) return false;
    const int siteX = (u.buildSiteX >= 0) ? u.buildSiteX : u.targetX;
    const int siteY = (u.buildSiteY >= 0) ? u.buildSiteY : u.targetY;
    // Передаём заказ другому исполнителю, если он есть. Если исполнителей
    // не осталось, заложенная площадка всё равно остаётся: материалы уже
    // оплачены и лежат на месте, её можно достроить другим крестьянином.
    // Возврата нет: при уходе до подхода стоимость ещё не списывалась,
    // а после закладки она уже вложена в площадку. Явная отмена — отдельно,
    // через cancelBuildingConstruction.
    handoffPrimaryBuilder(state, u.id, u.buildId, siteX, siteY);
    u.attackPhase = 0;
    u.buildType = -1;
    u.buildId = -1;
    u.buildTicksLeft = 0;
    u.buildSiteX = -1;
    u.buildSiteY = -1;
    u.buildCostPending = false;
    u.targetX = -1;
    u.targetY = -1;
    restoreWorkerCargo(u);
    u.action = UnitAction::Idle;
    return true;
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
    // Переход строителя на ремонт другого объекта — такой же новый приказ:
    // прежний заказ передаём помощнику либо оставляем площадку на месте.
    if (u->buildType >= 0 && u->buildId != b->id)
        releaseBuildForNewOrder(state, *u);

    // Недостроенное здание: если основного строителя нет, этот крестьянин
    // становится бесплатным основным; иначе подключается платным помощником.
    if (b->buildProgress > 0) {
        bool hasPrimaryBuilder = false;
        for (const UnitState& other : state.units) {
            if (other.alive && other.id != unitId &&
                other.buildId == b->id && other.buildType >= 0) {
                hasPrimaryBuilder = true;
                break;
            }
        }
        stashWorkerCargo(*u, content);
        u->queuedMove = false;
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
        BuildingAccess access;
        bool moved = false;
        if (findBuildingAccess(state, *b, unitId, BuildingUse::Construction,
                               nullptr, false, 0, -1, -1, access))
            moved = moveOrderInternal(state, unitId, access.x, access.y,
                                      false);
        if (!moved) moved = moveOrderInternal(state, unitId, bx, by, false);
        if (UnitState* x = state.findUnit(unitId)) {
            if (!hasPrimaryBuilder) {
                // Сначала дойти до площадки: Move переключится на Build в
                // updateBuild, когда рабочий окажется рядом.
                x->action = moved ? UnitAction::Move : UnitAction::Build;
                x->buildType = bType;
                x->buildId = bId;
                x->buildTicksLeft = remTicks;
            } else {
                x->action = moved ? UnitAction::Move
                                  : UnitAction::Repair;
                x->repairBuildingId = bId;
            }
            x->buildSiteX = bx;
            x->buildSiteY = by;
            x->buildCostPending = false;
            if (x->stashedCarryType >= 0) {
                if (x->baseType < 0) x->baseType = x->type;
                x->type = x->stashedCarryType;
            }
        }
        return true;
    }

    // Починка готового здания с золотом или деревом в руках запрещена.
    if (u->owner == state.playerSide) {
        const int side = u->owner & 1;
        if (content.resources.moneyIndex < 0 ||
            content.resources.woodIndex < 0 ||
            state.pools[std::size_t(side)].amount(
                side, content.resources.moneyIndex) < 2 ||
            state.pools[std::size_t(side)].amount(
                side, content.resources.woodIndex) < 3)
            return fail("недостаточно ресурсов для ремонта");
    }
    const bool carrying = isCarryingCargo(*u);
    if (carrying) return fail("сначала сдайте или бросьте груз");

    if (b->hp >= info->health) return fail("здание не повреждено");

    if (u->harvestX >= 0) cancelHarvest(state, unitId);
    u->queuedMove = false;
    u->targetId = -1;
    u->targetBuildingId = -1;
    u->buildType = -1;
    u->buildId = -1;
    u->repairBuildingId = buildingId;
    u->action = UnitAction::Repair;

    // Если рабочий уже у периметра здания, не отправляем его в путь:
    // moveOrderInternal на занятый центр мог увести его в сторону.
    if (buildingFootprintDistance(b->cx, b->cy, b->size,
                                  u->x / kCellUnits, u->y / kCellUnits) > 1) {
        BuildingAccess access;
        if (findBuildingAccess(state, *b, unitId, BuildingUse::Repair, nullptr,
                               false, 0, -1, -1, access))
            moveOrderInternal(state, unitId, access.x, access.y, false);
        else
            enterAccessWait(*u, state.peasantWaitTicks);
    }
    u->action = UnitAction::Repair;
    u->repairBuildingId = buildingId;
    return true;
}

void updateRepair(SimState& state, const Content& content) {
    for (std::size_t ui = 0; ui < state.units.size(); ++ui) {
        UnitState& u = state.units[ui];
        // Помощник, отправленный на ещё не заложенную стройку: как только
        // первый строитель заложил фундамент, привязываемся к зданию.
        if (u.alive && u.repairBuildingId < 0 && u.buildType < 0 &&
            (u.buildSiteX >= 0 || u.targetX >= 0) &&
            (u.buildSiteY >= 0 || u.targetY >= 0) &&
            (u.action == UnitAction::Repair ||
             u.action == UnitAction::Move)) {
            const int sx = (u.buildSiteX >= 0) ? u.buildSiteX : u.targetX;
            const int sy = (u.buildSiteY >= 0) ? u.buildSiteY : u.targetY;
            for (BuildingState& b : state.buildings) {
                if (b.alive && (b.owner & 1) == (u.owner & 1) &&
                    b.cx == sx && b.cy == sy) {
                    u.repairBuildingId = b.id;
                    // Площадка уже заложена и оплачена — отложенная оплата
                    // этого помощника больше не нужна.
                    u.buildCostPending = false;
                    break;
                }
            }
        }

        if (!u.alive || u.repairBuildingId < 0) continue;

        BuildingState* target = state.findBuilding(u.repairBuildingId);

        const BuildingInfo* info =
            target ? content.rules.building(target->type) : nullptr;
        if (!target || !target->alive || !info ||
            (target->hp >= info->health && target->buildProgress <= 0)) {
            u.repairBuildingId = -1;
            if (u.action == UnitAction::Repair) u.action = UnitAction::Idle;
            advanceQueuedOrder(state, content, u);
            continue;
        }

        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        if (buildingFootprintDistance(target->cx, target->cy, target->size,
                                      ux, uy) > 1) {
            if (u.action != UnitAction::Move && u.timer <= 0) {
                BuildingAccess access;
                if (findBuildingAccess(state, *target, u.id,
                                       BuildingUse::Repair, nullptr, false, 0,
                                       -1, -1, access) &&
                    moveOrderInternal(state, u.id, access.x, access.y,
                                      false)) {
                    u.repairBuildingId = target->id;
                } else {
                    enterAccessWait(u, state.peasantWaitTicks);
                }
            }
            continue;
        }
        if (!isCellCentered(u)) {
            if (u.action != UnitAction::Move ||
                u.targetX != ux || u.targetY != uy) {
                if (moveOrderInternal(state, u.id, ux, uy, false)) {
                    u.repairBuildingId = target->id;
                    continue;
                }
                snapToCellCenter(u);
            } else {
                continue;
            }
        }

        snapToCellCenter(u);
        u.action = UnitAction::Repair;
        u.direction = dirBetween(target->cx * kCellUnits - u.x,
                                 target->cy * kCellUnits - u.y);
        u.attackPhase = (state.tick % 8) < 3 ? 1 : 0;

        // Если бесплатного основного строителя нет — повышаем помощника.
        if (target->buildProgress > 0) {
            bool hasPrimaryBuilder = false;
            for (const UnitState& other : state.units) {
                if (other.alive && other.id != u.id &&
                    other.buildId == target->id &&
                    other.buildType >= 0) {
                    hasPrimaryBuilder = true;
                    break;
                }
            }
            if (!hasPrimaryBuilder) {
                u.repairBuildingId = -1;
                u.buildType = target->type;
                u.buildId = target->id;
                u.buildTicksLeft = target->buildProgress;
                u.buildCostPending = false;
                u.buildSiteX = target->cx;
                u.buildSiteY = target->cy;
                u.targetX = target->cx;
                u.targetY = target->cy;
                u.action = UnitAction::Build;
                continue;
            }
        }

        // Темп починки: +1 HP раз в 10 тиков (5 HP/сек при 50 Гц), чтобы
        // ремонт не восстанавливал 250 HP за пару секунд.
        constexpr int kRepairPeriod = 10;
        if ((state.tick % kRepairPeriod) != 0) continue;

        // Починка: +1 HP за шаг; платят обе стороны — 2 золота и 3 леса.
        // ИИ больше не ремонтирует бесплатно (AI_DIFFICULTY_PLAN, фаза 3).
        {
            const int side = u.owner & 1;
            if (content.resources.moneyIndex < 0 ||
                content.resources.woodIndex < 0) {
                u.repairBuildingId = -1;
                u.action = UnitAction::Idle;
                u.attackPhase = 0;
                advanceQueuedOrder(state, content, u);
                continue;
            }
            const std::pair<int, int> costs[2] = {
                {content.resources.moneyIndex, 2},
                {content.resources.woodIndex, 3}};
            if (state.pools[std::size_t(side)].spend(side, costs) !=
                SpendResult::Ok) {
                if (u.owner == state.playerSide)
                    state.events.push_back("не хватает ресурсов для ремонта");
                u.repairBuildingId = -1;
                u.action = UnitAction::Idle;
                u.attackPhase = 0;
                advanceQueuedOrder(state, content, u);
                continue;
            }
        }

        if (target->buildProgress > 0) {
            // Порядковый номер помощника по возрастанию id.
            int helperRank = 1;
            for (const UnitState& other : state.units) {
                if (other.alive && other.id < u.id &&
                    other.repairBuildingId == target->id &&
                    other.action == UnitAction::Repair) {
                    ++helperRank;
                }
            }
            const int advance = addBuildHelperFrac(
                state, target->id, helperSpeedMille(helperRank));
            if (advance > 0 && target->buildProgress > 1) {
                // Последний тик оставляем основному строителю.
                target->buildProgress =
                    std::max(1, target->buildProgress - advance);
            }
            if (target->hp < info->health) ++target->hp;
            if (target->buildProgress <= 1 &&
                target->hp >= info->health) {
                u.repairBuildingId = -1;
                u.action = UnitAction::Idle;
                advanceQueuedOrder(state, content, u);
            }
            continue;
        }

        ++target->hp;
        if (target->hp >= info->health) {
            target->hp = info->health;
            u.attackPhase = 0;
            u.repairBuildingId = -1;
            u.action = UnitAction::Idle;
            state.events.push_back("здание отремонтировано: " + info->name);
            advanceQueuedOrder(state, content, u);
        }
    }
}

}  // namespace br
