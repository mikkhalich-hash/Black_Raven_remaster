// core/group — групповые приказы игрока: реализация.
//
// Подробное описание — в core/group.h. Строя и рангов нет: каждому
// участнику назначается своя свободная клетка остановки около точки
// приказа, а groupMove/squadId помечают принадлежность к одной группе.
#include "core/group.h"

#include <algorithm>
#include <vector>

#include "core/sim_internal.h"

namespace br {

namespace {

// Следующий свободный номер группы приказов.
int nextSquadId(const SimState& state) {
    int maxId = 0;
    for (const UnitState& u : state.units)
        if (u.id >= 0 && u.squadId > maxId) maxId = u.squadId;
    return maxId + 1;
}

void resetGroupOrderWait(UnitState& u) {
    u.groupOrderWait = 0;
    u.groupOrderWaitX = -1;
    u.groupOrderWaitY = -1;
    u.groupOrderWaiting = false;
}

// Помечает выделенных участниками новой группы и сбрасывает старое
// состояние приказа. Возвращает номер группы.
int beginGroupOrderImpl(SimState& state, const std::vector<int>& ids) {
    const int squad = nextSquadId(state);
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = true;
        u->squadId = squad;
        u->groupTargetId = -1;
        u->groupSlotX = -1;
        u->groupSlotY = -1;
        u->groupBlockedTicks = 0;
        resetGroupOrderWait(*u);
        u->stuckTicks = 0;
        u->timer = 0;
    }
    return squad;
}

// Клетка занята кем-то извне группы (врагом или посторонним союзником)?
bool cellHasForbiddenUnit(const SimState& state, int x, int y, int owner,
                          const std::vector<char>& member) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside) continue;
        const bool inGroup =
            u.id >= 0 && std::size_t(u.id) < member.size() &&
            member[std::size_t(u.id)] != 0;
        if (u.owner != owner || !inGroup) return true;
    }
    return false;
}

// Сетка планирования для участника группы: свои участники и идущие
// союзники проходимы, остальные юниты — препятствия.
PathGrid groupPlanningGrid(const SimState& state, const UnitState& unit,
                           const std::vector<char>& member) {
    PathGrid grid = state.grid;
    const int sx = cellOf(unit.x);
    const int sy = cellOf(unit.y);
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == unit.id) continue;
        bool passable = other.action == UnitAction::Move;
        if (!passable && other.id >= 0 &&
            std::size_t(other.id) < member.size() &&
            member[std::size_t(other.id)])
            passable = true;
        const bool ally = (other.owner == unit.owner);
        if (ally && passable) continue;
        const int ox = cellOf(other.x);
        const int oy = cellOf(other.y);
        if (ox < 0 || oy < 0 || ox >= grid.width || oy >= grid.height)
            continue;
        if (ally) grid.blockAlly(ox, oy);
        else grid.blockHard(ox, oy);
    }
    if (grid.free(sx, sy))
        grid.blocked[std::size_t(sy) * std::size_t(grid.width) +
                     std::size_t(sx)] = 0;
    return grid;
}

std::vector<int> bfsDistances(const PathGrid& grid, int sx, int sy) {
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
                (!grid.cornerPassable(cx + dirDx(dir), cy) ||
                 !grid.cornerPassable(cx, cy + dirDy(dir))))
                continue;
            const int next = grid.pack(nx, ny);
            if (dist[std::size_t(next)] >= 0) continue;
            dist[std::size_t(next)] = d + 1;
            queue.push_back(next);
        }
    }
    return dist;
}

struct StopMember {
    int index = 0;
    int id = -1;
    int cx = 0;
    int cy = 0;
};

// Планирует каждому выбранному юниту свою клетку остановки около точки
// приказа. Без ролей, якорей и удержания строя: просто ближайшие свободные
// клетки, достижимые участником, чтобы после остановки они не сходились в
// одну клетку. Если точка недостижима, берётся ближайшая достижимая клетка
// к ней.
std::vector<int> planGroupStopCells(SimState& state, const std::vector<int>& ids,
                                    int tx, int ty) {
    std::vector<int> result(ids.size(), -1);
    if (ids.empty() || state.grid.width <= 0 || state.grid.height <= 0)
        return result;
    state.rebuildOccupancy();

    std::vector<char> member(
        state.nextUnitId > 0 ? std::size_t(state.nextUnitId) : 0, 0);
    for (int id : ids)
        if (id >= 0 && std::size_t(id) < member.size()) member[std::size_t(id)] = 1;

    std::vector<StopMember> members;
    int owner = -1;
    long long centerX = 0;
    long long centerY = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const UnitState* u = state.findUnit(ids[i]);
        if (!u || !u->alive || u->inside) continue;
        if (owner < 0) owner = u->owner;
        if (u->owner != owner) continue;
        StopMember m;
        m.index = int(i);
        m.id = u->id;
        m.cx = cellOf(u->x);
        m.cy = cellOf(u->y);
        members.push_back(m);
        centerX += m.cx;
        centerY += m.cy;
    }
    if (members.empty() || owner < 0) return result;
    std::vector<int> memberIndexById(member.size(), -1);
    for (std::size_t i = 0; i < members.size(); ++i) {
        const int id = members[i].id;
        if (id >= 0 && std::size_t(id) < memberIndexById.size())
            memberIndexById[std::size_t(id)] = int(i);
    }
    auto memberAtCell = [&](int cx, int cy) -> int {
        for (int idx = state.firstUnitAtCell(cx, cy); idx >= 0;
             idx = state.nextUnitInCell(idx)) {
            const UnitState& u = state.units[std::size_t(idx)];
            if (!u.alive || u.inside || u.id < 0 ||
                std::size_t(u.id) >= memberIndexById.size())
                continue;
            const int m = memberIndexById[std::size_t(u.id)];
            if (m >= 0) return m;
        }
        return -1;
    };
    const int groupX = int(centerX / int(members.size()));
    const int groupY = int(centerY / int(members.size()));

    const int w = state.grid.width;
    const int h = state.grid.height;
    auto usable = [&](int cx, int cy) {
        return state.grid.free(cx, cy) &&
               !cellHasForbiddenUnit(state, cx, cy, owner, member);
    };

    int seedX = tx;
    int seedY = ty;
    if (!usable(seedX, seedY)) {
        bool found = false;
        const int maxR = std::max(w, h);
        int bestScore = 1 << 30;
        for (int r = 0; r <= maxR && !found; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                    const int nx = tx + dx;
                    const int ny = ty + dy;
                    if (!usable(nx, ny)) continue;
                    const int score = std::abs(nx - groupX) +
                                      std::abs(ny - groupY);
                    if (score < bestScore) {
                        bestScore = score;
                        seedX = nx;
                        seedY = ny;
                        found = true;
                    }
                }
            }
        }
        if (!found) return result;
    }

    // Кандидаты в порядке BFS от точки приказа (ближайшие по маршруту).
    std::vector<int> candidates;
    std::vector<char> visited(std::size_t(w) * std::size_t(h), 0);
    const int seed = state.grid.pack(seedX, seedY);
    visited[std::size_t(seed)] = 1;
    std::vector<int> queue;
    queue.push_back(seed);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = state.grid.unpackX(cur);
        const int cy = state.grid.unpackY(cur);
        if (cellHasForbiddenUnit(state, cx, cy, owner, member)) continue;
        candidates.push_back(cur);
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!state.grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!state.grid.free(cx + dirDx(dir), cy) ||
                 !state.grid.free(cx, cy + dirDy(dir))))
                continue;
            const int next = state.grid.pack(nx, ny);
            if (visited[std::size_t(next)]) continue;
            visited[std::size_t(next)] = 1;
            queue.push_back(next);
        }
    }
    if (candidates.empty()) return result;

    // Достижимость кандидатов каждым участником.
    std::vector<std::vector<int>> dist(members.size());
    for (std::size_t i = 0; i < members.size(); ++i) {
        const UnitState* u = state.findUnit(members[i].id);
        const PathGrid grid = groupPlanningGrid(state, *u, member);
        dist[i] = bfsDistances(grid, members[i].cx, members[i].cy);
    }

    // Раздаём ближайшие к точке клетки: каждую получает ближайший
    // (по маршруту) ещё не назначенный участник.
    std::vector<char> assigned(members.size(), 0);
    std::vector<char> taken(std::size_t(w) * std::size_t(h), 0);
    std::size_t assignedCount = 0;
    for (int cell : candidates) {
        if (assignedCount >= members.size()) break;
        const std::size_t cellIdx = std::size_t(cell);
        if (taken[cellIdx]) continue;
        const int cx = state.grid.unpackX(cell);
        const int cy = state.grid.unpackY(cell);
        const int occupant = memberAtCell(cx, cy);
        if (occupant >= 0) {
            // Клетку, где уже стоит участник группы, отдаём только ему;
            // иначе двое придут в одну клетку и один остановится рядом.
            if (assigned[std::size_t(occupant)]) continue;
            taken[cellIdx] = 1;
            assigned[std::size_t(occupant)] = 1;
            result[members[std::size_t(occupant)].index] = cell;
            ++assignedCount;
            continue;
        }
        int best = -1;
        int bestDist = 1 << 30;
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (assigned[i]) continue;
            const int d = dist[i][cellIdx];
            if (d < 0) continue;
            if (best < 0 || d < bestDist ||
                (d == bestDist && members[i].id < members[best].id)) {
                bestDist = d;
                best = int(i);
            }
        }
        if (best < 0) continue;
        taken[cellIdx] = 1;
        assigned[std::size_t(best)] = 1;
        result[members[std::size_t(best)].index] = cell;
        ++assignedCount;
    }

    // Если участнику не досталось клетки из компоненты точки приказа,
    // ищем ближайшую к точке приказа свободную достижимую клетку.
    for (std::size_t i = 0; i < members.size(); ++i) {
        if (assigned[i]) continue;
        int bestCell = -1;
        int bestCheb = 1 << 30;
        int bestDist = 1 << 30;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t idx = std::size_t(y) * std::size_t(w) +
                                        std::size_t(x);
                if (taken[idx]) continue;
                if (!state.grid.free(x, y)) continue;
                if (cellHasForbiddenUnit(state, x, y, owner, member)) continue;
                bool otherMember = false;
                for (int jx = state.firstUnitAtCell(x, y); jx >= 0;
                     jx = state.nextUnitInCell(jx)) {
                    const UnitState& other = state.units[std::size_t(jx)];
                    if (!other.alive || other.inside) continue;
                    if (other.id != members[i].id &&
                        other.id >= 0 &&
                        std::size_t(other.id) < memberIndexById.size() &&
                        memberIndexById[std::size_t(other.id)] >= 0) {
                        otherMember = true;
                        break;
                    }
                }
                if (otherMember) continue;
                const int d = dist[i][idx];
                if (d < 0) continue;
                const int cheb = std::max(std::abs(x - tx),
                                          std::abs(y - ty));
                if (cheb < bestCheb ||
                    (cheb == bestCheb && d < bestDist)) {
                    bestCheb = cheb;
                    bestDist = d;
                    bestCell = state.grid.pack(x, y);
                }
            }
        }
        if (bestCell >= 0) {
            taken[std::size_t(bestCell)] = 1;
            assigned[i] = 1;
            result[members[i].index] = bestCell;
        }
    }
    return result;
}

int orderGroupMoveImpl(SimState& state, const std::vector<int>& ids, int x,
                       int y, const Content* content) {
    if (ids.empty()) return 0;
    const int squad = beginGroupOrderImpl(state, ids);
    const std::vector<int> stopCells = planGroupStopCells(state, ids, x, y);
    int given = 0;
    // Новый приказ движения снимает прежнюю атаку/постройку/ремонт.
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const int id = ids[i];
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->targetId = -1;
        u->targetBuildingId = -1;
        u->autoTarget = false;
        u->siegeForced = false;
        u->attackPhase = 0;
        u->attackTicksLeft = 0;
        // Свои участники группы при планировании проходимы: они получают
        // тот же приказ и разойдутся по маршруту, а не станут стеной друг
        // для друга на этапе выдачи.
        int gx = x;
        int gy = y;
        if (std::size_t(i) < stopCells.size() && stopCells[i] >= 0) {
            gx = state.grid.unpackX(stopCells[i]);
            gy = state.grid.unpackY(stopCells[i]);
        }
        if (moveOrderInternal(state, id, gx, gy, false, true, &ids, true,
                              true, content))
            ++given;
        if (UnitState* now = state.findUnit(id)) {
            now->groupMove = true;
            now->squadId = squad;
        }
    }
    // Даже если путь не встал (занято/недостижимо), юнит остаётся
    // участником выделенной группы до следующего одиночного приказа.
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = true;
        u->squadId = squad;
    }
    return given;
}

int orderGroupAttackImpl(SimState& state, const std::vector<int>& ids,
                         int targetId, bool force) {
    if (ids.empty()) return 0;
    const int squad = beginGroupOrderImpl(state, ids);
    int given = 0;
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        // Групповая атака — обычные персональные приказы на одну цель,
        // без общей/приоритетной цели и без слотов.
        u->autoTarget = false;
        if (orderAttack(state, id, targetId, force, false, true)) {
            ++given;
            if (UnitState* now = state.findUnit(id)) {
                now->groupTargetId = targetId;
                now->groupSlotX = -1;
                now->groupSlotY = -1;
                now->groupBlockedTicks = 0;
            }
        }
        if (UnitState* now = state.findUnit(id)) {
            now->groupMove = true;
            now->squadId = squad;
        }
    }
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = true;
        u->squadId = squad;
    }
    return given;
}

int orderGroupAttackBuildingImpl(SimState& state, const std::vector<int>& ids,
                                 int buildingId) {
    if (ids.empty()) return 0;
    const int squad = beginGroupOrderImpl(state, ids);
    int given = 0;
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        if (orderAttackBuilding(state, id, buildingId, true)) ++given;
        if (UnitState* now = state.findUnit(id)) {
            now->groupMove = true;
            now->squadId = squad;
        }
    }
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        u->groupMove = true;
        u->squadId = squad;
    }
    return given;
}

}  // namespace

int beginGroupOrder(SimState& state, const std::vector<int>& ids) {
    return beginGroupOrderImpl(state, ids);
}

int orderGroupMove(SimState& state, const Content& content,
                   const std::vector<int>& ids, int x, int y) {
    return orderGroupMoveImpl(state, ids, x, y, &content);
}

int orderGroupMove(SimState& state, const std::vector<int>& ids, int x, int y) {
    return orderGroupMoveImpl(state, ids, x, y, nullptr);
}

int orderGroupAttack(SimState& state, const std::vector<int>& ids,
                     int targetId, bool force) {
    return orderGroupAttackImpl(state, ids, targetId, force);
}

int orderGroupAttack(SimState& state, const Content& /*content*/,
                     const std::vector<int>& ids, int targetId, bool force) {
    return orderGroupAttackImpl(state, ids, targetId, force);
}

int orderGroupAttackBuilding(SimState& state, const std::vector<int>& ids,
                             int buildingId) {
    return orderGroupAttackBuildingImpl(state, ids, buildingId);
}

int orderGroupAttackBuilding(SimState& state, const Content& /*content*/,
                             const std::vector<int>& ids, int buildingId) {
    return orderGroupAttackBuildingImpl(state, ids, buildingId);
}

}  // namespace br
