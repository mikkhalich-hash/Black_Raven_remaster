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

SDL_FRect minimapRectLocal(const br::MapData& map) {
    const float maxSide =
        std::min(168.0f, std::min(gEdit.viewW, gEdit.viewH) * 0.30f);
    const float aspect = map.height > 0
        ? float(map.width) / float(map.height) : 1.0f;
    const float w = aspect >= 1.0f ? maxSide : maxSide * aspect;
    const float h = aspect >= 1.0f ? maxSide / aspect : maxSide;
    return SDL_FRect{gEdit.viewW - w - 12.0f,
                     gEdit.viewH - h - 12.0f, w, h};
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

void drawMinimap(SDL_Renderer* ren, const br::MapData& map,
                 const Camera& cam) {
    if (!gEdit.imguiShell || !sCache.texture || sCache.renderer != ren)
        return;
    const SDL_FRect r = minimapRectLocal(map);
    const SDL_FRect outer{r.x - 4.0f, r.y - 4.0f, r.w + 8.0f,
                          r.h + 8.0f};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 15, 17, 24, 232);
    SDL_RenderFillRect(ren, &outer);
    SDL_RenderTexture(ren, sCache.texture, nullptr, &r);
    SDL_SetRenderDrawColor(ren, 220, 185, 75, 255);
    SDL_RenderRect(ren, &outer);

    const float scale = float(cam.zoom) * float(br::kTileSide);
    if (scale > 0.0f && map.width > 0 && map.height > 0) {
        const float vx0 = std::clamp(cam.x / scale / float(map.width),
                                     0.0f, 1.0f);
        const float vy0 = std::clamp(cam.y / scale / float(map.height),
                                     0.0f, 1.0f);
        const float vx1 = std::clamp(
            (cam.x + gEdit.viewW) / scale / float(map.width), 0.0f, 1.0f);
        const float vy1 = std::clamp(
            (cam.y + gEdit.viewH) / scale / float(map.height), 0.0f, 1.0f);
        const SDL_FRect viewRect{
            r.x + vx0 * r.w, r.y + vy0 * r.h,
            std::max(4.0f, (vx1 - vx0) * r.w),
            std::max(4.0f, (vy1 - vy0) * r.h)};
        SDL_SetRenderDrawColor(ren, 255, 225, 70, 255);
        SDL_RenderRect(ren, &viewRect);
        const SDL_FRect inner{viewRect.x + 1.0f, viewRect.y + 1.0f,
                              std::max(0.0f, viewRect.w - 2.0f),
                              std::max(0.0f, viewRect.h - 2.0f)};
        SDL_RenderRect(ren, &inner);
    }
}

bool minimapHit(float x, float y, const br::MapData& map) {
    if (!gEdit.imguiShell) return false;
    const SDL_FRect r = minimapRectLocal(map);
    return x >= gEdit.viewX + r.x - 4.0f &&
           x < gEdit.viewX + r.x + r.w + 4.0f &&
           y >= gEdit.viewY + r.y - 4.0f &&
           y < gEdit.viewY + r.y + r.h + 4.0f;
}

void minimapCenterAt(float x, float y, const br::MapData& map) {
    if (!gEdit.imguiShell || map.width == 0 || map.height == 0) return;
    const SDL_FRect r = minimapRectLocal(map);
    const float fx = std::clamp((x - gEdit.viewX - r.x) / r.w, 0.0f, 1.0f);
    const float fy = std::clamp((y - gEdit.viewY - r.y) / r.h, 0.0f, 1.0f);
    const float scale = float(gCam.zoom) * float(br::kTileSide);
    gCam.x = fx * float(map.width) * scale - gEdit.viewW * 0.5f;
    gCam.y = fy * float(map.height) * scale - gEdit.viewH * 0.5f;
    clampCamera(gCam, map);
}

}  // namespace ed
