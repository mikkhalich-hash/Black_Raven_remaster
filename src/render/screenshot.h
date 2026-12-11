// render/screenshot — сохранение текущего кадра рендерера в BMP.
//
// Общий помощник для игры (brgame) и редактора карт (breditor).
//
// Зависимости: SDL3.
// Потокобезопасность: не требуется (поток отрисовки).
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace br {

// Снимает текущий кадр рендерера и сохраняет в BMP по пути path.
// Выход: true при успехе; false при ошибке (сообщение печатается в stdout).
bool saveScreenshot(SDL_Renderer* ren, const std::string& path);

// То же, но в PNG — для миниатюр в списке сохранений.
bool saveScreenshotPng(SDL_Renderer* ren, const std::string& path);

}  // namespace br
