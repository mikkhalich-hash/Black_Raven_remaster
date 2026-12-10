// ui/hud_internal — внутренние помощники отрисовки интерфейса.
#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <string>

#include "render/camera.h"
#include "render/font.h"

namespace br {
namespace ui {

// Текущий логический размер вывода рендерера с фоллбэком 1280x720.
inline void getRenderSize(SDL_Renderer* ren, int& outW, int& outH) {
    outW = 1280;
    outH = 720;
    if (ren) SDL_GetCurrentRenderOutputSize(ren, &outW, &outH);
}

// Переводит оконные координаты курсора в логические координаты рендерера.
// Возвращает true, если окно имеет фокус мыши.
inline bool getMouseRenderCoords(SDL_Renderer* ren, float& mx, float& my,
                                 SDL_MouseButtonFlags* outButtons = nullptr) {
    return ::getMouseRenderCoords(ren, mx, my, outButtons);
}

// Освобождает кэшированную текстуру иллюстрации брифинга.
void destroyBriefingTexture();

// Рисует всплывающую подсказку с автопозиционированием в границах экрана.
inline void drawHudTooltip(SDL_Renderer* ren, br::FontAtlas& font,
                           const std::string& tip, const SDL_FRect& anchor,
                           int viewW, int viewH, SDL_Color borderColor,
                           bool preferLeft = true, float maxRight = -1.0f) {
    if (!ren || tip.empty()) return;
    const float padX = 6.0f;
    const float padY = 4.0f;
    const float boxW = float(font.textWidth(tip, 1)) + padX * 2.0f;
    const float boxH = float(br::FontAtlas::textHeight(1)) + padY * 2.0f;
    const float rightLimit =
        (maxRight > 0.0f) ? maxRight : (float(viewW) - 4.0f);

    float bx = preferLeft ? (anchor.x - boxW - 6.0f)
                          : (anchor.x + (anchor.w - boxW) * 0.5f);
    float by = preferLeft ? (anchor.y + (anchor.h - boxH) * 0.5f)
                          : (anchor.y - boxH - 4.0f);
    if (!preferLeft && by < 4.0f) by = anchor.y + anchor.h + 4.0f;

    bx = SDL_clamp(bx, 4.0f, std::max(4.0f, rightLimit - boxW));
    by = SDL_clamp(by, 4.0f, std::max(4.0f, float(viewH) - boxH - 4.0f));

    const SDL_FRect box{bx, by, boxW, boxH};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, borderColor.r, borderColor.g, borderColor.b,
                           255);
    SDL_RenderRect(ren, &box);
    font.draw(ren, bx + padX, by + padY, 1, tip,
              SDL_Color{235, 235, 235, 255});
}

}  // namespace ui
}  // namespace br
