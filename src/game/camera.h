// game/camera — камера мира: положение, зум, перевод координат.
//
// Камера хранит левый верхний угол видимой области в «пикселях мира» и
// целый зум. Мир рисуется тайлами 16x16, поэтому пиксель мира = клетка * 16;
// экранная координата = пиксель мира * зум − камера + центрирование.
//
// Центрирование нужно, когда карта меньше окна: тогда она стоит по центру
// экрана, и в переводы координат добавляется отступ offX/offY. Раньше эти
// отступы считались вручную в шести местах; теперь это делают методы
// worldToScreen* / screenToWorld*.
//
// Зависимости: SDL3, core/map.h, core/tileset.h, core/sim.h.
// Потокобезопасность: не требуется.
#pragma once

#include <SDL3/SDL.h>

#include "core/map.h"
#include "core/sim.h"
#include "core/tileset.h"

// Размер окна игры. Задаётся один раз при запуске из ui.json (см. ui/ui_config)
// и дальше только читается: отрисовка мира, интерфейс и ограничение камеры
// берут значения отсюда.
inline int kWidth = 1280;
inline int kHeight = 720;

// Камера: левый верхний угол видимой области и зум.
struct Camera {
    float x = 0.0f;   // левый край видимой области в пикселях мира
    float y = 0.0f;   // верхний край
    int zoom = 4;     // целый множитель 1..4

    // Экранная X-координата точки мира (worldPx — пиксели мира).
    //
    // Вход: worldPx; map — для центрирования.
    // Выход: экранная координата.
    float worldToScreenX(float worldPx, const br::MapData& map) const;
    float worldToScreenY(float worldPy, const br::MapData& map) const;

    // Мировая X-координата (пиксели мира) точки экрана.
    //
    // Вход: screenX; map.
    // Выход: пиксели мира (могут быть вне карты — проверяет вызывающий).
    float screenToWorldX(float screenX, const br::MapData& map) const;
    float screenToWorldY(float screenY, const br::MapData& map) const;
};

// Ограничивает камеру пределами карты.
//
// Логика: если карта меньше окна — камера ставится в 0; иначе не выходит
// за правую и нижнюю границы.
//
// Вход: cam — правится на месте; map.
void clampCamera(Camera& cam, const br::MapData& map);

// Меняет зум так, чтобы точка под курсором осталась на месте.
//
// Вход: cam; map; screenX/screenY — курсор в окне; newZoom — желаемый зум.
// Побочные эффекты: cam.zoom и cam.x/cam.y, затем clampCamera.
void zoomCameraAt(Camera& cam, const br::MapData& map, float screenX,
                  float screenY, int newZoom);

// Сдвигает камеру на dx/dy пикселей экрана (панорамирование мышью).
void panCameraBy(Camera& cam, const br::MapData& map, float dx, float dy);

// Переводит точку экрана в клетку карты.
//
// Логика повторяет отрисовку: мир масштабируется (зум × 16), вычитается
// камера и прибавляется центрирование. Без этого клики уходили мимо.
//
// Вход: x, y — точка в окне; cam; map.
// Выход: клетка карты (может быть вне границ — проверяет вызывающий).
void screenToCell(float x, float y, const Camera& cam, const br::MapData& map,
                  int& outX, int& outY);

// Центрирует камеру на первом живом юните стороны.
//
// Вход: cam — меняется; map; sim; side — чья сторона.
// Выход: true, если юнит найден и камера сдвинута.
bool centerCameraOnPlayer(Camera& cam, const br::MapData& map,
                          const br::SimState& sim, int side);
