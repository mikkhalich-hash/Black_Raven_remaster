// core/building_access — реализация выбора клетки подхода к зданию.
#include "core/building_access.h"

#include <algorithm>
#include <cstdlib>

#include "core/fog.h"
#include "core/path.h"
#include "core/sim.h"

namespace br {
namespace {

bool blockSeen(const BuildingState& b, const FogState& fog) {
    const BuildingFootprint fp = buildingFootprintAt(b.cx, b.cy, b.size);
    for (int y = fp.y0; y <= fp.y1; ++y)
        for (int x = fp.x0; x <= fp.x1; ++x)
            if (fogSeen(fog, x, y)) return true;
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

BuildingFootprint buildingFootprintAt(int cx, int cy, int size) {
    BuildingFootprint fp;
    fp.x0 = cx - 1;
    fp.y0 = cy - 1;
    fp.x1 = cx + (size >= 3 ? 1 : 0);
    fp.y1 = cy + (size >= 3 ? 1 : 0);
    return fp;
}

int buildingFootprintDistance(const BuildingFootprint& fp, int x, int y) {
    const int dx = (x < fp.x0) ? (fp.x0 - x) : (x > fp.x1 ? (x - fp.x1) : 0);
    const int dy = (y < fp.y0) ? (fp.y0 - y) : (y > fp.y1 ? (y - fp.y1) : 0);
    return std::max(dx, dy);
}

int buildingFootprintDistance(int cx, int cy, int size, int x, int y) {
    return buildingFootprintDistance(buildingFootprintAt(cx, cy, size), x, y);
}

bool findBuildingAccess(const SimState& state, const BuildingState& b,
                        int unitId, BuildingUse use, const FogState* fog,
                        bool requireSeen, int maxPath, int preferX,
                        int preferY, BuildingAccess& out) {
    out = BuildingAccess{};
    if (!b.alive || b.size <= 0) return false;
    if (state.grid.width <= 0 || state.grid.height <= 0) return false;

    if (requireSeen && fog && fog->width > 0 && !blockSeen(b, *fog))
        return false;

    const BuildingFootprint fp = buildingFootprintAt(b.cx, b.cy, b.size);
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
        if (other.owner == self->owner) reach.blockAlly(ox, oy);
        else reach.blockHard(ox, oy);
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
        buildingFootprintDistance(fp, preferX, preferY) == 1) {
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
    for (int y = fp.y0 - 1; y <= fp.y1 + 1; ++y) {
        for (int x = fp.x0 - 1; x <= fp.x1 + 1; ++x) {
            if (buildingFootprintDistance(fp, x, y) != 1) continue;
            int pathLen = 0;
            if (!valid(x, y, pathLen)) continue;
            if (pathLen < bestPath ||
                (pathLen == bestPath &&
                 (y < bestY || (y == bestY && x < bestX)))) {
                bestPath = pathLen;
                bestX = x;
                bestY = y;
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
