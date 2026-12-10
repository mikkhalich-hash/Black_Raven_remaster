// core/path — проходимость и поиск маршрута: реализация.
//
// Подробное описание — в core/path.h.
//
// Зависимости: core/map.h, core/terrain.h, <cstdlib>, <algorithm>.
#include "core/path.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace br {

namespace {

// Смещения по направлениям: 0 — юг (вниз), дальше по часовой стрелке.
// Направления 0..7 — как в оригинале (WMAIN.A80, GO_Ntb): 0 — юг,
// дальше против часовой стрелки: юго-восток, восток, северо-восток,
// север, северо-запад, запад, юго-запад.
// Таблица GO_Ntb: DEFB 0,1, 1,1, 1,0, 1,-1, 0,-1, -1,-1, -1,0, -1,1,
// где пары — (dx, dy): GO_NXT прибавляет первый байт к X, второй к Y.
const int kDx[kDirCount] = {0, 1, 1, 1, 0, -1, -1, -1};
const int kDy[kDirCount] = {1, 1, 0, -1, -1, -1, 0, 1};

// Манхэттенское расстояние — эвристика A* и мера для выбора стороны обхода.
int manhattan(int x0, int y0, int x1, int y1) {
    return std::abs(x0 - x1) + std::abs(y0 - y1);
}

// Узел открытого списка.
struct Node {
    int cell = 0;      // упакованная клетка
    int f = 0;         // оценка: путь + эвристика
    int g = 0;         // пройденный путь
};

// Двоичная куча по f; при равенстве меньшее g и меньшая клетка —
// так порядок обхода не зависит от порядка вставки.
struct NodeLess {
    bool operator()(const Node& a, const Node& b) const {
        if (a.f != b.f) return a.f > b.f;
        if (a.g != b.g) return a.g > b.g;
        return a.cell > b.cell;
    }
};

const int kInf = 1 << 28;

// Переиспользуемый буфер A*. findPath вызывается на каждый приказ
// движения; свежие массивы g/parent/closed размером с карту и куча
// выделяли ~84 КБ заново на каждый поиск. thread_local-буфер создаётся
// один раз, а prepare перезаписывает значения, не освобождая уже
// зарезервированную память.
struct PathScratch {
    std::vector<int> g;
    std::vector<int> parent;
    std::vector<std::uint8_t> closed;
    std::vector<Node> heap;

    void prepare(int total) {
        g.assign(std::size_t(total), kInf);
        parent.assign(std::size_t(total), -1);
        closed.assign(std::size_t(total), 0);
        heap.clear();
        heap.reserve(256);
    }
};

}  // namespace

bool PathGrid::free(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return false;
    return blocked[std::size_t(y) * std::size_t(width) + std::size_t(x)] == 0;
}

int dirDx(int dir) { return kDx[((dir % kDirCount) + kDirCount) % kDirCount]; }
int dirDy(int dir) { return kDy[((dir % kDirCount) + kDirCount) % kDirCount]; }

PathGrid makePathGrid(const MapData& map, const TerrainData& terrain) {
    PathGrid grid;
    grid.width = int(map.width);
    grid.height = int(map.height);
    grid.blocked.assign(std::size_t(grid.width) * std::size_t(grid.height), 0);

    for (int y = 0; y < grid.height; ++y) {
        for (int x = 0; x < grid.width; ++x) {
            const int tile = int(map.tile(std::uint16_t(x),
                                          std::uint16_t(y)));
            if (!tilePassable(terrain, tile))
                grid.blocked[std::size_t(y) * std::size_t(grid.width) +
                             std::size_t(x)] = 1;
        }
    }
    return grid;
}

// Проверяет, что весь «толстый» отрезок между клетками свободен.
//
// Обычный Bresenham проверяет только клетки, в которых оказывается центр
// линии, но moveToward ведёт юнита по обеим осям одновременно, и его
// ступенька может задеть соседнюю клетку (например, при пологой диагонали).
// Поэтому проверяем supercover: в каждой точке линии — floor/ceil по X и Y.
static bool segmentClear(const PathGrid& grid, int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x1 - x0);
    const int dy = std::abs(y1 - y0);
    // Увеличенная частота выборки исключает пропуск углов на длинных отрезках.
    const int steps = std::max(dx, dy) * 4;
    int prevX = x0;
    int prevY = y0;
    for (int i = 0; i <= steps; ++i) {
        const double t = steps > 0 ? double(i) / double(steps) : 0.0;
        const double fx = double(x0) + double(x1 - x0) * t;
        const double fy = double(y0) + double(y1 - y0) * t;
        // Запас ±0.15 гарантирует, что поосевой шаг moveToward не заденет
        // угол L-образного выступа при длинном сглаженном отрезке.
        const int xa = int(std::floor(fx - 0.15));
        const int xb = int(std::ceil(fx + 0.15));
        const int ya = int(std::floor(fy - 0.15));
        const int yb = int(std::ceil(fy + 0.15));
        if (!grid.free(xa, ya) || !grid.free(xa, yb) ||
            !grid.free(xb, ya) || !grid.free(xb, yb))
            return false;
        const int cx = int(std::lround(fx));
        const int cy = int(std::lround(fy));
        if (cx != prevX && cy != prevY) {
            if (!grid.free(cx, prevY) || !grid.free(prevX, cy))
                return false;
        }
        prevX = cx;
        prevY = cy;
    }
    return true;
}

// Проверяет, что сглаженный отрезок проходим для moveToward.
//
// moveToward двигает обе оси за тик: сначала идёт диагональ 45° (пока не
// выровняется меньшая ось), затем прямая. Прямая между концами может пройти
// мимо угла, в который упрётся поосевой шаг, поэтому проверяем ровно эту
// L-траекторию: диагональное плечо + прямое.
bool lineClear(const PathGrid& grid, int x0, int y0, int x1, int y1) {
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int diag = std::min(std::abs(dx), std::abs(dy));
    const int cornerX = x0 + (dx > 0 ? diag : (dx < 0 ? -diag : 0));
    const int cornerY = y0 + (dy > 0 ? diag : (dy < 0 ? -diag : 0));
    if (!segmentClear(grid, x0, y0, cornerX, cornerY)) return false;
    return segmentClear(grid, cornerX, cornerY, x1, y1);
}

namespace {

// Удаляет лишние промежуточные точки маршрута, если между опорными
// клетками есть прямой свободный проход (string pulling).
std::vector<int> smoothPath(const PathGrid& grid, int sx, int sy,
                            const std::vector<int>& raw) {
    if (raw.size() <= 2) return raw;

    std::vector<int> out;
    out.reserve(raw.size());

    int anchorX = sx;
    int anchorY = sy;
    std::size_t i = 0;

    while (i < raw.size()) {
        std::size_t furthest = i;
        for (std::size_t j = i + 1; j < raw.size(); ++j) {
            const int tx = grid.unpackX(raw[j]);
            const int ty = grid.unpackY(raw[j]);
            if (lineClear(grid, anchorX, anchorY, tx, ty)) {
                furthest = j;
            }
        }
        out.push_back(raw[furthest]);
        anchorX = grid.unpackX(raw[furthest]);
        anchorY = grid.unpackY(raw[furthest]);
        i = furthest + 1;
    }
    return out;
}

}  // namespace

std::vector<int> findPath(const PathGrid& grid, int sx, int sy, int tx, int ty) {    std::vector<int> result;
    if (grid.width <= 0 || grid.height <= 0) return result;
    if (!grid.free(sx, sy)) return result;

    // Если цель занята — идём к ближайшей свободной клетке рядом с ней.
    int goalX = tx;
    int goalY = ty;
    if (!grid.free(goalX, goalY)) {
        int best = -1;
        int bestDist = 0;
        for (int d = 0; d < kDirCount; ++d) {
            const int nx = tx + kDx[d];
            const int ny = ty + kDy[d];
            if (!grid.free(nx, ny)) continue;
            const int dist = manhattan(nx, ny, sx, sy);
            if (best < 0 || dist < bestDist) {
                best = d;
                bestDist = dist;
            }
        }
        if (best < 0) return result;   // вокруг цели всё занято
        goalX = tx + kDx[best];
        goalY = ty + kDy[best];
    }

    const int total = grid.width * grid.height;
    const int goal = grid.pack(goalX, goalY);
    const int start = grid.pack(sx, sy);
    if (start == goal) return result;

    const int kLimit = 8192;   // предохранитель от патологических карт

    static thread_local PathScratch scratch;
    scratch.prepare(total);
    std::vector<int>& g = scratch.g;
    std::vector<int>& parent = scratch.parent;
    std::vector<std::uint8_t>& closed = scratch.closed;
    std::vector<Node>& heap = scratch.heap;

    g[std::size_t(start)] = 0;
    heap.push_back({start, manhattan(sx, sy, goalX, goalY), 0});

    int visited = 0;
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end(), NodeLess{});
        const Node cur = heap.back();
        heap.pop_back();

        if (cur.cell == goal) break;
        if (closed[std::size_t(cur.cell)]) continue;
        closed[std::size_t(cur.cell)] = 1;
        if (++visited > kLimit) break;

        const int cx = grid.unpackX(cur.cell);
        const int cy = grid.unpackY(cur.cell);

        for (int d = 0; d < kDirCount; ++d) {
            const int nx = cx + kDx[d];
            const int ny = cy + kDy[d];
            if (!grid.free(nx, ny)) continue;
            // Диагональ нельзя, если занят любой из двух соседей.
            if (kDx[d] != 0 && kDy[d] != 0) {
                if (!grid.free(cx + kDx[d], cy) || !grid.free(cx, cy + kDy[d]))
                    continue;
            }
            const int next = grid.pack(nx, ny);
            if (closed[std::size_t(next)]) continue;

            const int cost = (kDx[d] != 0 && kDy[d] != 0) ? 14 : 10;
            const int ng = cur.g + cost;
            if (ng >= g[std::size_t(next)]) continue;

            g[std::size_t(next)] = ng;
            parent[std::size_t(next)] = cur.cell;
            heap.push_back({next, ng + manhattan(nx, ny, goalX, goalY), ng});
            std::push_heap(heap.begin(), heap.end(), NodeLess{});
        }
    }

    if (parent[std::size_t(goal)] < 0 && goal != start) return result;

    // Разворачиваем цепочку родителей.
    for (int cell = goal; cell != start && cell >= 0;
         cell = parent[std::size_t(cell)]) {
        result.push_back(cell);
    }
    std::reverse(result.begin(), result.end());
    return smoothPath(grid, sx, sy, result);
}

}  // namespace br
