// Проверка тулчейна: MinGW-w64 (g++) + SDL3 на этой машине.
// Открывает окно, рисует сцену в духе игры и сохраняет кадр в BMP,
// чтобы результат можно было посмотреть без интерактивного окна.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

struct Rng {
    Uint32 s = 12345;
    Uint32 next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    float uniform() { return static_cast<float>(next() & 0xFFFFFF) / 16777216.0f; }
};

void draw_scene(SDL_Renderer* r, int w, int h) {
    SDL_SetRenderDrawColor(r, 24, 34, 28, 255);
    SDL_RenderClear(r);

    // Сетка "тайлов" 16x12 — как экран 192x192 двойными пикселями.
    const int cols = 16, rows = 12;
    const float tw = static_cast<float>(w) / cols;
    const float th = static_cast<float>(h - 80) / rows;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const bool dark = ((x * 7 + y * 13) % 5) < 2;
            SDL_SetRenderDrawColor(r, dark ? 40 : 52, dark ? 60 : 78, dark ? 40 : 52, 255);
            SDL_FRect cell{ x * tw, y * th, tw - 1.0f, th - 1.0f };
            SDL_RenderFillRect(r, &cell);
        }
    }

    // "Юниты" двух команд.
    Rng rng;
    for (int i = 0; i < 120; ++i) {
        const bool blue = i < 60;
        const float cx = (blue ? 0.18f + rng.uniform() * 0.22f : 0.60f + rng.uniform() * 0.22f) * w;
        const float cy = (0.15f + rng.uniform() * 0.65f) * (h - 80);
        SDL_SetRenderDrawColor(r, blue ? 88 : 255, blue ? 158 : 104, blue ? 255 : 88, 255);
        SDL_FRect u{ cx - 5.0f, cy - 5.0f, 10.0f, 10.0f };
        SDL_RenderFillRect(r, &u);
    }

    // Полоса HUD и "миникарта" — проверка, что ввод координат и областей жив.
    SDL_SetRenderDrawColor(r, 12, 14, 18, 255);
    SDL_FRect hud{ 0.0f, static_cast<float>(h - 80), static_cast<float>(w), 80.0f };
    SDL_RenderFillRect(r, &hud);
    SDL_SetRenderDrawColor(r, 200, 210, 225, 255);
    SDL_FRect mini{ static_cast<float>(w) - 76.0f, static_cast<float>(h) - 72.0f, 64.0f, 64.0f };
    SDL_RenderRect(r, &mini);

    // Простейший "индикатор кадра" — бегущая линия.
    SDL_SetRenderDrawColor(r, 240, 220, 90, 255);
    SDL_RenderLine(r, 0.0f, 8.0f, static_cast<float>(w) * 0.66f, 8.0f);

    SDL_RenderPresent(r);
}

}  // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const int w = 640, h = 480;
    SDL_Window* window = SDL_CreateWindow("SDL3 smoke test", w, h, 0);
    if (!window) {
        std::fprintf(stderr, "CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        std::fprintf(stderr, "CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    std::printf("video driver: %s\n", SDL_GetCurrentVideoDriver());
    std::printf("renderer: %s\n", SDL_GetRendererName(renderer));

    draw_scene(renderer, w, h);

    SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
    if (!shot) {
        std::fprintf(stderr, "RenderReadPixels failed: %s\n", SDL_GetError());
    } else {
        if (SDL_SaveBMP(shot, "smoke.bmp")) {
            std::printf("saved smoke.bmp (%dx%d, %s)\n", shot->w, shot->h,
                        SDL_GetPixelFormatName(shot->format));
        } else {
            std::fprintf(stderr, "SaveBMP failed: %s\n", SDL_GetError());
        }
        SDL_DestroySurface(shot);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
