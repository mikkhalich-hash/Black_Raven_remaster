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
SDL_Texture* minimapTexture();
// Освободить текстуру миниатюры (до уничтожения renderer-а).
void clearMinimap();

// Центрировать камеру по нормализованной точке миниатюры (0..1).
void minimapCenterNormalized(float fx, float fy,
                             const br::MapData& map);

}  // namespace ed
