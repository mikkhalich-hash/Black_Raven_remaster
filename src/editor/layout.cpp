#include "editor/layout.h"

namespace ed {

SDL_FRect panelRect() {
    return SDL_FRect{float(kCanvasWidth - kPanelWidth), 0.0f,
                     float(kPanelWidth), float(kCanvasHeight)};
}

SDL_FRect paletteRect() {
    return SDL_FRect{float(kCanvasWidth - kPanelWidth + 10), 150.0f,
                     float(kPaletteCols * kPaletteCell),
                     float(kPaletteRows * kPaletteCell)};
}

void propertyRects(SDL_FRect out[4]) {
    const float x = float(kCanvasWidth - kPanelWidth + 10);
    const float w = float(kPanelWidth - 20);
    for (int i = 0; i < 4; ++i)
        out[i] = SDL_FRect{x, 404.0f + i * 26.0f, w, 22.0f};
}

void fileButtonRects(SDL_FRect out[3]) {
    const float x = float(kCanvasWidth - kPanelWidth + 10);
    const float w = float(kPanelWidth - 20);
    for (int i = 0; i < 3; ++i)
        out[i] = SDL_FRect{x, 574.0f + i * 28.0f, w, 24.0f};
}

SDL_FRect confirmDialogRect() {
    const float w = 520.0f;
    const float h = 170.0f;
    return SDL_FRect{(float(kCanvasWidth - kPanelWidth) - w) / 2.0f,
                     (float(kCanvasHeight) - h) / 2.0f, w, h};
}

void confirmButtonRects(SDL_FRect out[3]) {
    const SDL_FRect box = confirmDialogRect();
    const float w = 150.0f;
    const float gap = 15.0f;
    float x = box.x + (box.w - (w * 3.0f + gap * 2.0f)) / 2.0f;
    for (int i = 0; i < 3; ++i)
        out[i] = SDL_FRect{x + float(i) * (w + gap), box.y + box.h - 50.0f,
                           w, 32.0f};
}

}  // namespace ed
