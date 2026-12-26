// editor/minimap — кэшированная миниатюра карты и навигация по ней.
#include "editor/minimap.h"

#include <algorithm>
#include <cstdint>

#include "core/map.h"
#include "editor/editor_state.h"
#include "render/atlas.h"
#include "render/camera.h"

namespace ed {

namespace {

struct MinimapCache {
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    std::uint64_t hash = 0;
};

MinimapCache sCache;

std::uint64_t minimapHash(const br::TileAtlas& atlas,
                          const br::MapData& map) {
    std::uint64_t h = 1469598103934665603ULL;
    const auto mix = [&h](std::uint64_t value) {
        h ^= value;
        h *= 1099511628211ULL;
    };
    mix(map.width);
    mix(map.height);
    mix(static_cast<std::uint64_t>(
        reinterpret_cast<std::uintptr_t>(atlas.texture())));
    for (std::uint16_t tile : map.tiles) mix(tile);
    return h;
}

}  // namespace

void clearMinimap() {
    if (sCache.texture) SDL_DestroyTexture(sCache.texture);
    sCache = MinimapCache{};
}

void prepareMinimap(SDL_Renderer* ren, br::TileAtlas& atlas,
                    const br::MapData& map) {
    if (!gEdit.imguiShell || !ren || !atlas.texture() ||
        map.width == 0 || map.height == 0)
        return;
    if (sCache.renderer != ren) {
        // Старый renderer мог быть уже уничтожен; не трогаем его текстуру.
        sCache = MinimapCache{};
        sCache.renderer = ren;
    }
    const std::uint64_t hash = minimapHash(atlas, map);
    if (sCache.texture && sCache.hash == hash) return;

    const int targetW = int(map.width) * 4;
    const int targetH = int(map.height) * 4;
    if (!sCache.texture) {
        if (sCache.texture) SDL_DestroyTexture(sCache.texture);
        sCache.texture = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                           SDL_TEXTUREACCESS_TARGET,
                                           targetW, targetH);
        if (!sCache.texture) return;
        SDL_SetTextureScaleMode(sCache.texture, SDL_SCALEMODE_LINEAR);
    } else {
        float tw = 0.0f;
        float th = 0.0f;
        SDL_GetTextureSize(sCache.texture, &tw, &th);
        if (int(tw) != targetW || int(th) != targetH) {
            SDL_DestroyTexture(sCache.texture);
            sCache.texture = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                               SDL_TEXTUREACCESS_TARGET,
                                               targetW, targetH);
            if (!sCache.texture) return;
            SDL_SetTextureScaleMode(sCache.texture, SDL_SCALEMODE_LINEAR);
        }
    }

    SDL_Texture* oldTarget = SDL_GetRenderTarget(ren);
    SDL_ScaleMode oldMode = SDL_SCALEMODE_NEAREST;
    SDL_GetTextureScaleMode(atlas.texture(), &oldMode);
    SDL_SetRenderTarget(ren, sCache.texture);
    SDL_SetRenderViewport(ren, nullptr);
    SDL_SetRenderClipRect(ren, nullptr);
    SDL_SetRenderDrawColor(ren, 10, 11, 16, 255);
    SDL_RenderClear(ren);
    SDL_SetTextureScaleMode(atlas.texture(), SDL_SCALEMODE_LINEAR);
    for (int y = 0; y < int(map.height); ++y)
        for (int x = 0; x < int(map.width); ++x) {
            const int tile = br::resolveTile(map, x, y);
            const SDL_FRect src = atlas.srcRect(tile);
            const SDL_FRect dst{float(x) * 4.0f, float(y) * 4.0f, 4.0f,
                                4.0f};
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    SDL_SetTextureScaleMode(atlas.texture(), oldMode);
    SDL_SetRenderTarget(ren, oldTarget);
    sCache.hash = hash;
}

SDL_Texture* minimapTexture() { return sCache.texture; }

void minimapCenterNormalized(float fx, float fy,
                             const br::MapData& map) {
    if (!gEdit.imguiShell || map.width == 0 || map.height == 0) return;
    fx = std::clamp(fx, 0.0f, 1.0f);
    fy = std::clamp(fy, 0.0f, 1.0f);
    const float scale = float(gCam.zoom) * float(br::kTileSide);
    gCam.x = fx * float(map.width) * scale - gEdit.viewW * 0.5f;
    gCam.y = fy * float(map.height) * scale - gEdit.viewH * 0.5f;
    clampCamera(gCam, map);
}

}  // namespace ed
