// core/fog — видимость карты: реализация.
//
// Подробное описание — в core/fog.h.
#include "core/fog.h"

#include <algorithm>
#include <cstdlib>

#include "core/sim_internal.h"

namespace br {

namespace {

bool insideSub(const FogState& fog, int sx, int sy) {
    return sx >= 0 && sy >= 0 && sx < fog.subWidth && sy < fog.subHeight;
}

// Открывает область вокруг точки в полуклетках (8x8 px) по круговой маске.
void revealSubMask(FogState& fog, int scx, int scy, int cellRadius) {
    // Битые vision из rules не должны приводить к переполнению int
    // в r * r и к квадратичному обходу гигантской площади.
    constexpr int kMaxRevealCells = 64;
    if (cellRadius < 0) cellRadius = 0;
    if (cellRadius > kMaxRevealCells) cellRadius = kMaxRevealCells;
    const int r = cellRadius * kFogSubDiv + (kFogSubDiv - 1);
    const int r2 = r * r + r;
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy > r2)
                continue;
            const int sx = scx + dx;
            const int sy = scy + dy;
            if (!insideSub(fog, sx, sy)) continue;
            const std::size_t i = std::size_t(sy) * std::size_t(fog.subWidth) +
                                  std::size_t(sx);
            fog.visible[i] = 1;
            fog.seen[i] = 1;
        }
    }
}

}  // namespace

bool initFog(FogState& fog, int width, int height) {
    // Битые данные карты не должны приводить к переполнению int
    // в width * kFogSubDiv и к выделению гигабайт под visible/seen.
    if (width < 0 || height < 0 || width > kMaxMapDim || height > kMaxMapDim) {
        // Сбрасываем и размеры, и буферы. Иначе, если вызывающий
        // проигнорировал false ([[nodiscard]] — не гарантия), updateFog
        // отработает на старой карте, а subWidth не совпадёт с размером
        // visible/seen — fogSubVisible выйдет за границы.
        fog.width = 0;
        fog.height = 0;
        fog.subWidth = 0;
        fog.subHeight = 0;
        fog.visible.clear();
        fog.seen.clear();
        return false;
    }
    fog.width = width;
    fog.height = height;
    fog.subWidth = width * kFogSubDiv;
    fog.subHeight = height * kFogSubDiv;
    const std::size_t count = std::size_t(fog.subWidth) * std::size_t(fog.subHeight);
    fog.visible.assign(count, 0);
    fog.seen.assign(count, 0);
    return true;
}

void updateFog(FogState& fog, const SimState& state, const Content& content,
               int side) {
    if (fog.width <= 0 || fog.height <= 0) return;
    std::fill(fog.visible.begin(), fog.visible.end(), std::uint8_t(0));

    static_assert(kCellUnits % kFogSubDiv == 0,
                  "kCellUnits должен делиться на kFogSubDiv, иначе подклетки "
                  "не совпадут с сеткой юнитов");
    constexpr int kSubUnit = kCellUnits / kFogSubDiv;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        const int radius = unitDetectionRadius(state, content, u);
        revealSubMask(fog, u.x / kSubUnit, u.y / kSubUnit, radius);
    }

    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        if (b.buildProgress > 0) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        const int radius = info ? info->vision : 3;
        revealSubMask(fog, b.cx * kFogSubDiv + (kFogSubDiv / 2),
                      b.cy * kFogSubDiv + (kFogSubDiv / 2), radius);
    }
}

bool fogSubVisible(const FogState& fog, int sx, int sy) {
    if (!insideSub(fog, sx, sy)) return false;
    return fog.visible[std::size_t(sy) * std::size_t(fog.subWidth) +
                       std::size_t(sx)] != 0;
}

bool fogSubSeen(const FogState& fog, int sx, int sy) {
    if (!insideSub(fog, sx, sy)) return false;
    return fog.seen[std::size_t(sy) * std::size_t(fog.subWidth) +
                    std::size_t(sx)] != 0;
}

bool fogVisible(const FogState& fog, int x, int y) {
    if (x < 0 || y < 0 || x >= fog.width || y >= fog.height) return false;
    for (int dy = 0; dy < kFogSubDiv; ++dy)
        for (int dx = 0; dx < kFogSubDiv; ++dx)
            if (fogSubVisible(fog, x * kFogSubDiv + dx, y * kFogSubDiv + dy))
                return true;
    return false;
}

bool fogSeen(const FogState& fog, int x, int y) {
    if (x < 0 || y < 0 || x >= fog.width || y >= fog.height) return false;
    for (int dy = 0; dy < kFogSubDiv; ++dy)
        for (int dx = 0; dx < kFogSubDiv; ++dx)
            if (fogSubSeen(fog, x * kFogSubDiv + dx, y * kFogSubDiv + dy))
                return true;
    return false;
}

void fogReveal(FogState& fog, int cx, int cy, int radius) {
    if (radius < 0) radius = 0;
    revealSubMask(fog, cx * kFogSubDiv + (kFogSubDiv / 2),
                  cy * kFogSubDiv + (kFogSubDiv / 2), radius);
}

void fogUseExploredAsVisible(FogState& fog) {
    if (fog.visible.size() != fog.seen.size()) return;
    fog.visible = fog.seen;
}

}  // namespace br
