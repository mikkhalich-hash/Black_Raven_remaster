// editor/ui_theme — единые цвета оболочки редактора.
#pragma once

#include <SDL3/SDL.h>

namespace ed::ui {

inline constexpr SDL_Color kWindowBackdrop{12, 12, 18, 255};
inline constexpr SDL_Color kPanelBackground{32, 34, 44, 255};
inline constexpr SDL_Color kInsetBackground{22, 24, 32, 255};
inline constexpr SDL_Color kButtonBackground{44, 47, 60, 255};
inline constexpr SDL_Color kButtonBorder{90, 96, 120, 255};
inline constexpr SDL_Color kButtonActiveBorder{255, 220, 0, 255};
inline constexpr SDL_Color kTextPrimary{230, 232, 240, 255};
inline constexpr SDL_Color kTextMuted{170, 180, 195, 255};
inline constexpr SDL_Color kTextAccent{150, 210, 255, 255};
inline constexpr SDL_Color kTextHint{150, 200, 170, 255};
inline constexpr SDL_Color kAccentYellow{255, 220, 60, 255};
inline constexpr SDL_Color kDirtyOrange{255, 160, 0, 255};
inline constexpr SDL_Color kErrorRed{255, 150, 120, 255};
inline constexpr SDL_Color kOverlayBackground{12, 16, 26, 255};

inline constexpr float kGap = 8.0f;
inline constexpr float kLine = 14.0f;

}  // namespace ed::ui
