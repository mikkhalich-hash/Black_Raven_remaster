// ui/hud_minimap — интерактивная миникарта: реализация.
#include "ui/hud_minimap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/terrain.h"
#include "core/tileset.h"
#include "render/scene.h"
#include "ui/hud.h"

namespace {

// Яркость «уже видели, но сейчас не видно».
constexpr float kSeenDim = 0.55f;

// Цвет стороны для маркеров.
SDL_Color sideColor(int owner, int playerSide) {
    if (owner == playerSide) return SDL_Color{70, 150, 255, 255};
    if (owner == 2) return SDL_Color{170, 170, 170, 255};
    return SDL_Color{235, 70, 60, 255};
}

struct MinimapPaletteCache {
    std::string key;
    std::array<SDL_Color, 385> tileColors{};
    SDL_Color fogColor{14, 16, 20, 255};
};

SDL_Color fallbackRangeColor(const br::TerrainData& terrain, int tile) {
    const br::TerrainRange* range = br::terrainFor(terrain, tile);
    if (!range) return SDL_Color{60, 60, 60, 255};
    const std::uint32_t paper = range->paper;
    return SDL_Color{std::uint8_t((paper >> 16) & 0xFF),
                     std::uint8_t((paper >> 8) & 0xFF),
                     std::uint8_t(paper & 0xFF), 255};
}

// Кэш средних цветов тайлов из цветного PNG или монохромного Tileset.
const MinimapPaletteCache& minimapPalette(const br::Content& content) {
    static MinimapPaletteCache cache;
    const std::string nextKey =
        content.tilesetId + "|" + content.tilesetPath + "|" +
        content.tilesetColorPath + "|" + content.tileRectsPath;
    std::string fullKey = nextKey;
    for (const std::string& mod : content.manifest.mods)
        fullKey += "|" + mod;
    if (cache.key == fullKey) return cache;

    cache.key = fullKey;
    for (int t = 0; t < 385; ++t)
        cache.tileColors[std::size_t(t)] =
            fallbackRangeColor(content.terrain, t);

    SDL_Surface* surf = nullptr;
    if (!content.tilesetColorPath.empty())
        surf = SDL_LoadPNG(content.tilesetColorPath.c_str());

    if (surf && (!SDL_MUSTLOCK(surf) || SDL_LockSurface(surf))) {
        const SDL_PixelFormatDetails* fmt =
            SDL_GetPixelFormatDetails(surf->format);
        const int nRects =
            std::min(385, int(content.tileRects.byTile.size()));
        for (int t = 0; t < nRects; ++t) {
            const br::TileRect& r = content.tileRects.byTile[std::size_t(t)];
            if (!r.valid() || r.x < 0 || r.y < 0 || r.x + r.w > surf->w ||
                r.y + r.h > surf->h)
                continue;

            std::uint64_t sumR = 0;
            std::uint64_t sumG = 0;
            std::uint64_t sumB = 0;
            std::uint64_t count = 0;
            for (int py = r.y; py < r.y + r.h; ++py) {
                const Uint8* row =
                    static_cast<const Uint8*>(surf->pixels) +
                    std::size_t(py) * std::size_t(surf->pitch);
                for (int px = r.x; px < r.x + r.w; ++px) {
                    Uint32 pixel = 0;
                    std::memcpy(
                        &pixel,
                        row + std::size_t(px) * fmt->bytes_per_pixel,
                        fmt->bytes_per_pixel);
                    Uint8 cr = 0, cg = 0, cb = 0, ca = 0;
                    SDL_GetRGBA(pixel, fmt, nullptr, &cr, &cg, &cb, &ca);
                    if (ca < 128) continue;
                    sumR += cr;
                    sumG += cg;
                    sumB += cb;
                    ++count;
                }
            }
            if (count > 0) {
                cache.tileColors[std::size_t(t)] = SDL_Color{
                    std::uint8_t(sumR / count), std::uint8_t(sumG / count),
                    std::uint8_t(sumB / count), 255};
            }
        }
        if (SDL_MUSTLOCK(surf)) SDL_UnlockSurface(surf);
    }
    if (surf) SDL_DestroySurface(surf);
    else if (content.tiles.count > 0) {
        const int nTiles = std::min(385, content.tiles.count);
        for (int t = 0; t < nTiles; ++t) {
            const br::TerrainRange* range =
                br::terrainFor(content.terrain, t);
            if (!range) continue;
            std::uint64_t sumR = 0;
            std::uint64_t sumG = 0;
            std::uint64_t sumB = 0;
            for (int py = 0; py < br::Tileset::kTileSide; ++py) {
                for (int px = 0; px < br::Tileset::kTileSide; ++px) {
                    const std::uint32_t c =
                        content.tiles.pixel(t, px, py) ? range->ink
                                                       : range->paper;
                    sumR += (c >> 16) & 0xFF;
                    sumG += (c >> 8) & 0xFF;
                    sumB += c & 0xFF;
                }
            }
            cache.tileColors[std::size_t(t)] = SDL_Color{
                std::uint8_t(sumR / 256), std::uint8_t(sumG / 256),
                std::uint8_t(sumB / 256), 255};
        }
    }

    std::uint32_t gr = 0, gg = 0, gb = 0;
    for (int t = 1; t <= 6; ++t) {
        gr += cache.tileColors[std::size_t(t)].r;
        gg += cache.tileColors[std::size_t(t)].g;
        gb += cache.tileColors[std::size_t(t)].b;
    }
    cache.fogColor = SDL_Color{
        std::uint8_t(std::clamp(int(gr / 6 * 18 / 100), 8, 32)),
        std::uint8_t(std::clamp(int(gg / 6 * 18 / 100), 10, 32)),
        std::uint8_t(std::clamp(int(gb / 6 * 18 / 100), 12, 36)), 255};
    return cache;
}

// Выравнивает внутреннюю область миникарты по внешнему контуру боковой панели.
SDL_FRect alignedMinimapRect(const MinimapLayoutConfig& config, int windowWidth,
                             int windowHeight) {
    const SDL_FRect base = config.rectFor(windowWidth, windowHeight);
    if (!config.enabled || base.w <= 0.0f) return base;
    const PanelFrame pf = panelFrame(windowWidth, windowHeight);
    const float border = pf.scale;
    const float outerX = pf.x + pf.scale;
    const float outerW = std::max(32.0f, pf.w - pf.scale * 2.0f);
    const float innerW = std::max(16.0f, outerW - border * 2.0f);
    const float innerH = innerW;
    const float innerY = std::max(4.0f + border, pf.y - innerH - border - 2.0f);
    return SDL_FRect{outerX + border, innerY, innerW, innerH};
}


// Кэш потоковой текстуры миникарты (ландшафт + туман).
struct MinimapTextureCache {
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;
    // Поколение рендерера, при котором создана текстура: одного указателя
    // мало, новый рендерер может получить освободившийся адрес.
    unsigned generation = 0;
    int texW = 0;
    int texH = 0;
    int lastTick = -1;
    int lastSide = -1;
    bool lastShowFog = false;
    std::string lastTilesetKey;
    std::vector<Uint32> pixels;
};
MinimapTextureCache gMinimapTex;

}  // namespace

SDL_FRect minimapRectOnScreen(const MinimapLayoutConfig& config, int windowWidth,
                              int windowHeight) {
    return alignedMinimapRect(config, windowWidth, windowHeight);
}

bool minimapContains(const MinimapLayoutConfig& config, int windowWidth,
                     int windowHeight, float x, float y) {
    if (!config.enabled) return false;
    const SDL_FRect r = alignedMinimapRect(config, windowWidth, windowHeight);
    return x >= r.x && y >= r.y && x <= r.x + r.w && y <= r.y + r.h;
}

void minimapCellAt(const MinimapLayoutConfig& config, int windowWidth,
                   int windowHeight, float x, float y, int mapWidth,
                   int mapHeight, int& cx, int& cy) {
    const SDL_FRect r = alignedMinimapRect(config, windowWidth, windowHeight);
    const float fx = (x - r.x) / std::max(1.0f, r.w);
    const float fy = (y - r.y) / std::max(1.0f, r.h);
    cx = int(std::floor(fx * float(mapWidth)));
    cy = int(std::floor(fy * float(mapHeight)));
    cx = std::clamp(cx, 0, mapWidth - 1);
    cy = std::clamp(cy, 0, mapHeight - 1);
}

void drawMinimap(SDL_Renderer* ren, const MinimapLayoutConfig& config,
                 const br::Content& content, const br::SimState& sim,
                 const br::FogState& fog, int camZoom, float camX, float camY,
                 int playerSide, int windowWidth, int windowHeight) {
    if (!config.enabled || !ren || content.map.width == 0) return;

    const br::MapData& map = content.map;
    const SDL_FRect rect = alignedMinimapRect(config, windowWidth, windowHeight);
    const float border = panelFrame(windowWidth, windowHeight).scale;
    const float cw = rect.w / float(map.width);
    const float ch = rect.h / float(map.height);

    // Фон миникарты.
    const MinimapPaletteCache& pal = minimapPalette(content);
    const SDL_Color unexplored = pal.fogColor;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, unexplored.r, unexplored.g, unexplored.b,
                           std::uint8_t(config.opacity));
    SDL_FRect bg{rect.x - border, rect.y - border,
                 rect.w + 2.0f * border, rect.h + 2.0f * border};
    SDL_RenderFillRect(ren, &bg);

    // Кэшируем потоковую текстуру ландшафта и тумана: один draw call
    // вместо десятков тысяч SDL_RenderFillRect.
    MinimapTextureCache& texCache = gMinimapTex;
    const int texW = int(map.width) * br::kFogSubDiv;
    const int texH = int(map.height) * br::kFogSubDiv;
    const unsigned gen = br::rendererGeneration();
    if (texCache.generation != gen || texCache.ren != ren ||
        texCache.texW != texW || texCache.texH != texH) {
        // Старую текстуру освобождаем, только если она принадлежит этому же
        // рендереру и его поколению. Текстуру уничтоженного рендерера
        // освобождать нельзя (и не нужно — SDL удалил её вместе с ним).
        if (texCache.tex && texCache.ren == ren && texCache.generation == gen)
            SDL_DestroyTexture(texCache.tex);
        texCache.tex = nullptr;
        texCache.ren = ren;
        texCache.generation = gen;
        texCache.texW = texW;
        texCache.texH = texH;
        texCache.lastTick = -1;
        texCache.tex = SDL_CreateTexture(
            ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
            texW, texH);
        if (texCache.tex)
            SDL_SetTextureScaleMode(texCache.tex, SDL_SCALEMODE_NEAREST);
        texCache.pixels.assign(std::size_t(texW) * std::size_t(texH), 0u);
    }
    if (texCache.tex) {
        const bool dirty = texCache.lastTick != sim.tick ||
                           texCache.lastSide != playerSide ||
                           texCache.lastShowFog != config.showFog ||
                           texCache.lastTilesetKey != pal.key;
        if (dirty) {
            texCache.lastTick = sim.tick;
            texCache.lastSide = playerSide;
            texCache.lastShowFog = config.showFog;
            texCache.lastTilesetKey = pal.key;
            auto packAbgr = [](SDL_Color c) -> Uint32 {
                return (Uint32(c.a) << 24) | (Uint32(c.b) << 16) |
                       (Uint32(c.g) << 8) | Uint32(c.r);
            };
            // Неразведанное — чистый чёрный, как заливка на основном экране:
            // раньше брался цвет, производный от тайлов местности, и под ним
            // угадывался рельеф.
            const Uint32 unexploredPx = packAbgr(SDL_Color{0, 0, 0, 255});
            for (int y = 0; y < map.height; ++y) {
                for (int x = 0; x < map.width; ++x) {
                    const int tile = br::resolveTile(map, x, y);
                    const SDL_Color base =
                        pal.tileColors[std::size_t((tile >= 0 && tile < 385) ? tile : 0)];
                    const Uint32 basePx = packAbgr(base);
                    for (int dy = 0; dy < br::kFogSubDiv; ++dy) {
                        const int sy = y * br::kFogSubDiv + dy;
                        Uint32* rowPtr = texCache.pixels.data() +
                                         std::size_t(sy) * std::size_t(texW);
                        for (int dx = 0; dx < br::kFogSubDiv; ++dx) {
                            const int sx = x * br::kFogSubDiv + dx;
                            if (!config.showFog) {
                                rowPtr[sx] = basePx;
                            } else if (!br::fogSubSeen(fog, sx, sy)) {
                                rowPtr[sx] = unexploredPx;
                            } else if (!br::fogSubVisible(fog, sx, sy)) {
                                SDL_Color dim{
                                    std::uint8_t(float(base.r) * kSeenDim),
                                    std::uint8_t(float(base.g) * kSeenDim),
                                    std::uint8_t(float(base.b) * kSeenDim),
                                    255};
                                rowPtr[sx] = packAbgr(dim);
                            } else {
                                rowPtr[sx] = basePx;
                            }
                        }
                    }
                }
            }
            SDL_UpdateTexture(texCache.tex, nullptr, texCache.pixels.data(),
                              texW * int(sizeof(Uint32)));
        }
        SDL_RenderTexture(ren, texCache.tex, nullptr, &rect);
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
    // Учитываем только игровую область без правой и нижней панелей HUD.
    const float viewW = std::max(64.0f, panelFrame(windowWidth, windowHeight).x);
    const float viewH =
        std::max(64.0f, float(windowHeight - gUi.bottom.height));
    const float tilePx =
        float(br::Tileset::kTileSide) * float(std::max(1, camZoom));
    const float spanX = viewW / tilePx;
    const float spanY = viewH / tilePx;
    const float vx = std::clamp(camX / tilePx, 0.0f, float(map.width));
    const float vy = std::clamp(camY / tilePx, 0.0f, float(map.height));
    SDL_FRect view{rect.x + vx * cw,
                   rect.y + vy * ch,
                   std::min(spanX, float(map.width) - vx) * cw,
                   std::min(spanY, float(map.height) - vy) * ch};
    SDL_SetRenderDrawColor(ren, 255, 235, 140, 255);
    SDL_RenderRect(ren, &view);
    SDL_SetRenderDrawColor(ren, 255, 235, 140, 90);
    SDL_FRect viewInner{view.x + 1.0f, view.y + 1.0f, std::max(0.0f, view.w - 2.0f),
                        std::max(0.0f, view.h - 2.0f)};
    SDL_RenderRect(ren, &viewInner);

    // Контур миникарты в стиле боковой панели (толщина pf.scale, светло-серый).
    SDL_SetRenderDrawColor(ren, 184, 184, 184, 255);
    const SDL_FRect bTop{bg.x, bg.y, bg.w, border};
    const SDL_FRect bBot{bg.x, bg.y + bg.h - border, bg.w, border};
    const SDL_FRect bLeft{bg.x, bg.y, border, bg.h};
    const SDL_FRect bRight{bg.x + bg.w - border, bg.y, border, bg.h};
    SDL_RenderFillRect(ren, &bTop);
    SDL_RenderFillRect(ren, &bBot);
    SDL_RenderFillRect(ren, &bLeft);
    SDL_RenderFillRect(ren, &bRight);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void invalidateMinimapCache() {
    // Текстуру не уничтожаем — только помечаем, что её содержимое устарело:
    // при следующем кадре ландшафт и туман перерисуются из нового content.
    gMinimapTex.lastTick = -1;
    gMinimapTex.lastSide = -1;
    gMinimapTex.lastTilesetKey.clear();
}

void destroyMinimapResources() {
    if (gMinimapTex.tex) SDL_DestroyTexture(gMinimapTex.tex);
    gMinimapTex = MinimapTextureCache{};
}
