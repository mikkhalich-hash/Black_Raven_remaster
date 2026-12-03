// game/render_tests — проверка кадров воды.
#include "game/render_tests.h"

#include <cstddef>
#include <cstdio>
#include <string>

#include <SDL3/SDL.h>

#include "core/json.h"
#include "core/tile_rects.h"

namespace br {

namespace {

struct Rgba {
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
};

Rgba pixelAt(SDL_Surface* surface, int x, int y) {
    const Uint8* row = static_cast<const Uint8*>(surface->pixels) +
                       std::size_t(y) * std::size_t(surface->pitch);
    const Uint32* pixels = reinterpret_cast<const Uint32*>(row);
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    Uint8 a = 0;
    const SDL_PixelFormatDetails* details =
        SDL_GetPixelFormatDetails(surface->format);
    SDL_GetRGBA(pixels[x], details, nullptr, &r, &g, &b, &a);
    return Rgba{r, g, b};
}

}  // namespace

int runWaterTests() {
    int fails = 0;
    auto check = [&](const std::string& what, bool ok) {
        std::printf("  %-56s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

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
        SDL_DestroySurface(surface);
    }

    std::printf("итог: %s\n", fails == 0 ? "вода в порядке" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
