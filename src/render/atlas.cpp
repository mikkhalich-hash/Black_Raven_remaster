// render/atlas — сборка текстуры атласа тайлов.
//
// Подробное описание — в render/atlas.h.
//
// Зависимости: SDL3, core/tileset.h, core/terrain.h.
// Потокобезопасность: не требуется.
#include "render/atlas.h"

#include <cstdio>

namespace br {

TileAtlas::~TileAtlas() { destroy(); }

void TileAtlas::destroy() {
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    rows_ = 0;
    count_ = 0;
    fromPng_ = false;
    rects_ = TileRects{};
}

// Собирает текстуру атласа. Подробное описание — в atlas.h.
//
// Порядок работы:
//   1. Считаем размеры: 16 тайлов в ряд, в каждом 16×16 пикселей.
//   2. Рисуем поверхность RGBA попиксельно по битовым маскам.
//   3. Загружаем в текстуру с блендингом и NEAREST-фильтром.
bool TileAtlas::build(SDL_Renderer* ren, const Tileset& tiles,
                      const TerrainData& terrain, bool colorize) {
    destroy();
    if (!ren) return false;
    if (tiles.count <= 0) return false;

    rows_ = (tiles.count + kCols - 1) / kCols;
    count_ = tiles.count;

    const int w = kCols * kTilePx;
    const int h = rows_ * kTilePx;

    SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) return false;

    for (int t = 0; t < tiles.count; ++t) {
        // Цвет: либо из данных местности (colorize), либо монохромно.
        //
        // Раскраска повторяет оригинал: цвет клетки зависит от смысла
        // тайла, а для каймы зданий — от типа здания, к которому кайма
        // относится (иначе рудник получал бы цвет домов).
        //
        // Как считается тип здания (WMAPPER2.CPP, draw_qu):
        //   кайма 128..367 → центр 78 + (t - 128) / 8;
        //   кайма 368..382 → центр 108 + (t - 368) / 3.
        Uint32 ink = 0xFF000000u;    // без раскраски: чёрное по белому
        Uint32 paper = 0xFFFFFFFFu;
        if (colorize) {
            int colorTile = t;
            if (t >= 128 && t <= 367) colorTile = 78 + (t - 128) / 8;
            else if (t >= 368 && t <= 382) colorTile = 108 + (t - 368) / 3;

            const TerrainRange* r = terrainFor(terrain, colorTile);
            // Цвет берётся из данных; если тайл вне диапазонов — серый.
            const std::uint32_t inkRgb = r ? r->ink : 0x808080u;
            const std::uint32_t paperRgb = r ? r->paper : 0x000000u;
            ink = 0xFF000000u | (inkRgb & 0x00FFFFFFu);
            paper = 0xFF000000u | (paperRgb & 0x00FFFFFFu);
        }

        const int baseX = (t % kCols) * kTilePx;
        const int baseY = (t / kCols) * kTilePx;

        for (int y = 0; y < kTilePx; ++y) {
            Uint32* row = static_cast<Uint32*>(static_cast<void*>(
                static_cast<Uint8*>(surf->pixels) + (baseY + y) * surf->pitch));
            for (int x = 0; x < kTilePx; ++x) {
                row[baseX + x] = tiles.pixel(t, x, y) ? ink : paper;
            }
        }
    }

    // Отладка: сохранить атлас в файл, чтобы проверить цвета по пикселям.
    if (const char* dump = SDL_getenv("BR_ATLAS_DUMP")) SDL_SaveBMP(surf, dump);

    tex_ = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (!tex_) return false;

    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    return true;
}

// Собирает атлас из готового цветного PNG. Подробное описание — в atlas.h.
bool TileAtlas::buildColor(SDL_Renderer* ren, const std::string& png,
                           const TileRects& rects) {
    destroy();
    if (!ren || png.empty() || rects.byTile.empty()) return false;

    SDL_Surface* surf = SDL_LoadPNG(png.c_str());
    if (!surf) {
        std::printf("тайлы: не открыть %s: %s\n", png.c_str(), SDL_GetError());
        return false;
    }
    if (surf->w != kCols * kTilePx) {
        std::printf("тайлы: %s шириной %d, ждали %d\n", png.c_str(), surf->w,
                    kCols * kTilePx);
        SDL_DestroySurface(surf);
        return false;
    }
    // Высоту сверяем с тем, что реально нужно прямоугольникам тайлов:
    // при замене набора тайлов PNG правильной ширины, но меньшей высоты
    // давал бы источники вне текстуры.
    int neededH = 0;
    for (const TileRect& r : rects.byTile)
        if (r.valid() && r.y + r.h > neededH) neededH = r.y + r.h;
    if (surf->h < neededH) {
        std::printf("тайлы: %s высотой %d, нужно не меньше %d\n", png.c_str(),
                    surf->h, neededH);
        SDL_DestroySurface(surf);
        return false;
    }

    if (const char* dump = SDL_getenv("BR_TILE_ATLAS_DUMP")) SDL_SaveBMP(surf, dump);
    tex_ = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (!tex_) return false;

    rects_ = rects;
    count_ = int(rects.byTile.size());
    rows_ = 0;
    fromPng_ = true;
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    return true;
}

// Область тайла в атласе. Подробное описание — в atlas.h.
SDL_FRect TileAtlas::srcRect(int tile) const {
    if (fromPng_ && tile >= 0 && std::size_t(tile) < rects_.byTile.size()) {
        const TileRect& r = rects_.byTile[std::size_t(tile)];
        if (r.valid())
            return SDL_FRect{float(r.x), float(r.y), float(r.w), float(r.h)};
        return SDL_FRect{0, 0, 0, 0};
    }
    if (tile < 0 || tile >= count_) tile = 0;
    return SDL_FRect{float((tile % kCols) * kTilePx),
                     float((tile / kCols) * kTilePx),
                     float(kTilePx), float(kTilePx)};
}

}  // namespace br
