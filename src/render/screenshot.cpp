// render/screenshot — сохранение кадра рендерера в BMP: реализация.
#include "render/screenshot.h"

#include <cstdio>

namespace br {

bool saveScreenshot(SDL_Renderer* ren, const std::string& path) {
    if (!ren || path.empty()) return false;
    SDL_Surface* surf = SDL_RenderReadPixels(ren, nullptr);
    if (!surf) {
        std::printf("не снять кадр: %s\n", SDL_GetError());
        return false;
    }
    const bool ok = SDL_SaveBMP(surf, path.c_str());
    SDL_DestroySurface(surf);
    if (!ok) std::printf("не сохранить кадр: %s\n", SDL_GetError());
    return ok;
}

// PNG-вариант: миниатюры сохранений (пункты «скриншот в списке сейвов»).
bool saveScreenshotPng(SDL_Renderer* ren, const std::string& path) {
    if (!ren || path.empty()) return false;
    SDL_Surface* surf = SDL_RenderReadPixels(ren, nullptr);
    if (!surf) {
        std::printf("не снять кадр: %s\n", SDL_GetError());
        return false;
    }
    const bool ok = SDL_SavePNG(surf, path.c_str());
    SDL_DestroySurface(surf);
    if (!ok) std::printf("не сохранить миниатюру: %s\n", SDL_GetError());
    return ok;
}

}  // namespace br
