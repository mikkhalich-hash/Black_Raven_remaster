// editor/editor_state — общее состояние UI редактора для main/view.
//
// Документ и история уже отделены (EditorDocument); здесь остаётся
// инструментальное состояние конкретного запуска. Оно вынесено из main,
// чтобы отрисовка могла быть отдельным модулем без копирования логики.
#pragma once

#include <string>
#include <vector>

#include "core/json.h"
#include "editor/document.h"
#include "editor/ui_model.h"
#include "render/camera.h"
#include "render/font.h"

namespace br {
class TileAtlas;
class UnitAtlas;
struct BuildingFrames;
struct Content;
struct UnitCatalog;
}  // namespace br

namespace ed {

struct BuildingBrush {
    int center = 0;
    int size = 3;
    int owner = 0;
    std::string name;
};

struct TileClipboard {
    int w = 0;
    int h = 0;
    std::vector<std::uint16_t> tiles;
};

struct TilesetInfo {
    const char* id;
    const char* name;
};

inline constexpr TilesetInfo kTilesets[] = {
    {"w1land", "Лес"},
    {"w2land", "Равнины"},
    {"w3land", "Подземелье"},
    {"w4land", "Зима"},
};
inline constexpr int kTilesetCount =
    int(sizeof(kTilesets) / sizeof(kTilesets[0]));

struct EditorState {
    int brush = 1;
    int paletteFirst = 0;
    EditorMode mode = ModeTerrain;
    RightTab rightTab = RightTab::Inspector;
    bool imguiShell = true;
    float viewX = 0.0f;
    float viewY = 0.0f;
    float viewW = 1020.0f;
    float viewH = 720.0f;
    TerrainTool terrainTool = TerrainTool::Brush;
    int lastCellX = -1;
    int lastCellY = -1;
    int hoverTopAction = -1;
    int hoverModeTab = -1;
    int hoverRightTab = -1;
    int unitType = 0;
    int buildType = 0;
    int unitSide = 0;
    int selectedZone = -1;
    int selectedTrigger = -1;
    int selectedUnit = -1;
    int selectedBuildingX = -1;
    int selectedBuildingY = -1;
    bool zoneDrag = false;
    int zoneDragX = -1;
    int zoneDragY = -1;
    bool selecting = false;
    bool helpOpen = false;
    bool problemsOpen = false;
    std::vector<std::string> problems;
    bool textOpen = false;
    int textTarget = 0; // 0 — имя зоны, 1 — имя триггера, 2 — текст
    std::string textTitle;
    std::string textBuffer;
    std::string textError;
    bool resizeOpen = false;
    int resizeW = 0;
    int resizeH = 0;
    std::string resizeMessage;
    bool showUnits = true;
    bool showBuildings = true;
    bool showZones = true;
    bool scenarioOpen = false;
    bool lockTerrain = false;
    bool lockUnits = false;
    bool lockBuildings = false;
    int selectStartX = -1;
    int selectStartY = -1;
    bool hasSelection = false;
    int selX0 = 0;
    int selY0 = 0;
    int selX1 = 0;
    int selY1 = 0;
    EditorDocument doc;
};

}  // namespace ed

extern Camera gCam;
extern ed::EditorState gEdit;
extern int gCursorX;
extern int gCursorY;
extern br::FontAtlas gFont;
extern br::json::Value gMission;
extern br::json::Value gMusic;
extern br::json::Value gTileset;
extern bool gMetaOk;
extern std::vector<ed::BuildingBrush> gBuildings;
extern std::vector<int> gValidTiles;
extern ed::TileClipboard gClipboard;
extern int gZoomIdx;
extern bool gOverPalette;
extern std::string gPendingTileset;
