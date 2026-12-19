// core/path вЂ” РїСЂРѕС…РѕРґРёРјРѕСЃС‚СЊ Рё РїРѕРёСЃРє РјР°СЂС€СЂСѓС‚Р°: СЂРµР°Р»РёР·Р°С†РёСЏ.
//
// РџРѕРґСЂРѕР±РЅРѕРµ РѕРїРёСЃР°РЅРёРµ вЂ” РІ core/path.h.
//
// Р—Р°РІРёСЃРёРјРѕСЃС‚Рё: core/map.h, core/terrain.h, <cstdlib>, <algorithm>.
#include "core/path.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace br {

namespace {

// РЎРјРµС‰РµРЅРёСЏ РїРѕ РЅР°РїСЂР°РІР»РµРЅРёСЏРј: 0 вЂ” СЋРі (РІРЅРёР·), РґР°Р»СЊС€Рµ РїРѕ С‡Р°СЃРѕРІРѕР№ СЃС‚СЂРµР»РєРµ.
// РќР°РїСЂР°РІР»РµРЅРёСЏ 0..7 вЂ” РєР°Рє РІ РѕСЂРёРіРёРЅР°Р»Рµ (WMAIN.A80, GO_Ntb): 0 вЂ” СЋРі,
// РґР°Р»СЊС€Рµ РїСЂРѕС‚РёРІ С‡Р°СЃРѕРІРѕР№ СЃС‚СЂРµР»РєРё: СЋРіРѕ-РІРѕСЃС‚РѕРє, РІРѕСЃС‚РѕРє, СЃРµРІРµСЂРѕ-РІРѕСЃС‚РѕРє,
// СЃРµРІРµСЂ, СЃРµРІРµСЂРѕ-Р·Р°РїР°Рґ, Р·Р°РїР°Рґ, СЋРіРѕ-Р·Р°РїР°Рґ.
// РўР°Р±Р»РёС†Р° GO_Ntb: DEFB 0,1, 1,1, 1,0, 1,-1, 0,-1, -1,-1, -1,0, -1,1,
// РіРґРµ РїР°СЂС‹ вЂ” (dx, dy): GO_NXT РїСЂРёР±Р°РІР»СЏРµС‚ РїРµСЂРІС‹Р№ Р±Р°Р№С‚ Рє X, РІС‚РѕСЂРѕР№ Рє Y.
const int kDx[kDirCount] = {0, 1, 1, 1, 0, -1, -1, -1};
const int kDy[kDirCount] = {1, 1, 0, -1, -1, -1, 0, 1};

// РњР°РЅС…СЌС‚С‚РµРЅСЃРєРѕРµ СЂР°СЃСЃС‚РѕСЏРЅРёРµ вЂ” СЌРІСЂРёСЃС‚РёРєР° A* Рё РјРµСЂР° РґР»СЏ РІС‹Р±РѕСЂР° СЃС‚РѕСЂРѕРЅС‹ РѕР±С…РѕРґР°.
int manhattan(int x0, int y0, int x1, int y1) {
    return std::abs(x0 - x1) + std::abs(y0 - y1);
}

// РЈР·РµР» РѕС‚РєСЂС‹С‚РѕРіРѕ СЃРїРёСЃРєР°.
struct Node {
    int cell = 0;      // СѓРїР°РєРѕРІР°РЅРЅР°СЏ РєР»РµС‚РєР°
    int f = 0;         // РѕС†РµРЅРєР°: РїСѓС‚СЊ + СЌРІСЂРёСЃС‚РёРєР°
    int g = 0;         // РїСЂРѕР№РґРµРЅРЅС‹Р№ РїСѓС‚СЊ
};

// Р”РІРѕРёС‡РЅР°СЏ РєСѓС‡Р° РїРѕ f; РїСЂРё СЂР°РІРµРЅСЃС‚РІРµ РјРµРЅСЊС€РµРµ g Рё РјРµРЅСЊС€Р°СЏ РєР»РµС‚РєР° вЂ”
// С‚Р°Рє РїРѕСЂСЏРґРѕРє РѕР±С…РѕРґР° РЅРµ Р·Р°РІРёСЃРёС‚ РѕС‚ РїРѕСЂСЏРґРєР° РІСЃС‚Р°РІРєРё.
struct NodeLess {
    bool operator()(const Node& a, const Node& b) const {
        if (a.f != b.f) return a.f > b.f;
        if (a.g != b.g) return a.g > b.g;
        return a.cell > b.cell;
    }
};

const int kInf = 1 << 28;

// РџРµСЂРµРёСЃРїРѕР»СЊР·СѓРµРјС‹Р№ Р±СѓС„РµСЂ A*. findPath РІС‹Р·С‹РІР°РµС‚СЃСЏ РЅР° РєР°Р¶РґС‹Р№ РїСЂРёРєР°Р·
// РґРІРёР¶РµРЅРёСЏ; СЃРІРµР¶РёРµ РјР°СЃСЃРёРІС‹ g/parent/closed СЂР°Р·РјРµСЂРѕРј СЃ РєР°СЂС‚Сѓ Рё РєСѓС‡Р°
// РІС‹РґРµР»СЏР»Рё ~84 РљР‘ Р·Р°РЅРѕРІРѕ РЅР° РєР°Р¶РґС‹Р№ РїРѕРёСЃРє. thread_local-Р±СѓС„РµСЂ СЃРѕР·РґР°С‘С‚СЃСЏ
// РѕРґРёРЅ СЂР°Р·, Р° prepare РїРµСЂРµР·Р°РїРёСЃС‹РІР°РµС‚ Р·РЅР°С‡РµРЅРёСЏ, РЅРµ РѕСЃРІРѕР±РѕР¶РґР°СЏ СѓР¶Рµ
// Р·Р°СЂРµР·РµСЂРІРёСЂРѕРІР°РЅРЅСѓСЋ РїР°РјСЏС‚СЊ.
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

bool PathGrid::cornerPassable(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return false;
    const std::size_t idx = std::size_t(y) * std::size_t(width) +
                            std::size_t(x);
    if (idx >= blocked.size()) return false;
    const std::uint8_t v = blocked[idx];
    return v == 0 || v == 2;
}

void PathGrid::blockHard(int x, int y) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;
    const std::size_t idx = std::size_t(y) * std::size_t(width) +
                            std::size_t(x);
    if (idx < blocked.size()) blocked[idx] = 1;
}

void PathGrid::blockAlly(int x, int y) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;
    const std::size_t idx = std::size_t(y) * std::size_t(width) +
                            std::size_t(x);
    // Жёсткое препятствие сильнее: союзник не должен «открывать» стену.
    if (idx < blocked.size() && blocked[idx] == 0) blocked[idx] = 2;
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

// Р”РµР»РµРЅРёРµ СЃ РѕРєСЂСѓРіР»РµРЅРёРµРј РІРЅРёР·/РІРІРµСЂС… Рё РѕРєСЂСѓРіР»РµРЅРёРµ РїРѕР»РѕРІРёРЅС‹ РѕС‚ РЅСѓР»СЏ.
// Р—РЅР°РјРµРЅР°С‚РµР»СЊ РІСЃРµРіРґР° РїРѕР»РѕР¶РёС‚РµР»СЊРЅС‹Р№. РќСѓР¶РЅС‹, С‡С‚РѕР±С‹ РІС‹СЂР°Р·РёС‚СЊ РІРµСЃСЊ СЂР°СЃС‡С‘С‚
// segmentClear РІ С†РµР»С‹С… С‡РёСЃР»Р°С….
static long long floorDiv(long long a, long long b) {
    const long long q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}

static long long ceilDiv(long long a, long long b) {
    const long long q = a / b;
    return (a % b != 0 && a > 0) ? q + 1 : q;
}

static long long roundHalfAway(long long a, long long b) {
    return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));
}

// РџСЂРѕРІРµСЂСЏРµС‚, С‡С‚Рѕ РІРµСЃСЊ В«С‚РѕР»СЃС‚С‹Р№В» РѕС‚СЂРµР·РѕРє РјРµР¶РґСѓ РєР»РµС‚РєР°РјРё СЃРІРѕР±РѕРґРµРЅ.
//
// РћР±С‹С‡РЅС‹Р№ Bresenham РїСЂРѕРІРµСЂСЏРµС‚ С‚РѕР»СЊРєРѕ РєР»РµС‚РєРё, РІ РєРѕС‚РѕСЂС‹С… РѕРєР°Р·С‹РІР°РµС‚СЃСЏ С†РµРЅС‚СЂ
// Р»РёРЅРёРё, РЅРѕ moveToward РІРµРґС‘С‚ СЋРЅРёС‚Р° РїРѕ РѕР±РµРёРј РѕСЃСЏРј РѕРґРЅРѕРІСЂРµРјРµРЅРЅРѕ, Рё РµРіРѕ
// СЃС‚СѓРїРµРЅСЊРєР° РјРѕР¶РµС‚ Р·Р°РґРµС‚СЊ СЃРѕСЃРµРґРЅСЋСЋ РєР»РµС‚РєСѓ (РЅР°РїСЂРёРјРµСЂ, РїСЂРё РїРѕР»РѕРіРѕР№ РґРёР°РіРѕРЅР°Р»Рё).
// РџРѕСЌС‚РѕРјСѓ РїСЂРѕРІРµСЂСЏРµРј supercover: РІ РєР°Р¶РґРѕР№ С‚РѕС‡РєРµ Р»РёРЅРёРё вЂ” floor/ceil РїРѕ X Рё Y.
//
// Р Р°СЃС‡С‘С‚ РїРѕР»РЅРѕСЃС‚СЊСЋ С†РµР»РѕС‡РёСЃР»РµРЅРЅС‹Р№: РїР°СЂР°РјРµС‚СЂ t = i/steps Рё РґРѕРїСѓСЃРє 0.15 = 3/20
// РїСЂРёРІРѕРґСЏС‚СЃСЏ Рє РѕР±С‰РµРјСѓ Р·РЅР°РјРµРЅР°С‚РµР»СЋ. РџР»Р°РІР°СЋС‰Р°СЏ С‚РѕС‡РєР° Р·РґРµСЃСЊ РЅРµРґРѕРїСѓСЃС‚РёРјР° вЂ”
// С„СѓРЅРєС†РёСЏ РІС‹Р·С‹РІР°РµС‚СЃСЏ Рё РёР· С€Р°РіР° СЃРёРјСѓР»СЏС†РёРё (РїСЂРёРєР°Р·С‹ РР), Р° РїРѕРІС‚РѕСЂРЅС‹Р№ РїСЂРѕРіРѕРЅ
// РґРѕР»Р¶РµРЅ СЃРѕРІРїР°РґР°С‚СЊ РЅР° Р»СЋР±РѕР№ СЃР±РѕСЂРєРµ.
static bool segmentClear(const PathGrid& grid, int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x1 - x0);
    const int dy = std::abs(y1 - y0);
    // РЈРІРµР»РёС‡РµРЅРЅР°СЏ С‡Р°СЃС‚РѕС‚Р° РІС‹Р±РѕСЂРєРё РёСЃРєР»СЋС‡Р°РµС‚ РїСЂРѕРїСѓСЃРє СѓРіР»РѕРІ РЅР° РґР»РёРЅРЅС‹С… РѕС‚СЂРµР·РєР°С….
    const int steps = std::max(dx, dy) * 4;
    const int last = steps > 0 ? steps : 0;
    // steps == 0 РѕР·РЅР°С‡Р°РµС‚ РѕС‚СЂРµР·РѕРє РёР· РѕРґРЅРѕР№ С‚РѕС‡РєРё: РґРµР»РёРј РЅР° 1, i = 0.
    const long long n = steps > 0 ? steps : 1;
    const long long sx = x1 - x0;
    const long long sy = y1 - y0;
    const long long den = 20 * n;
    int prevX = x0;
    int prevY = y0;
    for (int i = 0; i <= last; ++i) {
        // РўРѕС‡РєР° Р»РёРЅРёРё РєР°Рє num/den: 20 * (x0 + (x1-x0) * i/n) = 20*numX/n.
        const long long numX = static_cast<long long>(x0) * n + sx * i;
        const long long numY = static_cast<long long>(y0) * n + sy * i;
        // Р—Р°РїР°СЃ В±0.15 РіР°СЂР°РЅС‚РёСЂСѓРµС‚, С‡С‚Рѕ РїРѕРѕСЃРµРІРѕР№ С€Р°Рі moveToward РЅРµ Р·Р°РґРµРЅРµС‚
        // СѓРіРѕР» L-РѕР±СЂР°Р·РЅРѕРіРѕ РІС‹СЃС‚СѓРїР° РїСЂРё РґР»РёРЅРЅРѕРј СЃРіР»Р°Р¶РµРЅРЅРѕРј РѕС‚СЂРµР·РєРµ.
        const long long edge = 3 * n;   // 0.15 * 20 * n
        const int xa = int(floorDiv(20 * numX - edge, den));
        const int xb = int(ceilDiv(20 * numX + edge, den));
        const int ya = int(floorDiv(20 * numY - edge, den));
        const int yb = int(ceilDiv(20 * numY + edge, den));
        if (!grid.free(xa, ya) || !grid.free(xa, yb) ||
            !grid.free(xb, ya) || !grid.free(xb, yb))
            return false;
        const int cx = int(roundHalfAway(numX, n));
        const int cy = int(roundHalfAway(numY, n));
        // Угловые клетки проверяются ниже, но сама клетка на оси отрезка
        // (например, занятая врагом прямо на прямой) в четыре угла не
        // попадает. Без этой проверки сглаживание «съедало» обход и
        // маршрут снова шёл сквозь стоящего врага.
        if (!grid.free(cx, cy)) return false;
        if (cx != prevX && cy != prevY) {
            if (!grid.free(cx, prevY) || !grid.free(prevX, cy))
                return false;
        }
        prevX = cx;
        prevY = cy;
    }
    return true;
}

// РџСЂРѕРІРµСЂСЏРµС‚, С‡С‚Рѕ СЃРіР»Р°Р¶РµРЅРЅС‹Р№ РѕС‚СЂРµР·РѕРє РїСЂРѕС…РѕРґРёРј РґР»СЏ moveToward.
//
// moveToward РґРІРёРіР°РµС‚ РѕР±Рµ РѕСЃРё Р·Р° С‚РёРє: СЃРЅР°С‡Р°Р»Р° РёРґС‘С‚ РґРёР°РіРѕРЅР°Р»СЊ 45В° (РїРѕРєР° РЅРµ
// РІС‹СЂРѕРІРЅСЏРµС‚СЃСЏ РјРµРЅСЊС€Р°СЏ РѕСЃСЊ), Р·Р°С‚РµРј РїСЂСЏРјР°СЏ. РџСЂСЏРјР°СЏ РјРµР¶РґСѓ РєРѕРЅС†Р°РјРё РјРѕР¶РµС‚ РїСЂРѕР№С‚Рё
// РјРёРјРѕ СѓРіР»Р°, РІ РєРѕС‚РѕСЂС‹Р№ СѓРїСЂС‘С‚СЃСЏ РїРѕРѕСЃРµРІРѕР№ С€Р°Рі, РїРѕСЌС‚РѕРјСѓ РїСЂРѕРІРµСЂСЏРµРј СЂРѕРІРЅРѕ СЌС‚Сѓ
// L-С‚СЂР°РµРєС‚РѕСЂРёСЋ: РґРёР°РіРѕРЅР°Р»СЊРЅРѕРµ РїР»РµС‡Рѕ + РїСЂСЏРјРѕРµ.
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

// РЈРґР°Р»СЏРµС‚ Р»РёС€РЅРёРµ РїСЂРѕРјРµР¶СѓС‚РѕС‡РЅС‹Рµ С‚РѕС‡РєРё РјР°СЂС€СЂСѓС‚Р°, РµСЃР»Рё РјРµР¶РґСѓ РѕРїРѕСЂРЅС‹РјРё
// РєР»РµС‚РєР°РјРё РµСЃС‚СЊ РїСЂСЏРјРѕР№ СЃРІРѕР±РѕРґРЅС‹Р№ РїСЂРѕС…РѕРґ (string pulling).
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

std::vector<int> findPath(const PathGrid& grid, int sx, int sy, int tx, int ty,
                          bool smooth) {
    std::vector<int> result;
    if (grid.width <= 0 || grid.height <= 0) return result;
    if (!grid.free(sx, sy)) return result;

    // Р•СЃР»Рё С†РµР»СЊ Р·Р°РЅСЏС‚Р° вЂ” РёРґС‘Рј Рє Р±Р»РёР¶Р°Р№С€РµР№ СЃРІРѕР±РѕРґРЅРѕР№ РєР»РµС‚РєРµ СЂСЏРґРѕРј СЃ РЅРµР№.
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
        if (best < 0) return result;   // РІРѕРєСЂСѓРі С†РµР»Рё РІСЃС‘ Р·Р°РЅСЏС‚Рѕ
        goalX = tx + kDx[best];
        goalY = ty + kDy[best];
    }

    const int total = grid.width * grid.height;
    const int goal = grid.pack(goalX, goalY);
    const int start = grid.pack(sx, sy);
    if (start == goal) return result;

    const int kLimit = 8192;   // РїСЂРµРґРѕС…СЂР°РЅРёС‚РµР»СЊ РѕС‚ РїР°С‚РѕР»РѕРіРёС‡РµСЃРєРёС… РєР°СЂС‚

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
            // Р”РёР°РіРѕРЅР°Р»СЊ РЅРµР»СЊР·СЏ, РµСЃР»Рё Р·Р°РЅСЏС‚ Р»СЋР±РѕР№ РёР· РґРІСѓС… СЃРѕСЃРµРґРµР№.
            if (kDx[d] != 0 && kDy[d] != 0) {
                if (!grid.cornerPassable(cx + kDx[d], cy) ||
                    !grid.cornerPassable(cx, cy + kDy[d]))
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

    // Р Р°Р·РІРѕСЂР°С‡РёРІР°РµРј С†РµРїРѕС‡РєСѓ СЂРѕРґРёС‚РµР»РµР№.
    for (int cell = goal; cell != start && cell >= 0;
         cell = parent[std::size_t(cell)]) {
        result.push_back(cell);
    }
    std::reverse(result.begin(), result.end());
    return smooth ? smoothPath(grid, sx, sy, result) : result;
}

}  // namespace br
