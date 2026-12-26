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

SDL_FRect topBarRect() {
    return SDL_FRect{0.0f, 0.0f, float(kCanvasWidth - kPanelWidth),
                     float(kTopBarHeight)};
}

void modeTabRects(SDL_FRect out[kModeTabCount]) {
    for (int i = 0; i < kModeTabCount; ++i)
        out[i] = SDL_FRect{8.0f + float(i) * 94.0f, 6.0f, 90.0f, 26.0f};
}

void topActionRects(SDL_FRect out[kTopActionCount]) {
    for (int i = 0; i < kTopActionCount; ++i)
        out[i] = SDL_FRect{486.0f + float(i) * 84.0f, 6.0f, 80.0f, 26.0f};
}

void rightTabRects(SDL_FRect out[kRightTabCount]) {
    const float x0 = float(kCanvasWidth - kPanelWidth + 6);
    for (int i = 0; i < kRightTabCount; ++i)
        out[i] = SDL_FRect{x0 + float(i) * 62.0f, 5.0f, 60.0f, 22.0f};
}

void contextButtonRects(SDL_FRect out[kContextButtonCount]) {
    for (int i = 0; i < kContextButtonCount; ++i)
        out[i] = SDL_FRect{8.0f + float(i) * 100.0f, 50.0f, 96.0f, 20.0f};
}

}  // namespace ed
