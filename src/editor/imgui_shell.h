// editor/imgui_shell — компактная ImGui-оболочка редактора: меню, тулбар,
// левая панель инструментов, правый док и строка состояния.
#pragma once

#include <SDL3/SDL.h>

namespace br {
class TileAtlas;
struct Content;
struct UnitAtlas;
struct UnitCatalog;
}  // namespace br

namespace ed {

class FileOps;

struct ImGuiShellDeps {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    br::Content* content = nullptr;
    br::TileAtlas* atlas = nullptr;
    br::UnitAtlas* unitAtlas = nullptr;
    br::UnitCatalog* catalog = nullptr;
    FileOps* files = nullptr;
};

bool initImguiShell(SDL_Window* window, SDL_Renderer* renderer);
void shutdownImguiShell();
bool imguiShellProcessEvent(const SDL_Event* ev);
bool imguiShellWantsMouse();
bool imguiShellWantsTextInput();
void beginImguiShellFrame();
void drawImguiShell(const ImGuiShellDeps& deps);
void renderImguiShell(SDL_Renderer* ren);

}  // namespace ed
