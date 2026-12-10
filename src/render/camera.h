// render/camera — камера мира: положение, зум, перевод координат.
//
// Камера хранит левый верхний угол видимой области в «пикселях мира»,
// целый зум и размеры видимой области карты (viewW, viewH).
// Мир рисуется тайлами 16x16, поэтому пиксель мира = клетка * 16;
// экранная координата = пиксель мира * зум − камера + центрирование.
//
// Зависимости: SDL3, core/map.h, core/tileset.h, core/sim.h.
// Потокобезопасность: не требуется.
#pragma once

#include <SDL3/SDL.h>

#include "core/map.h"
#include "core/sim.h"
#include "core/tileset.h"

struct Camera {
    float x = 0.0f;       // левый край видимой области в пикселях мира
    float y = 0.0f;       // верхний край
    int zoom = 4;         // целый множитель
    float viewW = 0.0f;   // ширина видимой области карты (0 — вся ширина)
    float viewH = 0.0f;   // высота видимой области карты (0 — вся высота)

    // Экранная координата точки мира (worldPx/worldPy — пиксели мира).
    float worldToScreenX(float worldPx, const br::MapData& map) const;
    float worldToScreenY(float worldPy, const br::MapData& map) const;

    // Мировая координата (пиксели мира) точки экрана.
    float screenToWorldX(float screenX, const br::MapData& map) const;
    float screenToWorldY(float screenY, const br::MapData& map) const;
};

// Ограничивает камеру пределами карты с учётом viewW/viewH.
void clampCamera(Camera& cam, const br::MapData& map);

// Меняет зум в диапазоне [minZoom, maxZoom], сохраняя точку под курсором.
void zoomCameraAt(Camera& cam, const br::MapData& map, float screenX,
                  float screenY, int newZoom, int minZoom = 1, int maxZoom = 4);

// Сдвигает камеру на dx/dy пикселей экрана (панорамирование мышью).
void panCameraBy(Camera& cam, const br::MapData& map, float dx, float dy);

// Переводит точку экрана в клетку карты.
void screenToCell(float x, float y, const Camera& cam, const br::MapData& map,
                  int& outX, int& outY);

// Центрирует камеру на первом живом юните стороны.
bool centerCameraOnPlayer(Camera& cam, const br::MapData& map,
                          const br::SimState& sim, int side);

// Переводит текущие оконные координаты курсора в логические координаты
// рендерера. Возвращает true, если окно имеет фокус мыши.
inline bool getMouseRenderCoords(SDL_Renderer* ren, float& mx, float& my,
                                 SDL_MouseButtonFlags* outButtons = nullptr) {
    float rawMx = 0.0f;
    float rawMy = 0.0f;
    const SDL_MouseButtonFlags mb = SDL_GetMouseState(&rawMx, &rawMy);
    if (outButtons) *outButtons = mb;
    if (!ren ||
        !SDL_RenderCoordinatesFromWindow(ren, rawMx, rawMy, &mx, &my)) {
        mx = rawMx;
        my = rawMy;
    }
    return SDL_GetMouseFocus() != nullptr;
}
