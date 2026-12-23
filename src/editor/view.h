// editor/view — отрисовка кадра редактора.
#pragma once

#include <SDL3/SDL.h>

namespace br {
class TileAtlas;
class UnitAtlas;
class UnitCatalog;
struct BuildingFrames;
struct MapData;
}
class Camera;
namespace ed {
class FileOps;

void drawEditorScene(SDL_Renderer* ren, br::TileAtlas& atlas,
                     const br::BuildingFrames& frames, br::UnitAtlas& units,
                     const br::UnitCatalog& catalog, const br::MapData& map,
                     const Camera& cam, int waterPhase, int ticks,
                     const FileOps& files);

}  // namespace ed
