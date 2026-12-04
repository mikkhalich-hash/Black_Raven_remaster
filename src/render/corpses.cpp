// render/corpses — атлас спрайтов трупов: реализация.
//
// Подробное описание — в render/corpses.h.
#include "render/corpses.h"

#include "core/file_io.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace br {

namespace {

// Размер ячейки мелкого трупа: 16x16.
constexpr int kCell = 16;

// Читает .dat и собирает поверхность из count кадров w×h.
//
// Формат: колонки по 8 пикселей, 2 байта на строку (маска, маска^данные);
// тело — нулевые биты. Возвращает nullptr, если файл не открылся.
SDL_Surface* decodeDat(const std::string& file, int offset, int w, int h,
                       int frameBytes, int count) {
    std::FILE* f = openFileUtf8(file, "rb");
    if (!f) return nullptr;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<std::uint8_t> raw(std::size_t(size > 0 ? size : 0));
    if (size > 0) std::fread(raw.data(), 1, raw.size(), f);
    std::fclose(f);

    SDL_Surface* surf = SDL_CreateSurface(w * count, h, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) return nullptr;
    SDL_FillSurfaceRect(surf, nullptr, 0u);

    for (int v = 0; v < count; ++v) {
        const long base = long(offset) + long(v) * frameBytes;
        for (int y = 0; y < h; ++y) {
            Uint32* row = static_cast<Uint32*>(static_cast<void*>(
                static_cast<Uint8*>(surf->pixels) + y * surf->pitch));
            for (int x = 0; x < w; ++x) {
                const long off = base + (x / 8) * h * 2 + y * 2;
                if (off + 1 >= long(raw.size())) continue;
                const std::uint8_t v2 = std::uint8_t(
                    (raw[std::size_t(off)] ^ raw[std::size_t(off + 1)]) ^ 0xFF);
                if (v2 & (0x80 >> (x % 8))) continue;   // фон
                row[v * w + x] = 0xFFFFFFFFu;           // тело белое
            }
        }
    }
    return surf;
}

}  // namespace

CorpseAtlas::~CorpseAtlas() { destroy(); }

void CorpseAtlas::destroy() {
    if (texBig_ && texBig_ != tex_) SDL_DestroyTexture(texBig_);
    texBig_ = nullptr;
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    frames_ = 0;
    bigW_ = bigH_ = 0;
    fromPng_ = false;
    bigFromPng_ = false;
}

bool CorpseAtlas::build(SDL_Renderer* ren, const CorpseTable& table) {
    destroy();
    if (table.views.empty()) return false;

    frames_ = int(table.views.size());
    // Крупный вид живёт в отдельной текстуре и не занимает ячейку в общей.
    const int smallCount = frames_ - (table.bigView >= 0 ? 1 : 0);
    width_ = smallCount * kCell;
    height_ = kCell;

    // 1. Мелкие трупы: цветной PNG-атлас, если задан.
    if (!table.png.empty()) {
        if (SDL_Surface* s = SDL_LoadPNG(table.png.c_str())) {
            if (s->w == width_ && s->h == table.height) {
                tex_ = SDL_CreateTextureFromSurface(ren, s);
                if (tex_) {
                    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
                    fromPng_ = true;
                    std::printf("трупы: PNG-атлас %s\n", table.png.c_str());
                }
            } else {
                std::printf("трупы: %s не подходит (%dx%d, ждали %dx%d)\n",
                            table.png.c_str(), s->w, s->h, width_,
                            table.height);
            }
            SDL_DestroySurface(s);
        }
    }

    // 2. Иначе — из .dat: белое тело, прозрачный фон.
    if (!tex_) {
        if (SDL_Surface* surf = decodeDat(table.file, table.offset, table.width,
                                          table.height, table.frameBytes,
                                          smallCount)) {
            tex_ = SDL_CreateTextureFromSurface(ren, surf);
            SDL_DestroySurface(surf);
        }
    }
    if (!tex_) return false;
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);

    // 3. Крупный труп (катапульта): отдельная текстура 24x24.
    if (table.bigView >= 0 && table.bigView < frames_) {
        bigW_ = table.bigWidth;
        bigH_ = table.bigHeight;
        if (!table.bigPng.empty()) {
            if (SDL_Surface* s = SDL_LoadPNG(table.bigPng.c_str())) {
                if (s->w == bigW_ && s->h == bigH_) {
                    texBig_ = SDL_CreateTextureFromSurface(ren, s);
                    if (texBig_) {
                        SDL_SetTextureBlendMode(texBig_, SDL_BLENDMODE_BLEND);
                        SDL_SetTextureScaleMode(texBig_, SDL_SCALEMODE_NEAREST);
                        bigFromPng_ = true;
                    }
                } else {
                    std::printf("трупы: %s не подходит (%dx%d, ждали %dx%d)\n",
                                table.bigPng.c_str(), s->w, s->h, bigW_, bigH_);
                }
                SDL_DestroySurface(s);
            }
        }
        if (!texBig_ && !table.bigFile.empty()) {
            if (SDL_Surface* surf = decodeDat(table.bigFile, table.bigOffset,
                                              bigW_, bigH_, table.bigFrameBytes,
                                              1)) {
                texBig_ = SDL_CreateTextureFromSurface(ren, surf);
                SDL_DestroySurface(surf);
                if (texBig_) {
                    SDL_SetTextureBlendMode(texBig_, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(texBig_, SDL_SCALEMODE_NEAREST);
                }
            }
        }
    }
    return true;
}

SDL_FRect CorpseAtlas::srcRect(const CorpseTable& table, int view) const {
    if (view < 0 || view >= frames_) return SDL_FRect{0, 0, 0, 0};
    if (isBig(table, view)) return SDL_FRect{0, 0, float(bigW_), float(bigH_)};
    // Если крупный вид стоит не последним, мелкие после него сдвигаются.
    const int index = (table.bigView >= 0 && view > table.bigView) ? view - 1 : view;
    return SDL_FRect{float(index * kCell), 0.0f, float(kCell), float(kCell)};
}

bool CorpseAtlas::isBig(const CorpseTable& table, int view) const {
    return table.bigView >= 0 && view == table.bigView && texBig_ != nullptr;
}

SDL_Texture* CorpseAtlas::textureFor(const CorpseTable& table, int view) const {
    if (isBig(table, view)) return texBig_;
    return tex_;
}

bool CorpseAtlas::fromPngFor(const CorpseTable& table, int view) const {
    return isBig(table, view) ? bigFromPng_ : fromPng_;
}

}  // namespace br
