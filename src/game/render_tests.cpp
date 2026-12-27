// game/render_tests — проверка кадров воды.
#include "game/render_tests.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include <SDL3/SDL.h>

#include "core/json.h"
#include "core/file_io.h"
#include "core/tile_rects.h"
#include "render/font.h"
#include "render/world_view.h"

namespace br {

namespace {

struct Rgba {
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
};

Rgba pixelAt(SDL_Surface* surface, int x, int y) {
    const SDL_PixelFormatDetails* details =
        SDL_GetPixelFormatDetails(surface->format);
    if (!details || details->bytes_per_pixel == 0) return Rgba{};
    const Uint8* row = static_cast<const Uint8*>(surface->pixels) +
                       std::size_t(y) * std::size_t(surface->pitch);
    Uint32 pixel = 0;
    std::memcpy(&pixel,
                row + std::size_t(x) * std::size_t(details->bytes_per_pixel),
                std::size_t(details->bytes_per_pixel));
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    Uint8 a = 0;
    SDL_GetRGBA(pixel, details, nullptr, &r, &g, &b, &a);
    return Rgba{r, g, b};
}

}  // namespace

int runWaterTests() {
    int fails = 0;
    auto check = [&](const std::string& what, bool ok) {
        std::printf("  %-56s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // Фон меню скрывает привязанные к юнитам эффекты заклинаний: иначе
    // технический invulnTicks стартовых людей рисовал бы сферу бессмертия.
    {
        br::UnitState u;
        u.invulnTicks = 1000;
        check("эффект юнита: сфера бессмертия рисуется в игре",
              unitSpellEffectVisible(u, true));
        check("эффект юнита: фон меню скрывает сферу",
              !unitSpellEffectVisible(u, false));
    }

    // Стыки тайлов при дробном смещении камеры (зум 3x, scale = 48).
    {
        const float scale = 48.0f;
        bool integerBounds = true;
        bool sharedEdges = true;
        for (float off : {0.0f, 0.25f, 0.5f, 0.9f, 1.4f}) {
            const SDL_FRect a = tileDstRect(off, off, scale);
            const SDL_FRect right = tileDstRect(off + scale, off, scale);
            const SDL_FRect below = tileDstRect(off, off + scale, scale);
            integerBounds = integerBounds && a.x == std::round(a.x) &&
                            a.y == std::round(a.y) &&
                            a.w == std::round(a.w) &&
                            a.h == std::round(a.h);
            sharedEdges = sharedEdges && a.x + a.w == right.x &&
                          a.y + a.h == below.y;
        }
        check("тайлы: целые границы при дробном смещении", integerBounds);
        check("тайлы: соседние клетки делят границу", sharedEdges);
    }

    // Стыки тайлов при дробном масштабе вывода (uiScale 125% / 150%).
    {
        const float scale = 48.0f;
        bool physAligned = true;
        for (float uiScale : {1.25f, 1.5f}) {
            br::OutputTransform tr;
            tr.sx = uiScale;
            tr.sy = uiScale;
            tr.offX = 13.5f;
            tr.offY = 7.25f;
            for (float off : {0.0f, 0.3f, 0.7f, 1.2f}) {
                const SDL_FRect a = tileDstRect(off, off, scale, tr);
                const SDL_FRect right =
                    tileDstRect(off + scale, off, scale, tr);
                const SDL_FRect below =
                    tileDstRect(off, off + scale, scale, tr);
                const float aRightPhys = tr.offX + (a.x + a.w) * tr.sx;
                const float rightLeftPhys = tr.offX + right.x * tr.sx;
                const float aBotPhys = tr.offY + (a.y + a.h) * tr.sy;
                const float belowTopPhys = tr.offY + below.y * tr.sy;
                if (std::fabs(aRightPhys - rightLeftPhys) > 1e-4f ||
                    std::fabs(aBotPhys - belowTopPhys) > 1e-4f) {
                    physAligned = false;
                }
            }
        }
        check("тайлы: стык в физических пикселях при 125%/150%",
              physAligned);
    }

    json::Value root;
    std::string err;
    if (!json::parseFile("assets/data/tile_rects.json", root, err)) {
        std::printf("вода: %s\n", err.c_str());
        return 1;
    }
    const json::Value* sets = root.find("sets");
    if (!sets) {
        std::printf("вода: нет sets\n");
        return 1;
    }

    for (const char* setName : {"w1land", "w2land", "w4land"}) {
        const json::Value* set = sets->find(setName);
        if (!set) continue;
        const json::Value* atlas = set->find("atlas");
        const json::Value* rects = set->find("rects");
        if (!atlas || !rects) continue;
        const std::string path = "assets/" + atlas->asString();
        SDL_Surface* surface = SDL_LoadPNG(path.c_str());
        if (!surface) {
            check(std::string(setName) + ": PNG не открыт", false);
            continue;
        }
        if (SDL_MUSTLOCK(surface) && !SDL_LockSurface(surface)) {
            check(std::string(setName) + ": не заблокировать поверхность", false);
            SDL_DestroySurface(surface);
            continue;
        }
        int solid = 0;
        int checked = 0;
        for (int t = 113; t <= 127; ++t) {
            if (std::size_t(t) >= rects->items().size()) continue;
            const json::Value& r = rects->items()[std::size_t(t)];
            if (!r.isArray() || r.items().size() != 4) continue;
            const int rx = r.items()[0].asInt();
            const int ry = r.items()[1].asInt();
            const int rw = r.items()[2].asInt();
            const int rh = r.items()[3].asInt();
            if (rx < 0 || ry < 0 || rx + rw > surface->w ||
                ry + rh > surface->h || rw <= 0 || rh <= 0) {
                check(std::string(setName) + ": кадр " + std::to_string(t) +
                          " вне атласа",
                      false);
                continue;
            }
            ++checked;
            const Rgba first = pixelAt(surface, rx, ry);
            bool oneColor = true;
            for (int y = 0; y < rh && oneColor; ++y)
                for (int x = 0; x < rw; ++x) {
                    const Rgba c = pixelAt(surface, rx + x, ry + y);
                    if (c.r != first.r || c.g != first.g || c.b != first.b) {
                        oneColor = false;
                        break;
                    }
                }
            if (oneColor) ++solid;
        }
        check(std::string(setName) + ": 15 кадров воды", checked == 15);
        check(std::string(setName) + ": нет сплошных кадров", solid == 0);
        if (SDL_MUSTLOCK(surface)) SDL_UnlockSurface(surface);
        SDL_DestroySurface(surface);
    }

    std::printf("итог: %s\n", fails == 0 ? "вода в порядке" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

int validateAtlases(const Content& content, const std::string& unitsDir) {
    int fails = 0;
    auto checkPng = [&](const std::string& label, const std::string& path,
                        int frames, bool required) {
        if (path.empty()) {
            if (required) {
                std::printf("  ошибка: %s — не задан путь PNG\n",
                            label.c_str());
                ++fails;
            }
            return;
        }
        SDL_Surface* surf = SDL_LoadPNG(path.c_str());
        if (!surf) {
            if (required) {
                std::printf("  ошибка: %s (%s) — не открыт: %s\n",
                            label.c_str(), path.c_str(), SDL_GetError());
                ++fails;
            }
            return;
        }
        if (frames <= 0 || surf->w % frames != 0 || surf->h <= 0) {
            std::printf("  ошибка: %s (%s) — размер %dx%d не кратен %d кадрам\n",
                        label.c_str(), path.c_str(), surf->w, surf->h, frames);
            ++fails;
        }
        SDL_DestroySurface(surf);
    };

    for (const UnitSprite& u : content.catalog.units) {
        std::string path = u.png;
        if (path.empty() && !unitsDir.empty())
            path = unitsDir + "/" + std::to_string(u.id) + ".png";
        checkPng("юнит " + std::to_string(u.id), path, u.frames, true);

        if (!unitsDir.empty()) {
            const std::string prisonPath =
                unitsDir + "/prisoners/" + std::to_string(u.id) + ".png";
            checkPng("пленный " + std::to_string(u.id), prisonPath, u.frames,
                     false);
        }
    }

    for (const EffectSprite& sp : content.effects.sprites)
        checkPng("эффект " + sp.id, sp.png, sp.frames, true);

    const int smallCorpseFrames =
        int(content.corpses.views.size()) -
        (content.corpses.bigView >= 0 ? 1 : 0);
    checkPng("трупы (мелкие)", content.corpses.png, smallCorpseFrames, true);
    if (content.corpses.bigView >= 0)
        checkPng("трупы (крупный)", content.corpses.bigPng, 1, true);

    return fails == 0 ? 0 : 1;
}

// Проверка PNG-ассетов после миграции со старых форматов.
// Подробное описание — в render_tests.h.
int runPngAssetsTests(const Content& content, const std::string& fontPath) {
    int fails = 0;
    auto check = [&](const std::string& what, bool ok) {
        std::printf("  %-58s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    auto alphaAt = [](SDL_Surface* surface, int x, int y) -> Uint8 {
        const SDL_PixelFormatDetails* details =
            SDL_GetPixelFormatDetails(surface->format);
        if (!details || details->bytes_per_pixel == 0) return 0;
        const Uint8* row = static_cast<const Uint8*>(surface->pixels) +
                           std::size_t(y) * std::size_t(surface->pitch);
        Uint32 pixel = 0;
        std::memcpy(&pixel,
                    row + std::size_t(x) * std::size_t(details->bytes_per_pixel),
                    std::size_t(details->bytes_per_pixel));
        Uint8 r = 0, g = 0, b = 0, a = 0;
        SDL_GetRGBA(pixel, details, nullptr, &r, &g, &b, &a);
        return a;
    };

    // 1. Шрифт: PNG-атлас 16 глифов в ряд, ячейка 40×40 (глиф 32×32 + бордюр 4).
    //    В файле растр инвертирован (чёрные чернила на белом фоне),
    //    загрузчик строит по яркости маску белых чернил на прозрачном.
    check("шрифт: путь задан", !fontPath.empty());
    SDL_Surface* rawFont =
        fontPath.empty() ? nullptr : SDL_LoadPNG(fontPath.c_str());
    SDL_Surface* font =
        rawFont ? SDL_ConvertSurface(rawFont, SDL_PIXELFORMAT_RGBA32) : nullptr;
    if (rawFont) SDL_DestroySurface(rawFont);
    check("шрифт: PNG открыт (" + fontPath + ")", font != nullptr);
    if (font) {
        const int cell = FontAtlas::kCell;
        check("шрифт: ширина 640", font->w == 16 * cell);
        check("шрифт: высота кратна 40", font->h > 0 && font->h % cell == 0);
        check("шрифт: глифов не меньше 164",
              (font->w / cell) * (font->h / cell) >= 164);
        int blackInk = 0;
        int whiteBg = 0;
        int other = 0;
        int alphaNot255 = 0;
        int blockMismatch = 0;
        if (!SDL_MUSTLOCK(font) || SDL_LockSurface(font)) {
            for (int y = 0; y < font->h; ++y) {
                for (int x = 0; x < font->w; ++x) {
                    const Uint8 a = alphaAt(font, x, y);
                    const Rgba c = pixelAt(font, x, y);
                    if (a != 255) {
                        ++alphaNot255;
                    } else if (c.r == 0 && c.g == 0 && c.b == 0) {
                        ++blackInk;
                    } else if (c.r == 255 && c.g == 255 && c.b == 255) {
                        ++whiteBg;
                    } else {
                        ++other;
                    }
                    // Атлас — точное 4× размножение: блоки 4×4 однотонны.
                    const Rgba ref = pixelAt(
                        font, (x / FontAtlas::kAtlasScale) *
                                  FontAtlas::kAtlasScale,
                        (y / FontAtlas::kAtlasScale) *
                            FontAtlas::kAtlasScale);
                    if (c.r != ref.r || c.g != ref.g || c.b != ref.b)
                        ++blockMismatch;
                }
            }
            if (SDL_MUSTLOCK(font)) SDL_UnlockSurface(font);
        } else {
            check("шрифт: поверхность не заблокировать", false);
        }
        check("шрифт: файл — чёрные чернила", blackInk > 0);
        check("шрифт: файл — белый фон", whiteBg > 0);
        check("шрифт: файл без прозрачности", alphaNot255 == 0 && other == 0);
        check("шрифт: атлас 4× без размытия", blockMismatch == 0);

        const bool inverted = invertFontSurface(font);
        check("шрифт: инверсия поверхности", inverted);
        if (inverted) {
            int whiteInk = 0;
            int transparent = 0;
            int opaqueOther = 0;
            if (!SDL_MUSTLOCK(font) || SDL_LockSurface(font)) {
                for (int y = 0; y < font->h; ++y) {
                    for (int x = 0; x < font->w; ++x) {
                        const Uint8 a = alphaAt(font, x, y);
                        const Rgba c = pixelAt(font, x, y);
                        if (a == 0) {
                            ++transparent;
                        } else if (a == 255 && c.r == 255 && c.g == 255 &&
                                   c.b == 255) {
                            ++whiteInk;
                        } else if (a == 255) {
                            ++opaqueOther;
                        }
                    }
                }
                if (SDL_MUSTLOCK(font)) SDL_UnlockSurface(font);
            } else {
                check("шрифт: поверхность не заблокировать", false);
            }
            check("шрифт: после инверсии чернила белые",
                  whiteInk == blackInk && opaqueOther == 0);
            check("шрифт: после инверсии фон прозрачный",
                  transparent == whiteBg);
        }
        SDL_DestroySurface(font);
    }

    // 1б. Текст на дробном letterbox-масштабе. Раньше offX/offY считались
    // по output size без полей письма, и буквы горячих клавиш/номера групп
    // уезжали относительно своих тёмных плашек.
    {
        SDL_Surface* target =
            SDL_CreateSurface(1180, 552, SDL_PIXELFORMAT_RGBA32);
        SDL_Renderer* r =
            target ? SDL_CreateSoftwareRenderer(target) : nullptr;
        bool aligned = false;
        if (r) {
            SDL_SetRenderLogicalPresentation(
                r, 944, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);
            SDL_FRect presentation{};
            const bool haveRect = SDL_GetRenderLogicalPresentationRect(
                r, &presentation);
            FontAtlas atlas;
            if (haveRect && atlas.load(r, fontPath)) {
                SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
                SDL_RenderClear(r);
                atlas.draw(r, 100.0f, 100.0f, 1, "R",
                           SDL_Color{255, 255, 255, 255});
                SDL_Surface* shot = SDL_RenderReadPixels(r, nullptr);
                if (shot) {
                    int minX = 1 << 30;
                    int minY = 1 << 30;
                    for (int y = 0; y < shot->h; ++y) {
                        for (int x = 0; x < shot->w; ++x) {
                            const Rgba c = pixelAt(shot, x, y);
                            if (c.r > 100 && c.g > 100 && c.b > 100) {
                                minX = std::min(minX, x);
                                minY = std::min(minY, y);
                            }
                        }
                    }
                    const float expectX =
                        100.0f * presentation.w / 944.0f;
                    const float expectY =
                        100.0f * presentation.h / 480.0f;
                    aligned = minX < (1 << 30) &&
                              std::fabs(float(minX) - expectX) <= 3.0f &&
                              std::fabs(float(minY) - expectY) <= 3.0f;
                    SDL_DestroySurface(shot);
                }
            }
        }
        check("шрифт: letterbox не смещает текст относительно плашек",
              aligned);
        if (r) SDL_DestroyRenderer(r);
        if (target) SDL_DestroySurface(target);
    }

    // 2. Старые файлы должны быть в архиве, а не в assets/.
    for (const char* old : {"assets/data/wfont.fnt", "assets/data/w1spr.dat",
                            "assets/data/w2spr.dat", "assets/data/w3spr.dat",
                            "assets/data/w4spr.dat"})
        check(std::string("архив: нет ") + old, !fileExistsUtf8(old));

    // 3. PNG-листы всех наборов и координаты тайлов в их границах.
    json::Value root;
    std::string err;
    const bool jsonOk = json::parseFile("assets/data/tile_rects.json", root,
                                        err);
    check("tile_rects.json читается", jsonOk);
    if (jsonOk) {
        const json::Value* sets = root.find("sets");
        check("tile_rects: есть sets", sets && sets->isObject());
        for (const char* setId : {"w1land", "w2land", "w3land", "w4land"}) {
            const std::string tag = setId;
            const json::Value* set = sets ? sets->find(setId) : nullptr;
            check(tag + ": есть в tile_rects", set != nullptr);
            if (!set) continue;
            const json::Value* atlas = set->find("atlas");
            const json::Value* rects = set->find("rects");
            if (!atlas || !rects || !rects->isArray()) {
                check(tag + ": atlas/rects", false);
                continue;
            }
            const std::string img = "assets/" + atlas->asString();
            const std::string key =
                "tileset_w" + std::to_string(int(setId[1] - '0'));
            check(tag + ": манифест " + key,
                  resolveAsset(content.manifest, key) == img);
            SDL_Surface* surf = SDL_LoadPNG(img.c_str());
            check(tag + ": PNG открыт", surf != nullptr);
            if (!surf) continue;
            check(tag + ": ширина 256", surf->w == 16 * 16);
            int valid = 0;
            int bad = 0;
            for (const json::Value& item : rects->items()) {
                if (!item.isArray() || item.items().size() != 4) continue;
                const int x = item.items()[0].asInt();
                const int y = item.items()[1].asInt();
                const int w = item.items()[2].asInt();
                const int h = item.items()[3].asInt();
                if (x < 0 || y < 0 || w <= 0 || h <= 0 ||
                    x + w > surf->w || y + h > surf->h) {
                    ++bad;
                    continue;
                }
                if (w != 16 || h != 16) ++bad;
                ++valid;
            }
            check(tag + ": координаты в границах", bad == 0);
            check(tag + ": есть тайлы", valid > 0);
            if (setId[1] != '3')
                check(tag + ": все 385 координат", valid == 385);
            else
                check(tag + ": 98 координат оригинала", valid == 98);
            SDL_DestroySurface(surf);
        }
    }

    // 4. Высокие существа 24..26: 24 кадра; направления 5..7 — зеркала
    // 3..1, а кадры удара 16..23 — зеркала пяти исходных кадров удара.
    for (int typeId : {24, 25, 26}) {
        const std::string path =
            "assets/sprites/units/" + std::to_string(typeId) + ".png";
        SDL_Surface* surf = SDL_LoadPNG(path.c_str());
        bool ok = surf && surf->w == 24 * 16 && surf->h == 24;
        if (ok) {
            for (int dir = 5; dir < 8; ++dir) {
                const int canonical = 8 - dir;
                for (int step = 0; step < 2; ++step) {
                    const int frame = dir * 2 + step;
                    const int source = canonical * 2 + step;
                    for (int y = 0; y < 24 && ok; ++y)
                        for (int x = 0; x < 16; ++x)
                            if (alphaAt(surf, frame * 16 + x, y) !=
                                alphaAt(surf, source * 16 + (15 - x), y)) {
                                ok = false;
                                break;
                            }
                }
                const int attack = 16 + dir;
                const int attackSource = 16 + canonical;
                for (int y = 0; y < 24 && ok; ++y)
                    for (int x = 0; x < 16; ++x)
                        if (alphaAt(surf, attack * 16 + x, y) !=
                            alphaAt(surf, attackSource * 16 + (15 - x), y)) {
                            ok = false;
                            break;
                        }
            }
        }
        check("юнит " + std::to_string(typeId) +
                  ": 24 кадра, зеркальные направления и удары",
              ok);
        if (surf) SDL_DestroySurface(surf);
    }

    std::printf("итог: %s\n",
                fails == 0 ? "PNG-ассеты в порядке" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
