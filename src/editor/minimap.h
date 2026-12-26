// editor/minimap — кэшированная миниатюра карты и навигация по ней.
#pragma once

#include <SDL3/SDL.h>

namespace br {
class TileAtlas;
struct MapData;
}  // namespace br

struct Camera;

namespace ed {

// Перерисовать миниатюру в промежуточную текстуру, если карта/атлас изменились.
void prepareMinimap(SDL_Renderer* ren, br::TileAtlas& atlas,
                    const br::MapData& map);
// Нарисовать миниатюру в локальных координатах viewport карты.
void drawMinimap(SDL_Renderer* ren, const br::MapData& map,
                 const Camera& cam);
// Освободить текстуру миниатюры (до уничтожения renderer-а).
void clearMinimap();

// Попадание в миниатюру и центрирование камеры по точке экрана.
bool minimapHit(float x, float y, const br::MapData& map);
void minimapCenterAt(float x, float y, const br::MapData& map);

}  // namespace ed
