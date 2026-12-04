// ui/hud_minimap — интерактивная миникарта: реализация.
#include "ui/hud_minimap.h"

#include <algorithm>
#include <cmath>

#include "core/terrain.h"
#include "core/tileset.h"

namespace {

// Яркость «уже видели, но сейчас не видно».
constexpr float kSeenDim = 0.55f;

// Цвет стороны для маркеров.
SDL_Color sideColor(int owner, int playerSide) {
    if (owner == playerSide) return SDL_Color{70, 150, 255, 255};
    if (owner == 2) return SDL_Color{170, 170, 170, 255};
    return SDL_Color{235, 70, 60, 255};
}

// Цвет клетки ландшафта: бумага диапазона местности.
SDL_Color terrainColor(const br::Content& content, int tile) {
    const br::TerrainRange* range = br::terrainFor(content.terrain, tile & 0x7F);
    if (!range) return SDL_Color{60, 60, 60, 255};
    const std::uint32_t paper = range->paper;
    return SDL_Color{std::uint8_t((paper >> 16) & 0xFF),
                     std::uint8_t((paper >> 8) & 0xFF),
                     std::uint8_t(paper & 0xFF), 255};
}

}  // namespace

SDL_FRect minimapRectOnScreen(const MinimapLayoutConfig& config, int windowWidth,
                              int windowHeight) {
    return config.rectFor(windowWidth, windowHeight);
}

bool minimapContains(const MinimapLayoutConfig& config, int windowWidth,
                     int windowHeight, float x, float y) {
    if (!config.enabled) return false;
    const SDL_FRect r = config.rectFor(windowWidth, windowHeight);
    return x >= r.x && y >= r.y && x <= r.x + r.w && y <= r.y + r.h;
}

void minimapCellAt(const MinimapLayoutConfig& config, int windowWidth,
                   int windowHeight, float x, float y, int mapWidth,
                   int mapHeight, int& cx, int& cy) {
    const SDL_FRect r = config.rectFor(windowWidth, windowHeight);
    const float fx = (x - r.x) / std::max(1.0f, r.w);
    const float fy = (y - r.y) / std::max(1.0f, r.h);
    cx = int(std::floor(fx * float(mapWidth)));
    cy = int(std::floor(fy * float(mapHeight)));
    cx = std::clamp(cx, 0, mapWidth - 1);
    cy = std::clamp(cy, 0, mapHeight - 1);
}

void drawMinimap(SDL_Renderer* ren, const MinimapLayoutConfig& config,
                 const br::Content& content, const br::SimState& sim,
                 const br::FogState& fog, const Camera& cam, int playerSide,
                 int windowWidth, int windowHeight) {
    if (!config.enabled || !ren || content.map.width == 0) return;

    const br::MapData& map = content.map;
    const SDL_FRect rect = config.rectFor(windowWidth, windowHeight);
    const float cw = rect.w / float(map.width);
    const float ch = rect.h / float(map.height);

    // Рамка: тёмный фон и золотой контур.
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 8, 10, 12, std::uint8_t(config.opacity));
    SDL_FRect bg{rect.x - config.borderThickness, rect.y - config.borderThickness,
                 rect.w + 2.0f * config.borderThickness,
                 rect.h + 2.0f * config.borderThickness};
    SDL_RenderFillRect(ren, &bg);

    // Ландшафт: 4096 клеток, для миникарты это дёшево.
    const float subCw = cw / float(br::kFogSubDiv);
    const float subCh = ch / float(br::kFogSubDiv);
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            const int tile = int(map.tile(std::uint16_t(x), std::uint16_t(y)));
            const SDL_Color base = terrainColor(content, tile);
            if (!config.showFog) {
                SDL_SetRenderDrawColor(ren, base.r, base.g, base.b, 255);
                const SDL_FRect cell{rect.x + float(x) * cw, rect.y + float(y) * ch,
                                     std::ceil(cw), std::ceil(ch)};
                SDL_RenderFillRect(ren, &cell);
                continue;
            }
            for (int dy = 0; dy < br::kFogSubDiv; ++dy) {
                for (int dx = 0; dx < br::kFogSubDiv; ++dx) {
                    const int sx = x * br::kFogSubDiv + dx;
                    const int sy = y * br::kFogSubDiv + dy;
                    SDL_Color color = base;
                    if (!br::fogSubSeen(fog, sx, sy)) {
                        color = SDL_Color{14, 16, 20, 255};
                    } else if (!br::fogSubVisible(fog, sx, sy)) {
                        color.r = std::uint8_t(float(color.r) * kSeenDim);
                        color.g = std::uint8_t(float(color.g) * kSeenDim);
                        color.b = std::uint8_t(float(color.b) * kSeenDim);
                    }
                    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, 255);
                    const SDL_FRect sub{
                        rect.x + float(sx) * subCw,
                        rect.y + float(sy) * subCh,
                        std::ceil(subCw), std::ceil(subCh)};
                    SDL_RenderFillRect(ren, &sub);
                }
            }
        }
    }

    // Здания и шахты: чуть крупнее клетки, чтобы читались.
    if (config.showBuildings) {
        for (const br::BuildingState& b : sim.buildings) {
            if (!b.alive) continue;
            // Неразведанные здания не выдаём на миникарте.
            if (config.showFog && !br::fogSeen(fog, b.cx, b.cy)) continue;
            SDL_Color color = SDL_Color{210, 190, 90, 255};
            if (b.type >= 0) color = sideColor(b.owner, playerSide);
            SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, 255);
            const float size = 3.0f;
            const SDL_FRect mark{
                rect.x + (float(b.cx) + 0.5f) * cw - size * 0.5f,
                rect.y + (float(b.cy) + 0.5f) * ch - size * 0.5f, size, size};
            SDL_RenderFillRect(ren, &mark);
        }
    }

    // Юниты: свои и враги. Трупы не рисуем.
    for (const br::UnitState& u : sim.units) {
        if (!u.alive) continue;
        const int ux = int(u.x) / br::kCellUnits;
        const int uy = int(u.y) / br::kCellUnits;
        if (config.showFog && !br::fogVisible(fog, ux, uy)) continue;
        const SDL_Color color = sideColor(u.owner, playerSide);
        SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, 255);
        const float size = 2.0f;
        const SDL_FRect mark{
            rect.x + (float(ux) + 0.5f) * cw - size * 0.5f,
            rect.y + (float(uy) + 0.5f) * ch - size * 0.5f, size, size};
        SDL_RenderFillRect(ren, &mark);
    }

    // Рамка текущего вида: границы камеры в клетках.
    const float spanX = float(windowWidth) / (float(br::Tileset::kTileSide) *
                                             float(std::max(1, cam.zoom)));
    const float spanY = float(windowHeight) / (float(br::Tileset::kTileSide) *
                                              float(std::max(1, cam.zoom)));
    const float camX = cam.x / (float(br::Tileset::kTileSide) * float(std::max(1, cam.zoom)));
    const float camY = cam.y / (float(br::Tileset::kTileSide) * float(std::max(1, cam.zoom)));
    SDL_FRect view{rect.x + std::clamp(camX, 0.0f, float(map.width)) * cw,
                   rect.y + std::clamp(camY, 0.0f, float(map.height)) * ch,
                   std::min(spanX, float(map.width)) * cw,
                   std::min(spanY, float(map.height)) * ch};
    SDL_SetRenderDrawColor(ren, 255, 235, 140, 255);
    SDL_RenderRect(ren, &view);
    SDL_SetRenderDrawColor(ren, 255, 235, 140, 90);
    SDL_FRect viewInner{view.x + 1.0f, view.y + 1.0f, std::max(0.0f, view.w - 2.0f),
                        std::max(0.0f, view.h - 2.0f)};
    SDL_RenderRect(ren, &viewInner);

    // Контур миникарты.
    SDL_SetRenderDrawColor(ren, 190, 150, 60, 255);
    SDL_FRect frame{rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, rect.h + 2.0f};
    SDL_RenderRect(ren, &frame);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderRect(ren, &rect);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}
