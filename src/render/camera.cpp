// render/camera — камера мира: реализация.
#include "render/camera.h"

#include <algorithm>
#include <cmath>

namespace {

float effectiveViewW(const Camera& cam, const br::MapData& map) {
    if (cam.viewW > 0.0f) return cam.viewW;
    return float(map.width) * float(br::Tileset::kTileSide) *
           float(cam.zoom);
}

float effectiveViewH(const Camera& cam, const br::MapData& map) {
    if (cam.viewH > 0.0f) return cam.viewH;
    return float(map.height) * float(br::Tileset::kTileSide) *
           float(cam.zoom);
}

float offsetX(const br::MapData& map, const Camera& cam) {
    const float worldW = float(map.width) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float vw = effectiveViewW(cam, map);
    return worldW < vw ? std::round((vw - worldW) * 0.5f) : 0.0f;
}

float offsetY(const br::MapData& map, const Camera& cam) {
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float vh = effectiveViewH(cam, map);
    return worldH < vh ? std::round((vh - worldH) * 0.5f) : 0.0f;
}

}  // namespace

float Camera::worldToScreenX(float worldPx, const br::MapData& map) const {
    return worldPx * float(zoom) - x + offsetX(map, *this);
}

float Camera::worldToScreenY(float worldPy, const br::MapData& map) const {
    return worldPy * float(zoom) - y + offsetY(map, *this);
}

float Camera::screenToWorldX(float screenX, const br::MapData& map) const {
    return (screenX - offsetX(map, *this) + x) / float(zoom);
}

float Camera::screenToWorldY(float screenY, const br::MapData& map) const {
    return (screenY - offsetY(map, *this) + y) / float(zoom);
}

void clampCamera(Camera& cam, const br::MapData& map) {
    const float worldW = float(map.width) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float vw = effectiveViewW(cam, map);
    const float vh = effectiveViewH(cam, map);
    cam.x = worldW <= vw ? 0.0f : SDL_clamp(cam.x, 0.0f, worldW - vw);
    cam.y = worldH <= vh ? 0.0f : SDL_clamp(cam.y, 0.0f, worldH - vh);
    // Целые пиксели камеры: при целом зуме это даёт целые границы
    // тайлов и убирает вертикальные щели/полосы на стыках (zoom 3x).
    cam.x = std::round(cam.x);
    cam.y = std::round(cam.y);
}

void zoomCameraAt(Camera& cam, const br::MapData& map, float screenX,
                  float screenY, int newZoom, int minZoom, int maxZoom) {
    const int zoom = SDL_clamp(newZoom, minZoom, maxZoom);
    if (zoom == cam.zoom) return;
    const float worldX = cam.screenToWorldX(screenX, map);
    const float worldY = cam.screenToWorldY(screenY, map);
    cam.zoom = zoom;

    const float worldW = float(map.width) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) *
                         float(cam.zoom);
    const float vw = effectiveViewW(cam, map);
    const float vh = effectiveViewH(cam, map);
    const float offX = worldW < vw ? (vw - worldW) * 0.5f : 0.0f;
    const float offY = worldH < vh ? (vh - worldH) * 0.5f : 0.0f;
    cam.x = worldX * float(cam.zoom) - screenX + offX;
    cam.y = worldY * float(cam.zoom) - screenY + offY;
    clampCamera(cam, map);
}

void panCameraBy(Camera& cam, const br::MapData& map, float dx, float dy) {
    cam.x -= dx;
    cam.y -= dy;
    clampCamera(cam, map);
}

void screenToCell(float x, float y, const Camera& cam, const br::MapData& map,
                  int& outX, int& outY) {
    outX = int(std::floor(cam.screenToWorldX(x, map) /
                          float(br::Tileset::kTileSide)));
    outY = int(std::floor(cam.screenToWorldY(y, map) /
                          float(br::Tileset::kTileSide)));
}

bool centerCameraOnPlayer(Camera& cam, const br::MapData& map,
                          const br::SimState& sim, int side) {
    for (const br::UnitState& u : sim.units) {
        if (!u.alive || u.owner != side) continue;
        const float vw = effectiveViewW(cam, map);
        const float vh = effectiveViewH(cam, map);
        cam.x = float(u.x) / float(br::kSubPixel) * float(cam.zoom) -
                vw * 0.5f;
        cam.y = float(u.y) / float(br::kSubPixel) * float(cam.zoom) -
                vh * 0.5f;
        clampCamera(cam, map);
        return true;
    }
    return false;
}
