#include "editor/editor_state.h"

Camera gCam;
ed::EditorState gEdit;
int gCursorX = -1;
int gCursorY = -1;
br::FontAtlas gFont;
br::json::Value gMission;
br::json::Value gMusic;
br::json::Value gTileset;
bool gMetaOk = false;
std::vector<ed::BuildingBrush> gBuildings;
std::vector<int> gValidTiles;
ed::TileClipboard gClipboard;
int gZoomIdx = 2;
bool gOverPalette = false;
std::string gPendingTileset;
