// game/sdl_runtime — RAII-обёртка над SDL: окно, рендерер, текстуры HUD.
//
// Цель: гарантировать порядок освобождения при любом выходе из main().
// Раньше SDL_Quit() вызывался вручную перед закрывающей скобкой main(),
// а локальные атласы (FontAtlas и др.) уничтожались после него и звали
// SDL_DestroyTexture по уже освобождённому рендерером указателю.
//
// SdlRuntime объявляется раньше всех атласов и музыки, поэтому C++ уничтожит
// их в обратном порядке: сначала атласы и музыка (SDL_DestroyTexture /
// SDL_DestroyAudioStream), затем destroyHudTextures, рендерер, окно и только
// в самом конце SDL_Quit.
//
// Зависимости: SDL3, ui/hud.h (текстуры панели), <cstdio>.
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <cstdio>

#include "render/scene.h"
#include "ui/hud.h"

struct SdlRuntime {
    SdlRuntime() = default;

    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    HudState hud;
    bool ok = false;

    // Инициализирует SDL, создаёт окно, рендерер и грузит текстуры панели.
    //
    // Вход: title; w, h — размеры окна.
    // Выход: true при успехе; false — с сообщением в stderr, объект частично
    //   создан (деструктор всё равно корректно освободит).
    bool init(const char* title, int w, int h) {
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            std::printf("SDL: %s\n", SDL_GetError());
            return false;
        }
        win = SDL_CreateWindow(title, w, h, 0);
        if (!win) {
            std::printf("окно: %s\n", SDL_GetError());
            return false;
        }
        // Поднять окно, чтобы оно получило фокус клавиатуры (иначе
        // главное меню не видит нажатий).
        SDL_RaiseWindow(win);
        ren = SDL_CreateRenderer(win, nullptr);
        if (!ren) {
            std::printf("рендерер: %s\n", SDL_GetError());
            return false;
        }
        // Новый рендерер — новое поколение: кэши текстур UI (миникарта,
        // брифинг) увидят расхождение и пересоздадут свои текстуры.
        br::noteRendererCreated();
        loadHudTextures(ren, hud);
        ok = true;
        return true;
    }

    // Освобождает в порядке, обратном созданию.
    ~SdlRuntime() {
        destroyHudTextures(hud);
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
    }

    SdlRuntime(const SdlRuntime&) = delete;
    SdlRuntime& operator=(const SdlRuntime&) = delete;
};
