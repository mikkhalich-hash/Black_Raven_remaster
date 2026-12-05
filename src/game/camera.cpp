// game/camera — камера мира: реализация.
//
// Подробное описание — в game/camera.h.
//
// Зависимости: SDL3, core/map.h, core/tileset.h, core/sim.h.
#include "game/camera.h"

#include <algorithm>

#include "ui/hud.h"
#include "ui/ui_config.h"

namespace {

// Размер видимой игровой области экрана (без правой панели WBAR и нижней полосы HUD),
// чтобы при прокрутке до края карты крайние тайлы не уходили под интерфейс.
float viewportWidth() {
    return std::max(64.0f, float(kWidth) - panelFrame().w);
}

float viewportHeight() {
    return std::max(64.0f, float(kHeight - gUi.bottom.height));
}

// Горизонтальный отступ центрирования: если карта уже окна, картинку
// сдвигают, чтобы она стояла по центру.
//
// Вход: map; cam.
// Выход: отступ в пикселях экрана (0, если карта шире окна).
float offsetX(const br::MapData& map, const Camera& cam) {
    const float worldW = float(map.width) * float(br::Tileset::kTileSide) * cam.zoom;
    const float vw = viewportWidth();
    return worldW < vw ? (vw - worldW) / 2.0f : 0.0f;
}

float offsetY(const br::MapData& map, const Camera& cam) {
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) * cam.zoom;
    const float vh = viewportHeight();
    return worldH < vh ? (vh - worldH) / 2.0f : 0.0f;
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
    const float worldW = float(map.width) * float(br::Tileset::kTileSide) * cam.zoom;
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) * cam.zoom;
    const float vw = viewportWidth();
    const float vh = viewportHeight();
    cam.x = worldW <= vw ? 0.0f : SDL_clamp(cam.x, 0.0f, worldW - vw);
    cam.y = worldH <= vh ? 0.0f : SDL_clamp(cam.y, 0.0f, worldH - vh);
}

void zoomCameraAt(Camera& cam, const br::MapData& map, float screenX,
                  float screenY, int newZoom) {
    const int zoom = SDL_clamp(newZoom, 1, 4);
    if (zoom == cam.zoom) return;
    // Мировая точка под курсором до смены зума.
    const float worldX = cam.screenToWorldX(screenX, map);
    const float worldY = cam.screenToWorldY(screenY, map);
    cam.zoom = zoom;
    // Возвращаем её под курсор с учётом нового масштаба и центрирования.
    const float worldW = float(map.width) * float(br::Tileset::kTileSide) * cam.zoom;
    const float worldH = float(map.height) * float(br::Tileset::kTileSide) * cam.zoom;
    const float vw = viewportWidth();
    const float vh = viewportHeight();
    const float offX = worldW < vw ? (vw - worldW) / 2.0f : 0.0f;
    const float offY = worldH < vh ? (vh - worldH) / 2.0f : 0.0f;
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
    outX = int(cam.screenToWorldX(x, map) / float(br::Tileset::kTileSide));
    outY = int(cam.screenToWorldY(y, map) / float(br::Tileset::kTileSide));
}

bool centerCameraOnPlayer(Camera& cam, const br::MapData& map,
                          const br::SimState& sim, int side) {
    for (const br::UnitState& u : sim.units) {
        if (!u.alive || u.owner != side) continue;
        cam.x = float(u.x) / float(br::kSubPixel) * float(cam.zoom) -
                viewportWidth() * 0.5f;
        cam.y = float(u.y) / float(br::kSubPixel) * float(cam.zoom) -
                viewportHeight() * 0.5f;
        clampCamera(cam, map);
        return true;
    }
    return false;
}
