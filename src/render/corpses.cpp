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

    // 2. Цветной PNG обязателен: .dat-fallback больше не используется.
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
        if (!texBig_)
            std::printf("трупы: нет цветного PNG %s\n",
                        table.bigPng.c_str());
    }
    return true;
}

SDL_FRect CorpseAtlas::srcRect(const CorpseTable& table, int view) const {
    if (view < 0 || view >= frames_) return SDL_FRect{0, 0, 0, 0};
    if (isBig(table, view)) return SDL_FRect{0, 0, float(bigW_), float(bigH_)};
    // Крупный вид живёт в отдельной текстуре и ячейки в общей не занимает,
    // поэтому мелкие виды после него сдвинуты на одну ячейку. Если же самой
    // текстуры нет (PNG не загрузился), вида нет вовсе — и ячейки для него
    // в общей тоже нет. Иначе для вида bigView получался бы прямоугольник
    // за правой границей атласа.
    if (table.bigView >= 0 && view == table.bigView)
        return SDL_FRect{0, 0, 0, 0};
    const int index = (table.bigView >= 0 && view > table.bigView) ? view - 1 : view;
    const int cells = width_ / kCell;
    if (index < 0 || index >= cells) return SDL_FRect{0, 0, 0, 0};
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
