// render/scene — реализация порядка вывода.
//
// Подробное описание слоёв — в render/scene.h.
//
// Зависимости: SDL3, core/terrain.h (анимация воды).
#include "render/scene.h"

#include <algorithm>
#include <cmath>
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

OutputTransform queryOutputTransform(SDL_Renderer* ren) {
    OutputTransform tr;
    if (!ren) return tr;
    int lw = 0;
    int lh = 0;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
    SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
    int outW = 0;
    int outH = 0;
    SDL_GetCurrentRenderOutputSize(ren, &outW, &outH);
    if (mode == SDL_LOGICAL_PRESENTATION_DISABLED || lw <= 0 || lh <= 0 ||
        outW <= 0 || outH <= 0) {
        return tr;
    }
    const float fitX = float(outW) / float(lw);
    const float fitY = float(outH) / float(lh);
    if (mode == SDL_LOGICAL_PRESENTATION_STRETCH) {
        tr.sx = fitX;
        tr.sy = fitY;
    } else if (mode == SDL_LOGICAL_PRESENTATION_OVERSCAN) {
        tr.sx = tr.sy = std::max(fitX, fitY);
    } else if (mode == SDL_LOGICAL_PRESENTATION_INTEGER_SCALE) {
        tr.sx = tr.sy = std::max(1.0f, std::floor(std::min(fitX, fitY)));
    } else {
        tr.sx = tr.sy = std::min(fitX, fitY);
    }
    tr.offX = (float(outW) - float(lw) * tr.sx) * 0.5f;
    tr.offY = (float(outH) - float(lh) * tr.sy) * 0.5f;
    return tr;
}

SDL_FRect snapRectToOutputGrid(float x, float y, float w, float h,
                               const OutputTransform& tr) {
    const float px0 = std::round(tr.offX + x * tr.sx);
    const float py0 = std::round(tr.offY + y * tr.sy);
    const float px1 = std::round(tr.offX + (x + w) * tr.sx);
    const float py1 = std::round(tr.offY + (y + h) * tr.sy);
    return SDL_FRect{(px0 - tr.offX) / tr.sx, (py0 - tr.offY) / tr.sy,
                     (px1 - px0) / tr.sx, (py1 - py0) / tr.sy};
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
    const float cell = viewCell(v, br::kTileSide);
    const OutputTransform outTr = queryOutputTransform(ren);

    // Цветная рамка: у каждого здания свой рисунок 3x3/2x2.
    if (atlas.texture()) {
        const int center = int(map.tile(b.cx, b.cy));
        if (const BuildingFrame* f = buildingFrame(frames, center)) {
            for (int row = 0; row < f->size; ++row) {
                for (int col = 0; col < f->size; ++col) {
                    const int tile = f->tiles[std::size_t(row * f->size + col)];
                    if (tile < 0) continue;
                    const int x = b.cx - 1 + col;
                    const int y = b.cy - 1 + row;
                    if (x < 0 || y < 0 || x >= map.width || y >= map.height)
                        continue;
                    const SDL_FRect src = atlas.srcRect(tile);
                    const SDL_FRect dst = snapRectToOutputGrid(
                        viewX(v, x, br::kTileSide),
                        viewY(v, y, br::kTileSide), cell, cell, outTr);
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
            const SDL_FRect dst = snapRectToOutputGrid(
                viewX(v, x, br::kTileSide),
                viewY(v, y, br::kTileSide), cell, cell, outTr);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }
    (void)waterPhase;
}

}  // namespace br
