// core/fog — видимость карты: реализация.
//
// Подробное описание — в core/fog.h.
#include "core/fog.h"

namespace br {

namespace {

bool inside(const FogState& fog, int x, int y) {
    return x >= 0 && y >= 0 && x < fog.width && y < fog.height;
}

// Открывает квадрат вокруг точки: и «видно сейчас», и «видели раньше».
//
// Вход: fog; cx, cy — центр; radius — радиус в клетках.
void revealSquare(FogState& fog, int cx, int cy, int radius) {
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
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

}  // namespace

void initFog(FogState& fog, int width, int height) {
    fog.width = width;
    fog.height = height;
    const std::size_t count = std::size_t(width) * std::size_t(height);
    fog.visible.assign(count, 0);
    fog.seen.assign(count, 0);
}

void updateFog(FogState& fog, const SimState& state, const Rules& rules, int side) {
    if (fog.width <= 0 || fog.height <= 0) return;
    std::fill(fog.visible.begin(), fog.visible.end(), std::uint8_t(0));

    for (const UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;

        const UnitStats* st = rules.unit(u.type);
        const int radius = st ? st->vision : 2;

        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;

        revealSquare(fog, ux, uy, radius);
    }

    // Здания тоже видят: вокруг целого здания стороны открывается
    // квадрат радиусом vision здания (в оригинале охрана зданий
    // использовала ksSCAN).
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        if (b.buildProgress > 0) continue;   // недостроенное не видит
        const BuildingInfo* info = rules.building(b.type);
        const int radius = info ? info->vision : 3;
        revealSquare(fog, b.cx, b.cy, radius);
    }
}

bool fogVisible(const FogState& fog, int x, int y) {
    if (!inside(fog, x, y)) return false;
    return fog.visible[std::size_t(y) * std::size_t(fog.width) + std::size_t(x)] != 0;
}

bool fogSeen(const FogState& fog, int x, int y) {
    if (!inside(fog, x, y)) return false;
    return fog.seen[std::size_t(y) * std::size_t(fog.width) + std::size_t(x)] != 0;
}

void fogReveal(FogState& fog, int cx, int cy, int radius) {
    if (radius < 0) radius = 0;
    revealSquare(fog, cx, cy, radius);
}

}  // namespace br
