// render/units — сборка текстуры атласа юнитов.
//
// Подробное описание — в render/units.h.
//
// Зависимости: SDL3, core/sprites.h, core/units.h.
// Потокобезопасность: не требуется.
#include "render/units.h"

#include <cstdio>

namespace br {

UnitAtlas::~UnitAtlas() { destroy(); }

void UnitAtlas::destroy() {
    // Тонированные варианты (0 — это же tex_, его не трогаем дважды).
    for (SDL_Texture*& t : texPal_) {
        if (t && t != tex_) SDL_DestroyTexture(t);
        t = nullptr;
    }
    texPal_.clear();
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    rows_ = 0;
    total_ = 0;
    base_.clear();
    frames_.clear();
    external_.clear();
}

// Собирает текстуру со всеми кадрами. Подробное описание — в units.h.
//
// Порядок работы:
//   1. Раскладка: base[type] — индекс первого кадра типа в общей сетке.
//   2. Ячейка 24×24; спрайт прижимается к низу ячейки.
//   3. Тело — белое непрозрачное, фон — прозрачный.
bool UnitAtlas::build(SDL_Renderer* ren, const UnitCatalog& catalog,
                      const UnitSheets& sheets, bool flipY,
                      const std::string& overrideDir) {
    destroy();
    if (!ren) return false;
    if (catalog.units.empty()) return false;

    // Раскладка кадров: типы идут подряд, у каждого своё число кадров.
    int maxId = 0;
    for (const UnitSprite& u : catalog.units)
        if (u.id > maxId) maxId = u.id;

    base_.assign(std::size_t(maxId) + 1, -1);
    frames_.assign(std::size_t(maxId) + 1, 0);
    external_.assign(std::size_t(maxId) + 1, 0);

    int index = 0;
    for (const UnitSprite& u : catalog.units) {
        base_[std::size_t(u.id)] = index;
        // Для типов с зеркальными спрайтами кадров в атласе больше, чем
        // в листе: недостающие достраиваются отражением.
        frames_[std::size_t(u.id)] = u.totalFrames();
        index += u.totalFrames();
    }
    total_ = index;
    if (total_ <= 0) return false;

    rows_ = (total_ + kCols - 1) / kCols;
    const int w = kCols * kCell;
    const int h = rows_ * kCell;

    SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) return false;

    const Uint32 ink = 0xFFFFFFFFu;    // белый непрозрачный — тонируется при выводе
    const Uint32 clear = 0x00000000u;  // прозрачный фон

    for (const UnitSprite& u : catalog.units) {
        // Спрайт центрируется по горизонтали и прижимается к низу ячейки:
        // 16-пиксельный рисунок окажется в серединe нижних 16 строк, и при
        // выводе на карту встанет ровно по клетке.
        const int offX = (kCell - u.width) / 2;
        const int offY = kCell - u.height;
        const int total = u.totalFrames();
        const int steps = u.steps > 0 ? u.steps : 1;

        // Внешний спрайт: <id>.png с кадрами подряд. Если он есть, кадры
        // берутся из него, а не из .dat — с любыми цветами и прозрачностью.
        SDL_Surface* external = nullptr;
        int extCellW = 0;
        {
            // Сначала путь из данных (для новых типов), иначе поиск
            // подмены по номеру типа в каталоге overrideDir.
            std::string path = u.png;
            if (path.empty() && !overrideDir.empty())
                path = overrideDir + "/" + std::to_string(u.id) + ".png";
            if (!path.empty()) external = SDL_LoadPNG(path.c_str());
            else external = nullptr;
            if (external) {
                if (external->w % total != 0) {
                    std::printf("спрайт типа %d: ширина %d не делится на %d кадров, "
                                "файл пропущен\n", u.id, external->w, total);
                    SDL_DestroySurface(external);
                    external = nullptr;
                } else {
                    extCellW = external->w / total;
                    external_[std::size_t(u.id)] = 1;
                    std::printf("спрайт типа %d: внешний, кадров %d по %dx%d\n",
                                u.id, total, extCellW, external->h);
                }
            }
        }
        for (int f = 0; f < total; ++f) {
            // Кадр за пределами листа — зеркальное отражение кадра другого
            // направления. Какое именно, задаёт mirrorMap из данных:
            // порядок направлений в игре идёт по часовой стрелке.
            const bool mirrored = f >= u.frames;
            int source = f;
            if (mirrored) {
                const int dir = (f / steps) % u.directions;
                const int step = f % steps;
                const int srcDir = u.mirrorMap[dir & 7];
                source = (srcDir % u.directions) * steps + step;
                if (source >= u.frames) source = source % u.frames;
            }
            const int idx = base_[std::size_t(u.id)] + f;
            const int baseX = (idx % kCols) * kCell;
            const int baseY = (idx / kCols) * kCell;

            if (external) {
                // Метка кадра в PNG: область extCellW×h, растягиваем в ячейку.
                const SDL_Rect src{int(std::size_t(f) * std::size_t(extCellW)), 0,
                                   extCellW, external->h};
                const SDL_Rect dstCell{baseX + offX, baseY + offY,
                                       u.width, u.height};
                SDL_BlitSurfaceScaled(external, &src, surf, &dstCell,
                                      SDL_SCALEMODE_NEAREST);
                continue;
            }
            for (int y = 0; y < kCell; ++y) {
                Uint32* row = static_cast<Uint32*>(static_cast<void*>(
                    static_cast<Uint8*>(surf->pixels) + (baseY + y) * surf->pitch));
                for (int x = 0; x < kCell; ++x) row[baseX + x] = clear;

                const int sy = y - offY;
                if (sy < 0 || sy >= u.height) continue;
                const int srcY = flipY ? (u.height - 1 - sy) : sy;
                for (int i = 0; i < u.width && offX + i < kCell; ++i) {
                    // В листах единица — маска, тело образуется нулями.
                    // Для зеркального кадра берём пиксель с другого края.
                    const int sx = mirrored ? (u.width - 1 - i) : i;
                    if (!unitPixel(sheets, u, source, sx, srcY))
                        row[baseX + offX + i] = ink;
                }
            }
        }
        if (external) SDL_DestroySurface(external);
    }

    // Отладка: сохранить атлас в файл, чтобы сверять кадры по пикселям.
    if (const char* dump = SDL_getenv("BR_UNITS_DUMP")) SDL_SaveBMP(surf, dump);

    {
    }

    // Отладка: сохранить атлас в файл, чтобы проверить цвета по пикселям.
    if (const char* dump = SDL_getenv("BR_ATLAS_DUMP")) SDL_SaveBMP(surf, dump);

    tex_ = SDL_CreateTextureFromSurface(ren, surf);
    if (!tex_) {
        SDL_DestroySurface(surf);
        return false;
    }

    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);

    // Варианты по сторонам. 0/1/3 — обычный атлас; 2 (пленные) — копия,
    // где кадры людей и кунгов заменены отдельными PNG из
    // sprites/units/prisoners. Если набора нет — остаётся обычный атлас.
    texPal_.assign(4, nullptr);
    texPal_[0] = tex_;
    texPal_[1] = tex_;
    texPal_[3] = tex_;

    if (SDL_Surface* prison =
            SDL_CreateSurface(surf->w, surf->h, SDL_PIXELFORMAT_ARGB8888)) {
        SDL_BlitSurface(surf, nullptr, prison, nullptr);
        int replaced = 0;
        for (const UnitSprite& u : catalog.units) {
            const std::string path = "assets/sprites/units/prisoners/" +
                                     std::to_string(u.id) + ".png";
            SDL_Surface* ext = SDL_LoadPNG(path.c_str());
            if (!ext) continue;
            const int total = u.totalFrames();
            if (total <= 0 || ext->w % total != 0) {
                SDL_DestroySurface(ext);
                continue;
            }
            const int cellW = ext->w / total;
            const int offX = (kCell - u.width) / 2;
            const int offY = kCell - u.height;
            for (int f = 0; f < total; ++f) {
                const int idx = base_[std::size_t(u.id)] + f;
                const SDL_Rect src{int(std::size_t(f) * std::size_t(cellW)), 0,
                                   cellW, ext->h};
                const SDL_Rect dst{(idx % kCols) * kCell + offX,
                                   (idx / kCols) * kCell + offY, u.width,
                                   u.height};
                SDL_BlitSurfaceScaled(ext, &src, prison, &dst,
                                      SDL_SCALEMODE_NEAREST);
            }
            SDL_DestroySurface(ext);
            ++replaced;
        }
        if (replaced > 0)
            std::printf("юниты: набор пленных, спрайтов %d\n", replaced);
        texPal_[2] = SDL_CreateTextureFromSurface(ren, prison);
        SDL_DestroySurface(prison);
        if (texPal_[2]) {
            SDL_SetTextureScaleMode(texPal_[2], SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(texPal_[2], SDL_BLENDMODE_BLEND);
        }
    }
    SDL_DestroySurface(surf);
    return true;
}

// Текстура под палитру стороны. Описание — в units.h.
SDL_Texture* UnitAtlas::texture(int owner) const {
    if (owner < 0 || std::size_t(owner) >= texPal_.size()) return tex_;
    return texPal_[std::size_t(owner)] ? texPal_[std::size_t(owner)] : tex_;
}

// Область кадра в атласе. Подробное описание — в units.h.
bool UnitAtlas::isExternal(int typeId) const {
    if (typeId < 0 || std::size_t(typeId) >= external_.size()) return false;
    return external_[std::size_t(typeId)] != 0;
}

SDL_FRect UnitAtlas::srcRect(int typeId, int frame) const {
    if (typeId < 0 || std::size_t(typeId) >= base_.size()) return SDL_FRect{0, 0, 0, 0};
    const int base = base_[std::size_t(typeId)];
    const int frames = frames_[std::size_t(typeId)];
    if (base < 0 || frames <= 0) return SDL_FRect{0, 0, 0, 0};

    if (frame < 0) frame = 0;
    const int idx = base + (frame % frames);
    return SDL_FRect{float((idx % kCols) * kCell),
                     float((idx / kCols) * kCell),
                     float(kCell), float(kCell)};
}

}  // namespace br
