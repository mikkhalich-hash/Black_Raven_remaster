// editor/input — обработка событий SDL редактора.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

namespace br {
struct Content;
struct Rules;
struct UnitCatalog;
struct MapData;
class TileAtlas;
class UnitAtlas;
}
namespace ed {
class FileOps;

struct EditorRuntime {
    SDL_Renderer* ren = nullptr;
    SDL_Window* window = nullptr;
    br::Content* content = nullptr;
    br::Rules* rules = nullptr;
    br::UnitCatalog* catalog = nullptr;
    br::TileAtlas* atlas = nullptr;
    br::UnitAtlas* unitAtlas = nullptr;
    FileOps* files = nullptr;
    bool* painting = nullptr;
};

void pollEditorEvents(EditorRuntime& rt);

}  // namespace ed
