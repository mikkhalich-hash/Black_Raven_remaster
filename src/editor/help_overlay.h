// editor/help_overlay — подсказка по горячим клавишам по F1.
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace br {
class FontAtlas;
}

namespace ed {

// Рисует полупрозрачную справку поверх редактора. Не меняет состояние.
void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font);

// Диалог изменения размера карты: Enter применить, стрелки изменить,
// Esc отменить.
void drawResizeOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                       int oldWidth, int oldHeight, int newWidth,
                       int newHeight, const std::string& message);

}  // namespace ed
