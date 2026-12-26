// editor/ui_shell — видимая верхняя оболочка: режимы, команды, состояние слоёв.
#pragma once

#include <SDL3/SDL.h>

#include <vector>
#include <string>

namespace br {
class FontAtlas;
struct Content;
}

namespace ed {

class FileOps;

enum class TopAction { Undo = 0, Redo, Save, Help, Problems, Count };

enum class ContextAction {
    None = 0, TerrainBrush, TerrainFill, TerrainPick, TerrainSelect,
    SelectAll, Copy, Cut, Paste, UnitSide, UnitLevel, UnitDirection,
    UnitErase, BuildingErase, ZoneSide, ZoneDelete, ZoneName,
    TriggerAdd, TriggerWhen, TriggerThen, TriggerZone, TriggerSide,
    TriggerCount, TriggerTicks, TriggerName, TriggerText, TriggerDelete
};

void drawTopBar(SDL_Renderer* ren, br::FontAtlas& font);
int hitModeTab(float x, float y);
int hitTopAction(float x, float y);
bool topActionEnabled(TopAction action);
bool executeTopAction(TopAction action, FileOps& files,
                      const br::Content& content);
void refreshProblems(const br::Content& content);
void drawRightTabs(SDL_Renderer* ren, br::FontAtlas& font);
void drawRightTabContent(SDL_Renderer* ren, br::FontAtlas& font,
                         const SDL_FRect& area);
int hitRightTab(float x, float y);
int hitContextButton(float x, float y);
int contextActionCount();
ContextAction contextActionAt(int index);
int hitLayerControl(float x, float y, bool* isLock);
void toggleLayerControl(int layer, bool lock);

}  // namespace ed
