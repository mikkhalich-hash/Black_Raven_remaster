// core/group — групповые приказы и строй: реализация.
//
// Подробное описание — в core/group.h.
//
// Зависимости: core/sim.h, <algorithm>, <cstdlib>.
#include "core/group.h"

#include <algorithm>
#include <cstdlib>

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

}  // namespace

bool cellFreeForStop(const SimState& state, int x, int y, int ignore) {
    if (!state.grid.free(x, y)) return false;
    return unitAt(state, x, y, ignore) == nullptr;
}

std::vector<int> formationCells(const SimState& state, int x, int y, int owner,
                                int count,
                                const std::vector<int>* members) {
    std::vector<int> cells;
    if (count <= 0) return cells;
    state.rebuildOccupancy();

    auto isMember = [&](int id) {
        if (!members) return false;
        for (int m : *members)
            if (m == id) return true;
        return false;
    };

    // Кольца: 0 — сама точка, 1 — квадрат 3×3, 2 — 5×5 и так далее.
    const int kMaxRing = 6;
    for (int ring = 0; ring <= kMaxRing && int(cells.size()) < count; ++ring) {
        for (int dy = -ring; dy <= ring && int(cells.size()) < count; ++dy) {
            for (int dx = -ring; dx <= ring && int(cells.size()) < count; ++dx) {
                // В кольце берём только его границу, чтобы не повторяться.
                if (ring > 0 && std::abs(dx) != ring && std::abs(dy) != ring)
                    continue;
                const int nx = x + dx;
                const int ny = y + dy;
                if (!state.grid.free(nx, ny)) continue;
                const UnitState* other = unitAt(state, nx, ny, -1);
                if (other) {
                    if (other->owner != owner) continue;   // враг мешает
                    // Посторонний союзник тоже мешает: иначе два отряда
                    // получат одну клетку и будут толкаться.
                    if (!isMember(other->id)) continue;
                }
                cells.push_back(state.grid.pack(nx, ny));
            }
        }
    }
    return cells;
}

int orderGroupMove(SimState& state, const std::vector<int>& ids, int x, int y) {
    if (ids.empty()) return 0;

    // Позиции группы собираем один раз: дальше перебор идёт по ним, а не
    // по всему state.units (было O(ids × places × units)).
    struct Member {
        int id = -1;
        int cx = 0;
        int cy = 0;
        int dist = 0;
    };
    std::vector<Member> order;
    order.reserve(ids.size());
    int owner = 0;
    bool ownerSet = false;
    for (int id : ids) {
        for (const UnitState& u : state.units) {
            if (u.id != id || !u.alive) continue;
            Member m;
            m.id = id;
            m.cx = u.x / kCellUnits;
            m.cy = u.y / kCellUnits;
            m.dist = cellDist(m.cx, m.cy, x, y);
            order.push_back(m);
            if (!ownerSet) {
                owner = u.owner;
                ownerSet = true;
            }
            break;
        }
    }
    if (order.empty()) return 0;

    std::vector<int> places = formationCells(state, x, y, owner, int(ids.size()) * 2,
                                             &ids);
    if (places.empty()) return 0;

    // Юниты — по возрастанию расстояния до точки: ближние получают
    // ближние места, и отряд меньше перекрещивается.
    std::sort(order.begin(), order.end(),
              [](const Member& a, const Member& b) { return a.dist < b.dist; });

    std::vector<char> used(places.size(), 0);
    int given = 0;
    for (const Member& m : order) {
        // Ближайшее незанятое место (координаты юнита уже под рукой).
        int bestPos = -1;
        int bestDist = 1 << 30;
        for (std::size_t i = 0; i < places.size(); ++i) {
            if (used[i]) continue;
            const int px = state.grid.unpackX(places[i]);
            const int py = state.grid.unpackY(places[i]);
            const int dist = cellDist(m.cx, m.cy, px, py);
            if (dist < bestDist) {
                bestDist = dist;
                bestPos = int(i);
            }
        }
        if (bestPos < 0) break;

        used[std::size_t(bestPos)] = 1;
        const int px = state.grid.unpackX(places[std::size_t(bestPos)]);
        const int py = state.grid.unpackY(places[std::size_t(bestPos)]);
        if (orderMove(state, m.id, px, py)) ++given;
    }
    return given;
}

}  // namespace br
