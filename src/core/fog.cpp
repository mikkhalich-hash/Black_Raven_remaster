// core/fog — видимость карты: реализация.
//
// Подробное описание — в core/fog.h.
#include "core/fog.h"

#include <algorithm>
#include <cstdlib>

namespace br {

namespace {

bool inside(const FogState& fog, int x, int y) {
    return x >= 0 && y >= 0 && x < fog.width && y < fog.height;
}

// Открывает область вокруг точки по маске оригинала (ONSEE):
// круг со срезанными углами.
void revealMask(FogState& fog, int cx, int cy, int radius) {
    if (radius < 0) radius = 0;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (radius >= 3 &&
                std::abs(dx) + std::abs(dy) > 2 * radius - 2)
                continue;
            // Радиус 2 в оригинале — квадрат 5x5 без четырёх углов.
            if (radius == 2 && std::abs(dx) == 2 && std::abs(dy) == 2)
                continue;
            const int x = cx + dx;
            const int y = cy + dy;
            if (!inside(fog, x, y)) continue;
            const std::size_t i = std::size_t(y) * std::size_t(fog.width) +
                                  std::size_t(x);
            fog.visible[i] = 1;
            fog.seen[i] = 1;
        }
    }
}

void revealBorder(FogState& fog) {
    for (int y = 0; y < fog.height; ++y) {
        for (int x = 0; x < fog.width; ++x) {
            if (x != 0 && y != 0 && x != fog.width - 1 &&
                y != fog.height - 1)
                continue;
            const std::size_t i = std::size_t(y) * std::size_t(fog.width) +
                                  std::size_t(x);
            fog.visible[i] = 1;
            fog.seen[i] = 1;
        }
    }
}

}  // namespace

void initFog(FogState& fog, int width, int height) {
    fog.width = width;
    fog.height = height;
    const std::size_t count = std::size_t(width) * std::size_t(height);
    fog.visible.assign(count, 0);
    fog.seen.assign(count, 0);
    revealBorder(fog);
}

void updateFog(FogState& fog, const SimState& state, const Rules& rules,
               int side) {
    if (fog.width <= 0 || fog.height <= 0) return;
    std::fill(fog.visible.begin(), fog.visible.end(), std::uint8_t(0));
    revealBorder(fog);

    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        const UnitStats* st = rules.unit(u.type);
        const int radius = st ? st->vision : 2;
        revealMask(fog, u.x / kCellUnits, u.y / kCellUnits, radius);
    }

    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        if (b.buildProgress > 0) continue;
        const BuildingInfo* info = rules.building(b.type);
        const int radius = info ? info->vision : 3;
        revealMask(fog, b.cx, b.cy, radius);
    }
}

bool fogVisible(const FogState& fog, int x, int y) {
    if (!inside(fog, x, y)) return false;
    return fog.visible[std::size_t(y) * std::size_t(fog.width) +
                       std::size_t(x)] != 0;
}

bool fogSeen(const FogState& fog, int x, int y) {
    if (!inside(fog, x, y)) return false;
    return fog.seen[std::size_t(y) * std::size_t(fog.width) +
                    std::size_t(x)] != 0;
}

void fogReveal(FogState& fog, int cx, int cy, int radius) {
    if (radius < 0) radius = 0;
    revealMask(fog, cx, cy, radius);
}

}  // namespace br
