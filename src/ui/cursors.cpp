#include "ui/cursors.h"

#include <SDL3/SDL.h>

namespace br {

namespace {

constexpr int kCount = int(CursorKind::Count);
SDL_Cursor* gCursors[kCount]{};
int gActive = -1;

}  // namespace

void initCursors(const AssetManifest* manifest) {
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) return;
    struct Spec {
        const char* file;
        int hotX;
        int hotY;
    };
    static const Spec kSpecs[kCount] = {
        {"sprites/cursors/default.png", 2, 2},
        {"sprites/cursors/select.png", 2, 2},
        {"sprites/cursors/attack.png", 4, 4},
        {"sprites/cursors/move.png", 2, 2},
        {"sprites/cursors/harvest.png", 10, 10},
        {"sprites/cursors/repair.png", 10, 10},
        {"sprites/cursors/spell.png", 2, 2},
        {"sprites/cursors/invalid.png", 16, 16},
    };
    for (int i = 0; i < kCount; ++i) {
        if (gCursors[i]) continue;
        const std::string path =
            manifest ? resolveRelativeAsset(*manifest, kSpecs[i].file)
                     : (std::string("assets/") + kSpecs[i].file);
        SDL_Surface* surf = SDL_LoadPNG(path.c_str());
        if (!surf) continue;
        gCursors[i] =
            SDL_CreateColorCursor(surf, kSpecs[i].hotX, kSpecs[i].hotY);
        SDL_DestroySurface(surf);
    }
    setCursor(CursorKind::Default);
}

void setCursor(CursorKind kind) {
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) return;
    int idx = int(kind);
    if (idx < 0 || idx >= kCount || !gCursors[idx])
        idx = int(CursorKind::Default);
    if (idx == gActive || !gCursors[idx]) return;
    SDL_SetCursor(gCursors[idx]);
    gActive = idx;
}

void shutdownCursors() {
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) != 0) {
        if (SDL_Cursor* sys = SDL_GetDefaultCursor()) SDL_SetCursor(sys);
        for (int i = 0; i < kCount; ++i) {
            if (gCursors[i]) {
                SDL_DestroyCursor(gCursors[i]);
                gCursors[i] = nullptr;
            }
        }
    } else {
        for (int i = 0; i < kCount; ++i) gCursors[i] = nullptr;
    }
    gActive = -1;
}

}  // namespace br
