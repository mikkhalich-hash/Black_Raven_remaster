// core/building_access — реализация выбора клетки подхода к зданию.
#include "core/building_access.h"

#include <algorithm>
#include <cstdlib>

#include "core/fog.h"
#include "core/path.h"
#include "core/sim.h"

namespace br {
namespace {

// Сколько клеток занимает здание в каждую сторону от центра.
int footprintLo(const BuildingState& b) {
    (void)b;
    return -1;
}
int footprintHi(const BuildingState& b) { return b.size >= 3 ? 1 : 0; }

bool blockSeen(const BuildingState& b, const FogState& fog) {
    const int lo = footprintLo(b);
    const int hi = footprintHi(b);
    for (int dy = lo; dy <= hi; ++dy)
        for (int dx = lo; dx <= hi; ++dx)
            if (fogSeen(fog, b.cx + dx, b.cy + dy)) return true;
    return false;
}

bool unitInCell(const SimState& state, int x, int y, int ignoreId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == ignoreId) continue;
        return true;
    }
    return false;
}

bool reservedByOther(const SimState& state, int x, int y, int ignoreId) {
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == ignoreId) continue;
        if (other.targetX != x || other.targetY != y) continue;
        // Резерв актуален только для рабочего с активным приказом добычи/
        // доставки/ремонта. Стоящий без цели клетку не держит.
        if (other.harvestX >= 0 || other.harvestPhase == 2 ||
            other.repairBuildingId >= 0 || other.buildType >= 0)
            return true;
    }
    return false;
}

}  // namespace

bool findBuildingAccess(const SimState& state, const BuildingState& b,
                        int unitId, BuildingUse use, const FogState* fog,
                        bool requireSeen, int maxPath, int preferX,
                        int preferY, BuildingAccess& out) {
    out = BuildingAccess{};
    if (!b.alive || b.size <= 0) return false;
    if (state.grid.width <= 0 || state.grid.height <= 0) return false;

    if (requireSeen && fog && fog->width > 0 && !blockSeen(b, *fog))
        return false;

    const int need = std::max(1, b.size / 2 + 1);
    const UnitState* self = nullptr;
    for (const UnitState& u : state.units)
        if (u.id == unitId && u.alive) {
            self = &u;
            break;
        }
    if (!self) return false;
    const int sx = self->x / kCellUnits;
    const int sy = self->y / kCellUnits;

    // Сетка достижимости: стоящие/работающие юниты — препятствия, идущие
    // союзники пропускаются. Своя клетка всегда свободна для выхода.
    PathGrid reach = state.grid;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == unitId) continue;
        if (other.action == UnitAction::Move) continue;
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (ox < 0 || oy < 0 || ox >= reach.width || oy >= reach.height)
            continue;
        reach.blocked[std::size_t(oy) * std::size_t(reach.width) +
                      std::size_t(ox)] = 1;
    }
    if (sx >= 0 && sy >= 0 && sx < reach.width && sy < reach.height)
        reach.blocked[std::size_t(sy) * std::size_t(reach.width) +
                      std::size_t(sx)] = 0;

    auto valid = [&](int x, int y, int& pathLen) -> bool {
        if (!state.grid.free(x, y)) return false;
        if (unitInCell(state, x, y, unitId)) return false;
        if (reservedByOther(state, x, y, unitId)) return false;
        if (x == sx && y == sy) {
            pathLen = 0;
            return true;
        }
        const std::vector<int> p = findPath(reach, sx, sy, x, y);
        if (p.empty()) return false;
        if (maxPath > 0 && int(p.size()) > maxPath) return false;
        pathLen = int(p.size());
        return true;
    };

    // Предпочитаем уже выбранную клетку, если она всё ещё валидна.
    if (preferX >= 0 && preferY >= 0 &&
        std::max(std::abs(preferX - b.cx), std::abs(preferY - b.cy)) == need) {
        int pathLen = 0;
        if (valid(preferX, preferY, pathLen)) {
            out.x = preferX;
            out.y = preferY;
            out.pathLen = pathLen;
            return true;
        }
    }

    int bestPath = 1 << 30;
    int bestX = -1;
    int bestY = -1;
    for (int dy = -need; dy <= need; ++dy) {
        for (int dx = -need; dx <= need; ++dx) {
            if (std::abs(dx) != need && std::abs(dy) != need) continue;
            const int cx = b.cx + dx;
            const int cy = b.cy + dy;
            int pathLen = 0;
            if (!valid(cx, cy, pathLen)) continue;
            if (pathLen < bestPath ||
                (pathLen == bestPath &&
                 (cy < bestY || (cy == bestY && cx < bestX)))) {
                bestPath = pathLen;
                bestX = cx;
                bestY = cy;
            }
        }
    }
    if (bestX < 0) return false;
    out.x = bestX;
    out.y = bestY;
    out.pathLen = bestPath;
    (void)use;
    return true;
}

}  // namespace br
