// render/atlas — сборка текстуры атласа тайлов из PNG-листа.
//
// Подробное описание — в render/atlas.h.
//
// Зависимости: SDL3, core/tile_rects.h.
// Потокобезопасность: не требуется.
#include "render/atlas.h"

#include <cstdio>
#include <utility>

namespace br {

TileAtlas::~TileAtlas() { destroy(); }

TileAtlas::TileAtlas(TileAtlas&& other) noexcept
    : tex_(other.tex_), count_(other.count_),
      rects_(std::move(other.rects_)),
      animations_(std::move(other.animations_)),
      tilesetId_(std::move(other.tilesetId_)) {
    other.tex_ = nullptr;
    other.count_ = 0;
}

TileAtlas& TileAtlas::operator=(TileAtlas&& other) noexcept {
    if (this != &other) {
        destroy();
        tex_ = other.tex_;
        count_ = other.count_;
        rects_ = std::move(other.rects_);
        animations_ = std::move(other.animations_);
        tilesetId_ = std::move(other.tilesetId_);
        other.tex_ = nullptr;
        other.count_ = 0;
    }
    return *this;
}

void TileAtlas::destroy() {
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    count_ = 0;
    rects_ = TileRects{};
    animations_ = TileAnimations{};
    tilesetId_.clear();
}

// Собирает текстуру из PNG. Подробное описание — в atlas.h.
bool TileAtlas::build(SDL_Renderer* ren, const std::string& png,
                      const TileRects& rects,
                      const TileAnimations* animations,
                      const std::string& tilesetId) {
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
    // при меньшей высоте источник вышел бы за текстуру.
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
    if (animations) animations_ = *animations;
    else animations_ = TileAnimations{};
    tilesetId_ = tilesetId;
    count_ = int(rects.byTile.size());
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    return true;
}

int TileAtlas::animatedTile(int tile, std::uint64_t timeMs) const {
    if (tilesetId_.empty()) return tile;
    return animations_.frameFor(tilesetId_, tile, timeMs);
}

// Область тайла в атласе. Подробное описание — в atlas.h.
SDL_FRect TileAtlas::srcRect(int tile) const {
    if (tile >= 0 && std::size_t(tile) < rects_.byTile.size()) {
        const TileRect& r = rects_.byTile[std::size_t(tile)];
        if (r.valid())
            return SDL_FRect{float(r.x), float(r.y), float(r.w), float(r.h)};
    }
    return SDL_FRect{0, 0, 0, 0};
}

}  // namespace br
