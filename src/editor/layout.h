// editor/layout — единая геометрия интерфейса в виртуальном холсте 1280x720.
#pragma once

#include <SDL3/SDL.h>

namespace ed {

inline constexpr int kCanvasWidth = 1280;
inline constexpr int kCanvasHeight = 720;
inline constexpr int kPanelWidth = 260;
inline constexpr int kPaletteCols = 8;
inline constexpr int kPaletteRows = 8;
inline constexpr int kPaletteCell = 30;
inline constexpr int kTopBarHeight = 74;
inline constexpr int kContextButtonCount = 10;
inline constexpr int kModeTabCount = 5;
inline constexpr int kTopActionCount = 5;
inline constexpr int kRightTabCount = 4;

SDL_FRect panelRect();
SDL_FRect paletteRect();
void propertyRects(SDL_FRect out[4]);
void fileButtonRects(SDL_FRect out[3]);
SDL_FRect confirmDialogRect();
void confirmButtonRects(SDL_FRect out[3]);
SDL_FRect topBarRect();
void modeTabRects(SDL_FRect out[kModeTabCount]);
void topActionRects(SDL_FRect out[kTopActionCount]);
void rightTabRects(SDL_FRect out[kRightTabCount]);
void contextButtonRects(SDL_FRect out[kContextButtonCount]);

}  // namespace ed
