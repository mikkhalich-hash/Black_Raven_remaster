// render/scene — реализация порядка вывода.
//
// Подробное описание слоёв — в render/scene.h.
//
// Зависимости: SDL3, core/terrain.h (анимация воды).
#include "render/scene.h"

#include <cstddef>

#include "core/terrain.h"

namespace br {

namespace {

// Текущее поколение рендерера. Начинается с 1, чтобы 0 в кэше означало
// «ещё не создавали».
unsigned gRendererGeneration = 1;

}  // namespace

unsigned rendererGeneration() { return gRendererGeneration; }

void noteRendererCreated() {
    ++gRendererGeneration;
    if (gRendererGeneration == 0) gRendererGeneration = 1;   // обёртка
}

float viewCell(const View& v, int tileSide) {
    return float(tileSide) * float(v.zoom);
}

float viewX(const View& v, int cellX, int tileSide) {
    return float(cellX) * viewCell(v, tileSide) - v.camX + v.offX;
}

float viewY(const View& v, int cellY, int tileSide) {
    return float(cellY) * viewCell(v, tileSide) - v.camY + v.offY;
}

void drawBuilding(SDL_Renderer* ren, const MapData& map, const TileAtlas& atlas,
                  const BuildingFrames& frames, const BuildingBlock& b,
                  const View& v, int waterPhase) {
    const float cell = viewCell(v, Tileset::kTileSide);

    // Цветная рамка: у каждого здания свой рисунок 3x3/2x2.
    if (atlas.fromPng() && atlas.texture()) {
        const int center = int(map.tile(b.cx, b.cy));
        if (const BuildingFrame* f = buildingFrame(frames, center)) {
            // У 3x3-зданий конёк крыши выступает на 4 px выше клетки:
            // сдвигаем весь блок целиком, чтобы между рядами не было щели.
            const float over = (f->size == 3) ? 4.0f * float(v.zoom) : 0.0f;
            for (int row = 0; row < f->size; ++row) {
                for (int col = 0; col < f->size; ++col) {
                    const int tile = f->tiles[std::size_t(row * f->size + col)];
                    if (tile < 0) continue;
                    const int x = b.cx - 1 + col;
                    const int y = b.cy - 1 + row;
                    if (x < 0 || y < 0 || x >= map.width || y >= map.height)
                        continue;
                    const SDL_FRect src = atlas.srcRect(tile);
                    const SDL_FRect dst{viewX(v, x, Tileset::kTileSide),
                                        viewY(v, y, Tileset::kTileSide) - over,
                                        cell, cell};
                    SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
                }
            }
            return;
        }
    }

    // Границы блока: 3x3 — центр +-1, 2x2 — центр и клетки слева и сверху.
    const int lo = -1;
    const int hi = (b.size == 3) ? 1 : 0;

    for (int dy = lo; dy <= hi; ++dy) {
        for (int dx = lo; dx <= hi; ++dx) {
            const int x = b.cx + dx;
            const int y = b.cy + dy;
            if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;

            // Кайма разворачивается в изображение стороны здания.
            const int tile = resolveTile(map, x, y);
            if (tile <= 0) continue;

            const SDL_FRect src = atlas.srcRect(tile);
            const SDL_FRect dst{viewX(v, x, Tileset::kTileSide),
                                viewY(v, y, Tileset::kTileSide), cell, cell};
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }
    (void)waterPhase;
}

}  // namespace br
