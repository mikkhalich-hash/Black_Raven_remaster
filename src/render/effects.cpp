// render/effects — атлас эффектов: реализация.
//
// Подробное описание — в render/effects.h.
#include "render/effects.h"

#include "core/file_io.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace br {

EffectAtlas::~EffectAtlas() { destroy(); }

void EffectAtlas::destroy() {
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    xoff_.clear();
    width_ = 0;
    height_ = 0;
    fromPng_ = false;
}

// Собирает атлас. Подробное описание — в effects.h.
//
// Каждый спрайт берётся из своего PNG (assets/sprites/projectiles/<id>.png);
// если файла нет — декодируется из .dat, как раньше. Все спрайты кладутся
// в одну текстуру: так рисуется за один проход.
bool EffectAtlas::build(SDL_Renderer* ren, const EffectsData& data) {
    destroy();
    if (!ren || data.sprites.empty()) return false;

    // Раскладка: спрайты в ряд, кадры подряд.
    xoff_.assign(data.sprites.size(), 0);
    int cursor = 0;
    int maxH = 1;
    for (std::size_t i = 0; i < data.sprites.size(); ++i) {
        xoff_[i] = cursor;
        cursor += data.sprites[i].frames * data.sprites[i].width;
        if (data.sprites[i].height > maxH) maxH = data.sprites[i].height;
    }
    width_ = cursor;
    height_ = maxH;
    if (width_ <= 0) return false;

    SDL_Surface* surf =
        SDL_CreateSurface(width_, height_, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) return false;
    SDL_FillSurfaceRect(surf, nullptr, 0u);

    int pngCount = 0;
    for (std::size_t i = 0; i < data.sprites.size(); ++i) {
        const EffectSprite& sp = data.sprites[i];
        const int fx0 = xoff_[i];

        // 1. Свой PNG-файл спрайта: ширина = кадров * ширина кадра.
        bool done = false;
        if (!sp.png.empty()) {
            if (SDL_Surface* ext = SDL_LoadPNG(sp.png.c_str())) {
                if (ext->w == sp.frames * sp.width && ext->h == sp.height) {
                    for (int frame = 0; frame < sp.frames; ++frame) {
                        const SDL_Rect src{frame * sp.width, 0, sp.width, sp.height};
                        const SDL_Rect dst{fx0 + frame * sp.width, 0, sp.width,
                                           sp.height};
                        SDL_BlitSurface(ext, &src, surf, &dst);
                    }
                    done = true;
                    ++pngCount;
                } else {
                    std::printf("эффекты: %s не подходит (%dx%d, ждали %dx%d)\n",
                                sp.png.c_str(), ext->w, ext->h,
                                sp.frames * sp.width, sp.height);
                }
                SDL_DestroySurface(ext);
            }
        }
        if (done) continue;

        // 2. Иначе — из .dat: белое тело, прозрачный фон.
        std::FILE* f = openFileUtf8(sp.file, "rb");
        if (!f) continue;
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        std::vector<std::uint8_t> raw(std::size_t(size > 0 ? size : 0));
        if (size > 0) std::fread(raw.data(), 1, raw.size(), f);
        std::fclose(f);

        for (int frame = 0; frame < sp.frames; ++frame) {
            const long base = long(sp.offset) + long(frame) * sp.frameBytes;
            const int fx = fx0 + frame * sp.width;
            for (int y = 0; y < sp.height && y < height_; ++y) {
                if (base + y * 2 + 1 >= long(raw.size())) break;
                Uint32* row = static_cast<Uint32*>(static_cast<void*>(
                    static_cast<Uint8*>(surf->pixels) + y * surf->pitch));
                for (int x = 0; x < sp.width; ++x) {
                    const long off = base + (x / 8) * sp.height * 2 + y * 2;
                    if (off + 1 >= long(raw.size())) break;
                    const std::uint8_t v = std::uint8_t(
                        (raw[std::size_t(off)] ^ raw[std::size_t(off + 1)]) ^ 0xFF);
                    if (v & (0x80 >> (x % 8))) continue;   // фон
                    row[fx + x] = 0xFFFFFFFFu;             // тело белое
                }
            }
        }
    }

    tex_ = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (!tex_) return false;
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    fromPng_ = pngCount == int(data.sprites.size());
    if (pngCount > 0)
        std::printf("эффекты: PNG-файлов %d из %zu\n", pngCount,
                    data.sprites.size());
    return true;
}

SDL_FRect EffectAtlas::srcRect(const EffectsData& data, int spriteIndex,
                               int frame) const {
    if (spriteIndex < 0 || std::size_t(spriteIndex) >= xoff_.size())
        return SDL_FRect{0, 0, 0, 0};
    const EffectSprite& sp = data.sprites[std::size_t(spriteIndex)];
    const int f = sp.frames > 0 ? (frame % sp.frames + sp.frames) % sp.frames : 0;
    return SDL_FRect{float(xoff_[std::size_t(spriteIndex)] + f * sp.width),
                     0.0f, float(sp.width), float(sp.height)};
}

}  // namespace br
