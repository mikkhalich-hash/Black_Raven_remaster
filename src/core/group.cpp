// core/group — групповые приказы и строй: реализация.
//
// Подробное описание — в core/group.h.
//
// Зависимости: core/sim.h, core/sim_internal.h, <algorithm>, <cstdlib>.
#include "core/group.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

#include "core/sim_internal.h"

namespace br {

namespace {

// Клетка занята живым юнитом? ignore — кого не считать.
const UnitState* unitAt(const SimState& state, int x, int y, int ignore) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.id == ignore) continue;
        if (u.x / kCellUnits == x && u.y / kCellUnits == y) return &u;
    }
    return nullptr;
}

// Манхэттенское расстояние между клетками.
int cellDist(int x0, int y0, int x1, int y1) {
    return std::abs(x0 - x1) + std::abs(y0 - y1);
}

int chebDist(int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x0 - x1);
    const int dy = std::abs(y0 - y1);
    return dx > dy ? dx : dy;
}

std::vector<char> memberFlags(const SimState& state,
                              const std::vector<int>* members) {
    std::vector<char> flags(std::size_t(std::max(0, state.nextUnitId)), 0);
    if (!members) return flags;
    for (int id : *members)
        if (id >= 0 && std::size_t(id) < flags.size()) flags[std::size_t(id)] = 1;
    return flags;
}

// Клетка занята кем-то, кто не входит в отряд (враг или посторонний
// союзник)? Для BFS она проходима как часть карты, но местом строя не
// назначается.
bool cellHasForbiddenUnit(const SimState& state, int x, int y, int owner,
                          const std::vector<char>& flags) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside) continue;
        const bool member =
            u.id >= 0 && std::size_t(u.id) < flags.size() && flags[std::size_t(u.id)];
        if (u.owner != owner || !member) return true;
    }
    return false;
}

// Собирает до count клеток строя в порядке BFS от точки приказа.
std::vector<int> collectSquadCells(SimState& state, int x, int y, int owner,
                                   int count, const std::vector<int>* members) {
    std::vector<int> cells;
    if (count <= 0 || state.grid.width <= 0 || state.grid.height <= 0)
        return cells;
    state.rebuildOccupancy();
    const std::vector<char> flags = memberFlags(state, members);

    // Центр группы нужен только для выбора стартовой клетки, если сама
    // точка приказа занята/непроходима.
    int groupX = x;
    int groupY = y;
    {
        long long sx = 0;
        long long sy = 0;
        int n = 0;
        for (const UnitState& u : state.units) {
            if (!u.alive || u.inside) continue;
            if (u.id < 0 || std::size_t(u.id) >= flags.size() ||
                !flags[std::size_t(u.id)])
                continue;
            sx += u.x / kCellUnits;
            sy += u.y / kCellUnits;
            ++n;
        }
        if (n > 0) {
            groupX = int(sx / n);
            groupY = int(sy / n);
        }
    }

    auto seedUsable = [&](int cx, int cy) {
        return state.grid.free(cx, cy) &&
               !cellHasForbiddenUnit(state, cx, cy, owner, flags);
    };
    int seedX = x;
    int seedY = y;
    if (!seedUsable(seedX, seedY)) {
        int bestScore = 1 << 30;
        bool found = false;
        for (int r = 1; r <= 6 && !found; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (!seedUsable(nx, ny)) continue;
                    const int score = cellDist(nx, ny, groupX, groupY);
                    if (score < bestScore) {
                        bestScore = score;
                        seedX = nx;
                        seedY = ny;
                        found = true;
                    }
                }
            }
        }
        if (!found) return cells;
    }

    const int w = state.grid.width;
    const int h = state.grid.height;
    std::vector<char> visited(std::size_t(w) * std::size_t(h), 0);
    std::vector<int> queue;
    queue.reserve(std::size_t(std::min(w * h, count * 8 + 16)));
    const int seed = state.grid.pack(seedX, seedY);
    visited[std::size_t(seed)] = 1;
    queue.push_back(seed);
    std::size_t head = 0;
    while (head < queue.size() && int(cells.size()) < count) {
        const int cur = queue[head++];
        const int cx = state.grid.unpackX(cur);
        const int cy = state.grid.unpackY(cur);
        if (cellHasForbiddenUnit(state, cx, cy, owner, flags))
            continue;   // сквозь врага/постороннего союзника слоты не ищем
        cells.push_back(cur);
        for (int d = 0; d < kDirCount; ++d) {
            const int nx = cx + dirDx(d);
            const int ny = cy + dirDy(d);
            if (!state.grid.free(nx, ny)) continue;
            if (dirDx(d) != 0 && dirDy(d) != 0 &&
                (!state.grid.free(cx + dirDx(d), cy) ||
                 !state.grid.free(cx, cy + dirDy(d))))
                continue;
            const int next = state.grid.pack(nx, ny);
            if (visited[std::size_t(next)]) continue;
            visited[std::size_t(next)] = 1;
            queue.push_back(next);
        }
    }
    return cells;
}

std::string unitRoleName(const Content& content, int type) {
    if (const UnitStats* st = content.rules.unit(type))
        if (!st->role.empty()) return st->role;
    if (const UnitSprite* sp = content.catalog.byId(type))
        return sp->role;
    return {};
}

struct PlannedMember {
    std::size_t index = 0;
    int id = -1;
    int cx = 0;
    int cy = 0;
    SquadRank rank = SquadRank::Support;
    int strength = 0;
};

// Направление фронта: на ближайшего врага рядом с точкой приказа,
// иначе — по направлению движения группы к точке.
void formationForward(const SimState& state, int owner, int x, int y,
                      const std::vector<PlannedMember>& members,
                      int& fx, int& fy, bool ignoreEnemies = false) {
    long long sx = 0;
    long long sy = 0;
    for (const PlannedMember& m : members) {
        sx += m.cx;
        sy += m.cy;
    }
    const int centerX = members.empty()
                            ? x
                            : static_cast<int>(
                                  sx / static_cast<long long>(members.size()));
    const int centerY = members.empty()
                            ? y
                            : static_cast<int>(
                                  sy / static_cast<long long>(members.size()));
    int enemyX = -1;
    int enemyY = -1;
    int enemyDist = 1 << 30;
    int enemyId = 1 << 30;
    auto considerEnemy = [&](int id, int ex, int ey) {
        const int d = chebDist(ex, ey, centerX, centerY);
        if (d < enemyDist || (d == enemyDist && id < enemyId)) {
            enemyDist = d;
            enemyId = id;
            enemyX = ex;
            enemyY = ey;
        }
    };
    if (!ignoreEnemies) {
        for (const UnitState& u : state.units) {
            if (!u.alive || u.inside || u.owner == owner || u.owner == 2)
                continue;
            considerEnemy(u.id, u.x / kCellUnits, u.y / kCellUnits);
        }
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.owner == owner || b.owner == 2) continue;
            considerEnemy(-1 - b.id, b.cx, b.cy);
        }
    }

    const int moveX = x - centerX;
    const int moveY = y - centerY;

    const bool enemyNear = !ignoreEnemies && enemyX >= 0 && enemyDist <= 16;
    const bool hasMove = moveX != 0 || moveY != 0;
    if (enemyX >= 0 && (enemyNear || !hasMove)) {
        fx = enemyX - centerX;
        fy = enemyY - centerY;
    } else {
        fx = moveX;
        fy = moveY;
    }
    if (fx == 0 && fy == 0) {
        fx = 1;
        fy = 0;
    }
}

int slotAlong(const SimState& state, int cell, int x, int y, int fx, int fy) {
    return (state.grid.unpackX(cell) - x) * fx +
           (state.grid.unpackY(cell) - y) * fy;
}

std::vector<int> bfsStepDistances(const PathGrid& grid, int sx, int sy) {
    const int w = grid.width;
    const int h = grid.height;
    std::vector<int> dist(std::size_t(w) * std::size_t(h), -1);
    if (w <= 0 || h <= 0 || sx < 0 || sy < 0 || sx >= w || sy >= h ||
        !grid.free(sx, sy))
        return dist;
    const int start = grid.pack(sx, sy);
    dist[std::size_t(start)] = 0;
    std::vector<int> queue;
    queue.push_back(start);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = grid.unpackX(cur);
        const int cy = grid.unpackY(cur);
        const int d = dist[std::size_t(cur)];
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!grid.free(cx + dirDx(dir), cy) ||
                 !grid.free(cx, cy + dirDy(dir))))
                continue;
            const int next = grid.pack(nx, ny);
            if (dist[std::size_t(next)] >= 0) continue;
            dist[std::size_t(next)] = d + 1;
            queue.push_back(next);
        }
    }
    return dist;
}

// Если обход временных стоящих союзников длиннее допустимого, сдвигаем
// anchor к ближайшей свободной клетке на стороне отряда. Постоянные
// препятствия карты в сравнение не входят: static-путь считается только
// по state.grid. Исходная точка после такого смещения не восстанавливается.
void adjustAnchorForTemporaryAllies(
    const SimState& state, int owner,
    const std::vector<PlannedMember>& members, int refX, int refY,
    int& anchorX, int& anchorY) {
    if (state.grid.width <= 0 || state.grid.height <= 0) return;
    std::vector<char> member(state.nextUnitId > 0
                                 ? std::size_t(state.nextUnitId)
                                 : 0,
                             0);
    for (const PlannedMember& m : members)
        if (m.id >= 0 && std::size_t(m.id) < member.size())
            member[std::size_t(m.id)] = 1;
    PathGrid staticGrid = state.grid;
    const std::vector<int> staticDist =
        bfsStepDistances(staticGrid, refX, refY);
    PathGrid dynamicGrid = state.grid;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.inside || u.owner != owner) continue;
        if (u.action == UnitAction::Move) continue;   // идущие проходимы
        if (u.id >= 0 && std::size_t(u.id) < member.size() &&
            member[std::size_t(u.id)])
            continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        if (ux < 0 || uy < 0 || ux >= dynamicGrid.width ||
            uy >= dynamicGrid.height)
            continue;
        dynamicGrid.blocked[std::size_t(uy) *
                                std::size_t(dynamicGrid.width) +
                            std::size_t(ux)] = 1;
    }
    const std::vector<int> dynamicDist =
        bfsStepDistances(dynamicGrid, refX, refY);
    auto distAt = [&](const std::vector<int>& d, int x, int y) {
        if (x < 0 || y < 0 || x >= staticGrid.width || y >= staticGrid.height)
            return -1;
        return d[std::size_t(y) * std::size_t(staticGrid.width) +
                 std::size_t(x)];
    };
    const int anchorStatic = distAt(staticDist, anchorX, anchorY);
    const int anchorDynamic = distAt(dynamicDist, anchorX, anchorY);
    if (anchorDynamic >= 0 &&
        (anchorStatic < 0 ||
         anchorDynamic - anchorStatic <= kFormationMaxDetourTiles))
        return;
    // Если статический маршрут известен, идём строго по нему от отряда к
    // цели и оставляемся настолько далеко, насколько позволяет временный
    // обход. Это не даёт «убежать» из коридора через дальний обход стены.
    if (anchorStatic >= 0) {
        std::vector<int> route;
        int cx = anchorX;
        int cy = anchorY;
        route.push_back(staticGrid.pack(cx, cy));
        while (cx != refX || cy != refY) {
            const int curDist = distAt(staticDist, cx, cy);
            if (curDist <= 0) break;
            bool stepped = false;
            for (int dir = 0; dir < kDirCount && !stepped; ++dir) {
                const int nx = cx + dirDx(dir);
                const int ny = cy + dirDy(dir);
                if (!staticGrid.free(nx, ny)) continue;
                if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                    (!staticGrid.free(cx + dirDx(dir), cy) ||
                     !staticGrid.free(cx, cy + dirDy(dir))))
                    continue;
                if (distAt(staticDist, nx, ny) != curDist - 1) continue;
                cx = nx;
                cy = ny;
                route.push_back(staticGrid.pack(cx, cy));
                stepped = true;
            }
            if (!stepped) break;
        }
        std::reverse(route.begin(), route.end());
        int keepX = refX;
        int keepY = refY;
        for (int cell : route) {
            const int x = staticGrid.unpackX(cell);
            const int y = staticGrid.unpackY(cell);
            const int sd = distAt(staticDist, x, y);
            const int dd = distAt(dynamicDist, x, y);
            if (sd < 0 || dd < 0) continue;
            if (dd - sd > kFormationMaxDetourTiles) continue;
            keepX = x;
            keepY = y;
        }
        anchorX = keepX;
        anchorY = keepY;
        return;
    }
    // Ищем ближайшую к желаемому anchor свободную клетку, до которой
    // динамический обход не превышает static + kFormationMaxDetourTiles.
    int bestX = -1;
    int bestY = -1;
    int bestRemain = 1 << 30;
    int bestDynamic = 1 << 30;
    for (int y = 0; y < staticGrid.height; ++y) {
        for (int x = 0; x < staticGrid.width; ++x) {
            const int sd = distAt(staticDist, x, y);
            const int dd = distAt(dynamicDist, x, y);
            if (sd < 0 || dd < 0) continue;
            // Не уводим подход за статический маршрут к цели: иначе можно
            // «перепрыгнуть» временного союзника, выйдя из коридора через
            // дальний обход стены, и выбрать клетку на другой стороне.
            if (anchorStatic >= 0 && sd > anchorStatic) continue;
            if (dd - sd > kFormationMaxDetourTiles) continue;
            const int remain = chebDist(x, y, anchorX, anchorY);
            if (remain < bestRemain ||
                (remain == bestRemain && dd < bestDynamic)) {
                bestRemain = remain;
                bestDynamic = dd;
                bestX = x;
                bestY = y;
            }
        }
    }
    if (bestX >= 0) {
        anchorX = bestX;
        anchorY = bestY;
    }
}

// Выбирает точку строя: желаемую (x,y), если она достижима от группы без
// длинного обхода вокруг стен/врагов; иначе — ближайшую к ней достижимую
// клетку на стороне группы. Так отряд не получает слоты за врагом.
void resolveFormationAnchor(const SimState& state, int owner,
                            const std::vector<PlannedMember>& members,
                            int destX, int destY, int& outX, int& outY,
                            bool& outContact, bool ignoreEnemies = false) {
    outX = destX;
    outY = destY;
    outContact = false;
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (w <= 0 || h <= 0 || members.empty()) return;

    long long sx = 0;
    long long sy = 0;
    for (const PlannedMember& m : members) {
        sx += m.cx;
        sy += m.cy;
    }
    PathGrid grid = state.grid;
    if (!ignoreEnemies) {
        for (const UnitState& u : state.units) {
            if (!u.alive || u.inside) continue;
            if (u.owner == owner || u.owner == 2) continue;
            const int ux = u.x / kCellUnits;
            const int uy = u.y / kCellUnits;
            if (ux < 0 || uy < 0 || ux >= w || uy >= h) continue;
            grid.blocked[std::size_t(uy) * std::size_t(w) + std::size_t(ux)] = 1;
        }
    }

    int refX = int(sx / static_cast<long long>(members.size()));
    int refY = int(sy / static_cast<long long>(members.size()));
    if (!grid.free(refX, refY)) {
        bool found = false;
        for (const PlannedMember& m : members) {
            if (grid.free(m.cx, m.cy)) {
                refX = m.cx;
                refY = m.cy;
                found = true;
                break;
            }
        }
        if (!found) return;
    }
    if (refX == destX && refY == destY) return;

    std::vector<int> dist(std::size_t(w) * std::size_t(h), -1);
    std::vector<int> queue;
    const int start = state.grid.pack(refX, refY);
    dist[std::size_t(start)] = 0;
    queue.push_back(start);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = grid.unpackX(cur);
        const int cy = grid.unpackY(cur);
        const int d = dist[std::size_t(cur)];
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!grid.free(cx + dirDx(dir), cy) ||
                 !grid.free(cx, cy + dirDy(dir))))
                continue;
            const int next = grid.pack(nx, ny);
            if (dist[std::size_t(next)] >= 0) continue;
            dist[std::size_t(next)] = d + 1;
            queue.push_back(next);
        }
    }

    auto cheb = [](int x0, int y0, int x1, int y1) {
        const int dx = std::abs(x0 - x1);
        const int dy = std::abs(y0 - y1);
        return dx > dy ? dx : dy;
    };

    // Если кратчайший путь по карте от группы к точке проходит через
    // врага, строй должен остановиться на своей стороне даже в открытом
    // поле, а не обходить его по дуге.
    int goalX = destX;
    int goalY = destY;
    bool destReachable = false;
    std::vector<char> enemyCell(std::size_t(w) * std::size_t(h), 0);
    for (const UnitState& u : state.units) {
        if (!u.alive || u.inside || u.owner == owner || u.owner == 2)
            continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        if (ux >= 0 && uy >= 0 && ux < w && uy < h)
            enemyCell[std::size_t(uy) * std::size_t(w) + std::size_t(ux)] = 1;
    }
    // Враг на/около прямой от группы к точке (в т.ч. в соседней полосе
    // широкого коридора) уже встречает строй: слоты за ним не назначаем.
    bool blockerFound = false;
    if (!ignoreEnemies) {
        const int dx = destX - refX;
        const int dy = destY - refY;
        const int den = dx * dx + dy * dy;
        if (den > 0) {
            long long bestAlong = (1LL << 60);
            for (const UnitState& u : state.units) {
                if (!u.alive || u.inside || u.owner == owner || u.owner == 2)
                    continue;
                const int ex = u.x / kCellUnits;
                const int ey = u.y / kCellUnits;
                const int rx = ex - refX;
                const int ry = ey - refY;
                const long long along = 1LL * rx * dx + 1LL * ry * dy;
                if (along <= 0 || along >= den) continue;
                const long long cross = 1LL * rx * dy - 1LL * ry * dx;
                // Полоса ±2 клетки вокруг направления движения.
                if (cross * cross > 4LL * den) continue;
                if (along < bestAlong) {
                    bestAlong = along;
                    goalX = ex;
                    goalY = ey;
                    blockerFound = true;
                }
            }
        }
    }
    if (!ignoreEnemies && !blockerFound && state.grid.free(destX, destY)) {
        const int total = w * h;
        std::vector<int> parent(std::size_t(total), -1);
        std::vector<int> q;
        const int s = state.grid.pack(refX, refY);
        const int dcell = state.grid.pack(destX, destY);
        parent[std::size_t(s)] = s;
        q.push_back(s);
        std::size_t qh = 0;
        while (qh < q.size() && parent[std::size_t(dcell)] < 0) {
            const int cur = q[qh++];
            const int cx = state.grid.unpackX(cur);
            const int cy = state.grid.unpackY(cur);
            for (int dir = 0; dir < kDirCount; ++dir) {
                const int nx = cx + dirDx(dir);
                const int ny = cy + dirDy(dir);
                if (!state.grid.free(nx, ny)) continue;
                if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                    (!state.grid.free(cx + dirDx(dir), cy) ||
                     !state.grid.free(cx, cy + dirDy(dir))))
                    continue;
                const int next = state.grid.pack(nx, ny);
                if (parent[std::size_t(next)] >= 0) continue;
                parent[std::size_t(next)] = cur;
                q.push_back(next);
            }
        }
        if (parent[std::size_t(dcell)] >= 0) {
            destReachable = true;
            std::vector<int> route;
            for (int cell = dcell;; cell = parent[std::size_t(cell)]) {
                route.push_back(cell);
                if (cell == s) break;
            }
            std::reverse(route.begin(), route.end());
            for (int cell : route) {
                if (!enemyCell[std::size_t(cell)]) continue;
                goalX = state.grid.unpackX(cell);
                goalY = state.grid.unpackY(cell);
                blockerFound = true;
                break;
            }
        }
    }
    if (!blockerFound && destReachable) {
        // Обычный маршрут по карте (в т.ч. длинный обход стены) — якорь
        // остаётся в точке назначения, а не перед препятствием.
        outContact = false;
        int adjustedX = outX;
        int adjustedY = outY;
        adjustAnchorForTemporaryAllies(state, owner, members, refX, refY,
                                       adjustedX, adjustedY);
        outX = adjustedX;
        outY = adjustedY;
        return;
    }
    outContact = blockerFound;

    int bestX = refX;
    int bestY = refY;
    int bestRemain = cheb(refX, refY, goalX, goalY);
    int bestRoute = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int d = dist[std::size_t(y) * std::size_t(w) +
                               std::size_t(x)];
            if (d < 0) continue;
            const int remain = cheb(x, y, goalX, goalY);
            if (remain < bestRemain ||
                (remain == bestRemain && d < bestRoute)) {
                bestRemain = remain;
                bestRoute = d;
                bestX = x;
                bestY = y;
            }
        }
    }
    outX = bestX;
    outY = bestY;
    int adjustedX = outX;
    int adjustedY = outY;
    adjustAnchorForTemporaryAllies(state, owner, members, refX, refY,
                                   adjustedX, adjustedY);
    outX = adjustedX;
    outY = adjustedY;
}

int nextSquadId(const SimState& state) {
    int maxId = 0;
    for (const UnitState& u : state.units)
        if (u.id >= 0 && u.squadId > maxId) maxId = u.squadId;
    return maxId + 1;
}

}  // namespace

bool cellFreeForStop(const SimState& state, int x, int y, int ignore) {
    if (!state.grid.free(x, y)) return false;
    return unitAt(state, x, y, ignore) == nullptr;
}

std::vector<int> formationCells(SimState& state, int x, int y, int owner,
                                int count,
                                const std::vector<int>* members) {
    return collectSquadCells(state, x, y, owner, count, members);
}

SquadRank squadRank(const Content& content, int unitType) {
    const UnitStats* st = content.rules.unit(unitType);
    if (!st) return SquadRank::Support;
    const std::string role = unitRoleName(content, unitType);
    if (role == "worker" || role == "hero") return SquadRank::Support;
    if (st->attackType == "melee") {
        return st->attack > 0 ? SquadRank::Front : SquadRank::Support;
    }
    if (st->attackType == "bow" || st->attackType == "spell" ||
        st->attackType == "siege") {
        // Тип 26 — осадный по attack_type, но с дальностью 1: сильный
        // ближний, а не дальний. Дальнобойные — только с range > 1.
        return st->attackRange > 1 ? SquadRank::Back : SquadRank::Front;
    }
    return SquadRank::Support;
}

int squadFrontStrength(const Content& content, int unitType) {
    const UnitStats* st = content.rules.unit(unitType);
    if (!st) return 0;
    return st->health + st->defense * 25 + st->attack * 10;
}

std::vector<int> planGroupSlots(SimState& state, const Content* content,
                                const std::vector<int>& ids, int x, int y,
                                int* outAnchorX, int* outAnchorY,
                                bool ignoreEnemies) {
    if (outAnchorX) *outAnchorX = x;
    if (outAnchorY) *outAnchorY = y;
    std::vector<int> result(ids.size(), -1);
    if (ids.empty()) return result;

    int owner = -1;
    std::vector<PlannedMember> members;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        UnitState* u = state.findUnit(ids[i]);
        if (!u || !u->alive || u->inside) continue;
        if (owner < 0) owner = u->owner;
        if (u->owner != owner) continue;
        PlannedMember m;
        m.index = i;
        m.id = u->id;
        m.cx = u->x / kCellUnits;
        m.cy = u->y / kCellUnits;
        m.rank = content ? squadRank(*content, u->type) : SquadRank::Support;
        m.strength = content ? squadFrontStrength(*content, u->type) : 0;
        members.push_back(m);
    }
    if (members.empty() || owner < 0) return result;

    int anchorX = x;
    int anchorY = y;
    bool contact = false;
    resolveFormationAnchor(state, owner, members, x, y, anchorX, anchorY,
                           contact, ignoreEnemies);
    if (outAnchorX) *outAnchorX = anchorX;
    if (outAnchorY) *outAnchorY = anchorY;

    // Берём запас мест: часть кандидатов может отсечься врагом/стеной.
    std::vector<int> cells =
        collectSquadCells(state, anchorX, anchorY, owner,
                          int(members.size()) * 2 + 4, &ids);
    if (cells.empty()) return result;

    int fx = 1;
    int fy = 0;
    formationForward(state, owner, anchorX, anchorY, members, fx, fy,
                     ignoreEnemies);

    // Если враг близко, не назначаем места впереди него: formation-отряд
    // останавливается на своей стороне, а не обходит цель.
    if (!ignoreEnemies) {
        int ex = -1;
        int ey = -1;
        int bestE = 1 << 30;
        for (const UnitState& u : state.units) {
            if (!u.alive || u.inside || u.owner == owner || u.owner == 2)
                continue;
            const int ux = u.x / kCellUnits;
            const int uy = u.y / kCellUnits;
            const int d = chebDist(ux, uy, anchorX, anchorY);
            if (d < bestE) {
                bestE = d;
                ex = ux;
                ey = uy;
            }
        }
        if (ex >= 0 && bestE <= 12) {
            const std::vector<int> filtered = [&]() {
                std::vector<int> out;
                out.reserve(cells.size());
                int vx = fx;
                int vy = fy;
                if (vx == 0 && vy == 0) {
                    vx = ex - anchorX;
                    vy = ey - anchorY;
                }
                for (int cell : cells) {
                    const int cx = state.grid.unpackX(cell);
                    const int cy = state.grid.unpackY(cell);
                    if ((cx - ex) * vx + (cy - ey) * vy > 0) continue;
                    out.push_back(cell);
                }
                return out;
            }();
            if (!filtered.empty()) cells = filtered;
        }
    }
    if (cells.size() > members.size()) cells.resize(members.size());

    // Кандидаты сортируются по проекции на направление фронта: впереди —
    // те, что ближе к врагу/направлению движения. При равенстве сохраняем
    // порядок BFS (ближайшие к точке раньше).
    std::vector<int> ordered = cells;
    std::stable_sort(ordered.begin(), ordered.end(), [&](int a, int b) {
        const int aa = slotAlong(state, a, anchorX, anchorY, fx, fy);
        const int bb = slotAlong(state, b, anchorX, anchorY, fx, fy);
        if (aa != bb) return aa > bb;
        const int ax = state.grid.unpackX(a);
        const int ay = state.grid.unpackY(a);
        const int bx = state.grid.unpackX(b);
        const int by = state.grid.unpackY(b);
        const int la = -(ax - anchorX) * fy + (ay - anchorY) * fx;
        const int lb = -(bx - anchorX) * fy + (by - anchorY) * fx;
        return la < lb;
    });

    int frontCount = 0;
    int supportCount = 0;
    int backCount = 0;
    for (const PlannedMember& m : members) {
        if (m.rank == SquadRank::Front) ++frontCount;
        else if (m.rank == SquadRank::Back) ++backCount;
        else ++supportCount;
    }

    std::vector<int> frontSlots;
    std::vector<int> supportSlots;
    std::vector<int> backSlots;
    std::size_t pos = 0;
    auto take = [&](std::vector<int>& dst, int need) {
        for (int i = 0; i < need && pos < ordered.size(); ++i)
            dst.push_back(ordered[pos++]);
    };
    take(frontSlots, frontCount);
    take(supportSlots, supportCount);
    take(backSlots, backCount);

    std::vector<PlannedMember*> frontMembers;
    std::vector<PlannedMember*> supportMembers;
    std::vector<PlannedMember*> backMembers;
    for (PlannedMember& m : members) {
        if (m.rank == SquadRank::Front) frontMembers.push_back(&m);
        else if (m.rank == SquadRank::Back) backMembers.push_back(&m);
        else supportMembers.push_back(&m);
    }

    // Места одного ранга раздаём в порядке вдоль фронта: передний по ходу
    // не меняется местами с задним и не упирается в уже остановившегося
    // товарища. При равной проекции (одна шеренга) главнее сила/номер.
    auto byAlong = [&](const PlannedMember* a, const PlannedMember* b) {
        const int aa = (a->cx - anchorX) * fx + (a->cy - anchorY) * fy;
        const int bb = (b->cx - anchorX) * fx + (b->cy - anchorY) * fy;
        if (aa != bb) return aa > bb;
        const int la = -(a->cx - anchorX) * fy + (a->cy - anchorY) * fx;
        const int lb = -(b->cx - anchorX) * fy + (b->cy - anchorY) * fx;
        if (la != lb) return la < lb;
        if (a->strength != b->strength) return a->strength > b->strength;
        return a->index < b->index;
    };
    std::sort(frontMembers.begin(), frontMembers.end(), byAlong);
    std::sort(supportMembers.begin(), supportMembers.end(), byAlong);
    std::sort(backMembers.begin(), backMembers.end(), byAlong);
    auto assignInOrder = [&](const std::vector<PlannedMember*>& ms,
                             const std::vector<int>& slots) {
        const std::size_t n = std::min(ms.size(), slots.size());
        for (std::size_t i = 0; i < n; ++i)
            result[ms[i]->index] = slots[i];
    };
    assignInOrder(frontMembers, frontSlots);
    assignInOrder(supportMembers, supportSlots);
    assignInOrder(backMembers, backSlots);
    return result;
}

namespace {

// Слоты вокруг здания: передние — вплотную к footprint, задние — в пределах
// своей дальности. Диагональные углы входят в кандидаты: дистанция до здания
// считается по клеткам footprint, как и в updateBuildingAttacks.
std::vector<int> planGroupBuildingSlots(
    SimState& state, const Content& content, const std::vector<int>& ids,
    int buildingId, int* outAnchorX, int* outAnchorY) {
    std::vector<int> result(ids.size(), -1);
    const BuildingState* target = state.findBuilding(buildingId);
    if (!target || !target->alive) return result;
    if (outAnchorX) *outAnchorX = target->cx;
    if (outAnchorY) *outAnchorY = target->cy;
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (ids.empty() || w <= 0 || h <= 0) return result;

    struct BuildingMember {
        std::size_t index = 0;
        int id = -1;
        int cx = 0;
        int cy = 0;
        int range = 1;
        SquadRank rank = SquadRank::Support;
    };
    std::vector<BuildingMember> members;
    int owner = -1;
    int maxRange = 1;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        UnitState* u = state.findUnit(ids[i]);
        if (!u || !u->alive || u->inside) continue;
        if (owner < 0) owner = u->owner;
        if (u->owner != owner) continue;
        BuildingMember m;
        m.index = i;
        m.id = u->id;
        m.cx = u->x / kCellUnits;
        m.cy = u->y / kCellUnits;
        m.range = std::max(1, attackRangeCells(content, u->type));
        m.rank = squadRank(content, u->type);
        maxRange = std::max(maxRange, m.range);
        members.push_back(m);
    }
    if (members.empty() || owner < 0) return result;
    state.rebuildOccupancy();
    std::vector<char> flags =
        memberFlags(state, &ids);

    const int x0 = target->cx - 1;
    const int y0 = target->cy - 1;
    const int x1 = (target->size >= 3) ? (target->cx + 1) : target->cx;
    const int y1 = (target->size >= 3) ? (target->cy + 1) : target->cy;
    auto buildingDist = [&](int x, int y) {
        const int dx = (x < x0) ? (x0 - x) : (x > x1 ? (x - x1) : 0);
        const int dy = (y < y0) ? (y0 - y) : (y > y1 ? (y - y1) : 0);
        return std::max(dx, dy);
    };
    auto insideFootprint = [&](int x, int y) {
        return x >= x0 && x <= x1 && y >= y0 && y <= y1;
    };

    // Достижимость от центра отряда по статической карте. Иначе дальняя
    // сторона здания за стеной получит слоты, к которым нет пути.
    int refX = 0;
    int refY = 0;
    int sumX = 0;
    int sumY = 0;
    for (const BuildingMember& m : members) {
        sumX += m.cx;
        sumY += m.cy;
    }
    refX = sumX / int(members.size());
    refY = sumY / int(members.size());
    if (!state.grid.free(refX, refY)) {
        refX = members.front().cx;
        refY = members.front().cy;
    }
    std::vector<int> reach(std::size_t(w) * std::size_t(h), -1);
    if (state.grid.free(refX, refY)) {
        const int start = state.grid.pack(refX, refY);
        reach[std::size_t(start)] = 0;
        std::vector<int> queue;
        queue.push_back(start);
        std::size_t head = 0;
        while (head < queue.size()) {
            const int cur = queue[head++];
            const int cx = state.grid.unpackX(cur);
            const int cy = state.grid.unpackY(cur);
            const int d = reach[std::size_t(cur)];
            for (int dir = 0; dir < kDirCount; ++dir) {
                const int nx = cx + dirDx(dir);
                const int ny = cy + dirDy(dir);
                if (!state.grid.free(nx, ny)) continue;
                if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                    (!state.grid.free(cx + dirDx(dir), cy) ||
                     !state.grid.free(cx, cy + dirDy(dir))))
                    continue;
                const int next = state.grid.pack(nx, ny);
                if (reach[std::size_t(next)] >= 0) continue;
                reach[std::size_t(next)] = d + 1;
                queue.push_back(next);
            }
        }
    }

    struct Candidate {
        int cell = -1;
        int x = 0;
        int y = 0;
        int bdist = 0;
        bool used = false;
    };
    std::vector<Candidate> candidates;
    const int minX = std::max(0, x0 - maxRange);
    const int maxX = std::min(w - 1, x1 + maxRange);
    const int minY = std::max(0, y0 - maxRange);
    const int maxY = std::min(h - 1, y1 + maxRange);
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            if (insideFootprint(x, y)) continue;
            if (!state.grid.free(x, y)) continue;
            if (cellHasForbiddenUnit(state, x, y, owner, flags)) continue;
            const int idx = y * w + x;
            if (reach[std::size_t(idx)] < 0) continue;
            Candidate c;
            c.cell = state.grid.pack(x, y);
            c.x = x;
            c.y = y;
            c.bdist = buildingDist(x, y);
            candidates.push_back(c);
        }
    }
    if (candidates.empty()) return result;

    std::vector<BuildingMember*> front;
    std::vector<BuildingMember*> support;
    std::vector<BuildingMember*> back;
    for (BuildingMember& m : members) {
        if (m.rank == SquadRank::Front) front.push_back(&m);
        else if (m.rank == SquadRank::Back) back.push_back(&m);
        else support.push_back(&m);
    }
    auto assignRank = [&](const std::vector<BuildingMember*>& ms) {
        for (BuildingMember* m : ms) {
            int best = -1;
            int bestScore = 1 << 30;
            for (std::size_t ci = 0; ci < candidates.size(); ++ci) {
                const Candidate& c = candidates[ci];
                if (c.used) continue;
                if (c.bdist < 1 || c.bdist > m->range) continue;
                // Задним не отдаём кольцо вплотную к стене, пока есть места
                // во второй линии: иначе лучники встанут перед пехотой.
                const bool frontRing = c.bdist == 1;
                int score = chebDist(m->cx, m->cy, c.x, c.y);
                if (m->rank == SquadRank::Back && frontRing && m->range > 1)
                    score += 1000;
                if (score < bestScore) {
                    bestScore = score;
                    best = int(ci);
                }
            }
            if (best >= 0) {
                candidates[std::size_t(best)].used = true;
                result[m->index] = candidates[std::size_t(best)].cell;
            }
        }
    };
    assignRank(front);
    assignRank(support);
    assignRank(back);

    // Если вокруг здания не хватило места для части отряда, берём обычный
    // компактный план — лучше подойти к зданию, чем оставить слот пустым.
    bool missing = false;
    for (int slot : result)
        if (slot < 0) missing = true;
    if (missing) {
        std::vector<int> fallback =
            planGroupSlots(state, &content, ids, target->cx, target->cy,
                           nullptr, nullptr);
        for (std::size_t i = 0; i < result.size(); ++i)
            if (result[i] < 0 && i < fallback.size()) result[i] = fallback[i];
    }
    return result;
}

int orderGroupMoveImpl(SimState& state, const Content* content,
                       const std::vector<int>& ids, int x, int y) {
    if (ids.empty()) return 0;
    const int squad = nextSquadId(state);
    // Новый групповой приказ всегда сильнее старой фиксации formation:
    // снимаем её у всех выбранных, даже если новый слот не найдётся.
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = false;
        u->squadId = -1;
        u->formationHold = false;
        u->targetId = -1;
        u->autoTarget = false;
        u->stuckTicks = 0;
        u->timer = 0;
        u->formationAnchorX = -1;
        u->formationAnchorY = -1;
        u->formationSlotX = -1;
        u->formationSlotY = -1;
        u->formationTargetId = -1;
        clearGroupAttackOrder(*u);
        u->targetReachTargetId = -1;
        u->targetReachState = 0;
    }
    int anchorX = x;
    int anchorY = y;
    bool anyAlive = false;
    bool allMoveOnly = true;
    for (int id : ids) {
        const UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        anyAlive = true;
        if (u->stance != UnitStance::MoveOnly) allMoveOnly = false;
    }
    const std::vector<int> slots =
        planGroupSlots(state, content, ids, x, y, &anchorX, &anchorY,
                       anyAlive && allMoveOnly);
    int given = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (slots[i] < 0) continue;
        UnitState* u = state.findUnit(ids[i]);
        if (!u || !u->alive) continue;
        const int px = state.grid.unpackX(slots[i]);
        const int py = state.grid.unpackY(slots[i]);
        // На этапе выдачи приказа все члены отряда считаются проходимыми:
        // иначе плотная колонна не найдёт путь с задних клеток.
        if (moveOrderInternal(state, ids[i], px, py, false, true, &ids)) {
            if (UnitState* moved = state.findUnit(ids[i])) {
                moved->groupMove = true;
                moved->squadId = squad;
                moved->formationHold = (moved->action == UnitAction::Idle);
                moved->targetId = -1;
                moved->autoTarget = false;
                moved->formationAnchorX = anchorX;
                moved->formationAnchorY = anchorY;
                moved->formationSlotX = px;
                moved->formationSlotY = py;
                moved->formationTargetId = -1;
                moved->targetReachTargetId = -1;
                ++given;
            }
        }
    }
    return given;
}

int orderGroupAttackImpl(SimState& state, const Content* content,
                         const std::vector<int>& ids, int targetId,
                         bool force) {
    // Явная групповая атака больше не раздаёт слоты: игрок указал цель,
    // и каждый боец идёт к ней обычным боевым порядком. Строй остаётся
    // для приказов движения и удержания позиции, но не запрещает атаку.
    if (ids.empty()) return 0;
    if (!content) {
        int given = 0;
        for (int id : ids)
            if (orderAttack(state, id, targetId, force, false, false))
                ++given;
        return given;
    }
    int given = 0;
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        const bool repeated = u->groupAttackActive;
        const bool melee = attackRangeCells(*content, u->type) <= 1;
        const UnitState* current =
            u->targetId >= 0 ? state.findUnit(u->targetId) : nullptr;
        const int range = std::max(1, attackRangeCells(*content, u->type));
        const bool inCombat =
            melee && !repeated && current && current->alive &&
            !current->inside &&
            std::max(std::abs(u->x / kCellUnits -
                              current->x / kCellUnits),
                     std::abs(u->y / kCellUnits -
                              current->y / kCellUnits)) <= range;
        if (inCombat) {
            // Исключение: уже дерущийся мечник сначала добивает текущую
            // цель. Приоритетную цель запоминаем и пойдём к ней после боя.
            u->groupMove = false;
            u->squadId = -1;
            u->formationHold = false;
            u->formationAnchorX = -1;
            u->formationAnchorY = -1;
            u->formationSlotX = -1;
            u->formationSlotY = -1;
            u->autoTarget = false;
            u->formationTargetId = targetId;
            u->groupAttackActive = true;
            u->groupAttackAtPoint = false;
            u->groupAttackMoveX = -1;
            u->groupAttackMoveY = -1;
            u->groupAttackMoveTargetId = -1;
            u->groupAttackMoveTargetX = -1;
            u->groupAttackMoveTargetY = -1;
            u->groupAttackMoveTick = -1000000;
            u->targetReachTargetId = -1;
            u->targetReachState = 0;
            ++given;
            continue;
        }
        const bool alreadyAtTarget =
            current && current->alive && !current->inside &&
            current->id == targetId &&
            std::max(std::abs(u->x / kCellUnits -
                              current->x / kCellUnits),
                     std::abs(u->y / kCellUnits -
                              current->y / kCellUnits)) <= range;
        if (!orderAttack(state, id, targetId, force, false, false))
            continue;
        UnitState* now = state.findUnit(id);
        if (!now) continue;
        now->formationTargetId = targetId;
        now->groupAttackActive = true;
        now->groupAttackAtPoint = false;
        now->groupAttackMoveX = -1;
        now->groupAttackMoveY = -1;
        now->groupAttackMoveTargetId = -1;
        now->groupAttackMoveTargetX = -1;
        now->groupAttackMoveTargetY = -1;
        now->groupAttackMoveTick = -1000000;
        now->targetReachTargetId = -1;
        now->targetReachState = 0;
        // Новый/повторный приказ начинает подход заново, но если боец уже
        // бьёт именно эту цель, фазу удара не обнуляем: иначе спам кликов
        // по одной цели останавливал бы удары.
        if (!alreadyAtTarget) {
            now->path.clear();
            now->pathIndex = 0;
            now->targetX = -1;
            now->targetY = -1;
            now->attackPhase = 0;
            now->attackTicksLeft = 0;
            now->action = UnitAction::Idle;
        }
        now->timer = 0;
        now->stuckTicks = 0;
        ++given;
    }
    return given;
}

int orderGroupAttackBuildingImpl(SimState& state, const Content* content,
                                 const std::vector<int>& ids, int buildingId) {
    if (ids.empty()) return 0;
    const int squad = nextSquadId(state);
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = false;
        u->squadId = -1;
        u->formationHold = false;
        u->formationAnchorX = -1;
        u->formationAnchorY = -1;
        u->formationSlotX = -1;
        u->formationSlotY = -1;
        u->formationTargetId = -1;
        clearGroupAttackOrder(*u);
        u->targetReachTargetId = -1;
        u->targetReachState = 0;
        u->stuckTicks = 0;
        u->timer = 0;
    }
    int anchorX = -1;
    int anchorY = -1;
    std::vector<int> slots;
    if (content) {
        if (const BuildingState* target = state.findBuilding(buildingId))
            slots = planGroupBuildingSlots(state, *content, ids, target->id,
                                           &anchorX, &anchorY);
    }
    int given = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const int id = ids[i];
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        if (!orderAttackBuilding(state, id, buildingId, true)) continue;
        UnitState* now = state.findUnit(id);
        if (!now) continue;
        now->groupMove = true;
        now->squadId = squad;
        now->formationHold = (content != nullptr);
        if (content && i < slots.size() && slots[i] >= 0) {
            const int sx = state.grid.unpackX(slots[i]);
            const int sy = state.grid.unpackY(slots[i]);
            now->formationAnchorX = anchorX;
            now->formationAnchorY = anchorY;
            now->formationSlotX = sx;
            now->formationSlotY = sy;
            if (now->x / kCellUnits != sx || now->y / kCellUnits != sy) {
                moveOrderInternal(state, id, sx, sy, false, true, &ids);
                if (UnitState* moved = state.findUnit(id)) {
                    moved->groupMove = true;
                    moved->squadId = squad;
                    moved->formationHold = (content != nullptr);
                    moved->formationAnchorX = anchorX;
                    moved->formationAnchorY = anchorY;
                    moved->formationSlotX = sx;
                    moved->formationSlotY = sy;
                    moved->targetId = -1;
                    moved->targetBuildingId = buildingId;
                }
            } else {
                now->formationHold = true;
            }
        }
        ++given;
    }
    return given;
}

}  // namespace

int orderGroupMove(SimState& state, const Content& content,
                   const std::vector<int>& ids, int x, int y) {
    return orderGroupMoveImpl(state, &content, ids, x, y);
}

int orderGroupMove(SimState& state, const std::vector<int>& ids, int x, int y) {
    return orderGroupMoveImpl(state, nullptr, ids, x, y);
}

int orderGroupAttack(SimState& state, const std::vector<int>& ids,
                     int targetId, bool force) {
    return orderGroupAttackImpl(state, nullptr, ids, targetId, force);
}

int orderGroupAttack(SimState& state, const Content& content,
                     const std::vector<int>& ids, int targetId, bool force) {
    return orderGroupAttackImpl(state, &content, ids, targetId, force);
}

int orderGroupAttackBuilding(SimState& state, const std::vector<int>& ids,
                             int buildingId) {
    return orderGroupAttackBuildingImpl(state, nullptr, ids, buildingId);
}

int orderGroupAttackBuilding(SimState& state, const Content& content,
                             const std::vector<int>& ids, int buildingId) {
    return orderGroupAttackBuildingImpl(state, &content, ids, buildingId);
}

void updateFormationSquads(SimState& state, const Content& content) {
    // Сначала собираем id отрядов, в которых есть погибшие, ещё не
    // вычищенные из formation-состояния.
    std::vector<int> squads;
    for (const UnitState& u : state.units) {
        if (u.alive || u.squadId < 0) continue;
        if (std::find(squads.begin(), squads.end(), u.squadId) ==
            squads.end())
            squads.push_back(u.squadId);
    }
    for (int squad : squads) {
        std::vector<int> aliveIds;
        int owner = -1;
        int centerX = 0;
        int centerY = 0;
        for (const UnitState& u : state.units) {
            if (u.squadId != squad) continue;
            if (u.alive) {
                if (owner < 0) owner = u.owner;
                aliveIds.push_back(u.id);
                centerX += u.x / kCellUnits;
                centerY += u.y / kCellUnits;
            }
        }
        if (aliveIds.empty()) {
            for (UnitState& u : state.units)
                if (u.squadId == squad) {
                    u.squadId = -1;
                    u.groupMove = false;
                    u.formationHold = false;
                    u.formationAnchorX = -1;
                    u.formationAnchorY = -1;
                    u.formationSlotX = -1;
                    u.formationSlotY = -1;
                    u.formationTargetId = -1;
                }
            continue;
        }
        bool hasDead = false;
        for (const UnitState& u : state.units)
            if (u.squadId == squad && !u.alive) hasDead = true;
        if (!hasDead) continue;

        centerX /= int(aliveIds.size());
        centerY /= int(aliveIds.size());
        // Якорь — последняя точка движения/контакта отряда. Если её нет
        // (старый сейв/особый случай), ищем переднюю клетку у врага.
        int anchorX = -1;
        int anchorY = -1;
        for (const UnitState& u : state.units) {
            if (u.squadId == squad && u.formationAnchorX >= 0 &&
                u.formationAnchorY >= 0) {
                anchorX = u.formationAnchorX;
                anchorY = u.formationAnchorY;
                break;
            }
        }
        if (anchorX < 0) {
            int enemyX = -1;
            int enemyY = -1;
            int enemyBest = 1 << 30;
            for (const UnitState& u : state.units) {
                if (!u.alive || u.inside || u.owner == owner || u.owner == 2)
                    continue;
                const int ex = u.x / kCellUnits;
                const int ey = u.y / kCellUnits;
                const int d = chebDist(ex, ey, centerX, centerY);
                if (d < enemyBest) {
                    enemyBest = d;
                    enemyX = ex;
                    enemyY = ey;
                }
            }
            if (enemyX < 0) {
                for (UnitState& u : state.units)
                    if (u.squadId == squad && !u.alive) {
                        u.squadId = -1;
                        u.groupMove = false;
                        u.formationHold = false;
                        u.formationAnchorX = -1;
                        u.formationAnchorY = -1;
                        u.formationSlotX = -1;
                        u.formationSlotY = -1;
                        u.formationTargetId = -1;
                    }
                continue;
            }
            anchorX = centerX;
            anchorY = centerY;
            int anchorBest = 1 << 30;
            for (const UnitState& u : state.units) {
                if (u.squadId != squad) continue;
                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                const int d = chebDist(ux, uy, enemyX, enemyY);
                if (d < anchorBest) {
                    anchorBest = d;
                    anchorX = ux;
                    anchorY = uy;
                }
            }
        }

        int newAnchorX = anchorX;
        int newAnchorY = anchorY;
        const std::vector<int> slots = planGroupSlots(
            state, &content, aliveIds, anchorX, anchorY, &newAnchorX,
            &newAnchorY);
        anchorX = newAnchorX;
        anchorY = newAnchorY;
        for (std::size_t i = 0; i < aliveIds.size(); ++i) {
            if (slots[i] < 0) continue;
            UnitState* u = state.findUnit(aliveIds[i]);
            if (!u || !u->alive) continue;
            const int sx = state.grid.unpackX(slots[i]);
            const int sy = state.grid.unpackY(slots[i]);
            const int cx = u->x / kCellUnits;
            const int cy = u->y / kCellUnits;
            const UnitState* currentTarget =
                u->targetId >= 0 ? state.findUnit(u->targetId) : nullptr;
            const bool keepTarget =
                currentTarget && currentTarget->alive &&
                !currentTarget->inside;
            const int targetRange =
                std::max(1, attackRangeCells(content, u->type));
            const bool targetInRange =
                keepTarget &&
                std::max(
                    std::abs(cx - currentTarget->x / kCellUnits),
                    std::abs(cy - currentTarget->y / kCellUnits)) <=
                    targetRange;
            // Сохраняем цель только у бойца, который реально дерётся
            // (атакует цель в радиусе оружия). У остальных сброс цели
            // нужен, чтобы пересборка слотов не застревала в узком
            // проходе на ветке «упёрся в союзника».
            const bool preserveTargets =
                keepTarget && u->action == UnitAction::Attack &&
                targetInRange && cx == sx && cy == sy;
            const int savedTargetId =
                preserveTargets && keepTarget ? u->targetId : -1;
            const UnitState* formationTarget =
                u->formationTargetId >= 0
                    ? state.findUnit(u->formationTargetId)
                    : nullptr;
            const bool keepFormationTarget =
                formationTarget && formationTarget->alive &&
                !formationTarget->inside;
            const int savedFormationTargetId =
                preserveTargets && keepFormationTarget
                    ? u->formationTargetId
                    : -1;
            const bool savedAutoTarget =
                preserveTargets && keepTarget && u->autoTarget;
            u->groupMove = true;
            u->squadId = squad;
            u->formationHold = true;
            u->formationAnchorX = anchorX;
            u->formationAnchorY = anchorY;
            u->formationSlotX = sx;
            u->formationSlotY = sy;
            u->targetId = savedTargetId;
            u->formationTargetId = savedFormationTargetId;
            u->autoTarget = savedAutoTarget;
            if (cx != sx || cy != sy) {
                moveOrderInternal(state, u->id, sx, sy, false, true,
                                  &aliveIds);
                if (UnitState* now = state.findUnit(u->id)) {
                    now->groupMove = true;
                    now->squadId = squad;
                    now->formationHold = true;
                    now->formationAnchorX = anchorX;
                    now->formationAnchorY = anchorY;
                    now->formationSlotX = sx;
                    now->formationSlotY = sy;
                    // Пересборка слотов не должна прерывать уже начатый
                    // бой: у остающегося в слоте бойца targetId/формационная
                    // цель сохраняются. Идущий в новый слот цель сбрасывает,
                    // чтобы не застревать в узком проходе на полпути.
                    now->targetId = savedTargetId;
                    now->formationTargetId = savedFormationTargetId;
                    now->autoTarget = savedAutoTarget;
                }
            }
        }
        for (UnitState& u : state.units)
            if (u.squadId == squad && !u.alive) {
                u.squadId = -1;
                u.groupMove = false;
                u.formationHold = false;
                u.formationAnchorX = -1;
                u.formationAnchorY = -1;
                u.formationSlotX = -1;
                u.formationSlotY = -1;
                u.formationTargetId = -1;
            }
    }
}

}  // namespace br
