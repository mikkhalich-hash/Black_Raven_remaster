#include "ui/cursors.h"

#include <SDL3/SDL.h>

namespace br {

namespace {

constexpr int kCount = int(CursorKind::Count);
SDL_Cursor* gCursors[kCount]{};
int gActive = -1;

}  // namespace

void initCursors() {
    struct Spec {
        const char* file;
        int hotX;
        int hotY;
    };
    static const Spec kSpecs[kCount] = {
        {"assets/sprites/cursors/default.png", 2, 2},
        {"assets/sprites/cursors/select.png", 2, 2},
        {"assets/sprites/cursors/attack.png", 4, 4},
        {"assets/sprites/cursors/move.png", 2, 2},
        {"assets/sprites/cursors/harvest.png", 10, 10},
        {"assets/sprites/cursors/repair.png", 10, 10},
        {"assets/sprites/cursors/spell.png", 2, 2},
        {"assets/sprites/cursors/invalid.png", 16, 16},
    };
    for (int i = 0; i < kCount; ++i) {
        if (gCursors[i]) continue;
        SDL_Surface* surf = SDL_LoadPNG(kSpecs[i].file);
        if (!surf) continue;
        gCursors[i] =
            SDL_CreateColorCursor(surf, kSpecs[i].hotX, kSpecs[i].hotY);
        SDL_DestroySurface(surf);
    }
    setCursor(CursorKind::Default);
}

void setCursor(CursorKind kind) {
    int idx = int(kind);
    if (idx < 0 || idx >= kCount || !gCursors[idx])
        idx = int(CursorKind::Default);
    if (idx == gActive || !gCursors[idx]) return;
    SDL_SetCursor(gCursors[idx]);
    gActive = idx;
}

void shutdownCursors() {
    if (SDL_Cursor* sys = SDL_GetDefaultCursor()) SDL_SetCursor(sys);
    for (int i = 0; i < kCount; ++i) {
        if (gCursors[i]) {
            SDL_DestroyCursor(gCursors[i]);
            gCursors[i] = nullptr;
        }
    }
    gActive = -1;
}

}  // namespace br
