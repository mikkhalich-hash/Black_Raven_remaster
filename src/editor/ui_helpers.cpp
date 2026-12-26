#include "editor/ui_helpers.h"

#include <algorithm>

#include "core/assets.h"
#include "editor/editor_state.h"
#include "editor/document.h"
#include "editor/layout.h"
#include "editor/operations.h"
#include "render/camera.h"

namespace ed {

int zoomValue(int index) {
    if (index < 0) index = 0;
    if (index >= kZoomCount) index = kZoomCount - 1;
    return kZoomSteps[index];
}

int zoomUp(int index) { return index + 1 < kZoomCount ? index + 1 : index; }
int zoomDown(int index) { return index > 0 ? index - 1 : index; }

int zoomToFit(const br::MapData& map) {
    const int area = gEdit.imguiShell ? int(gEdit.viewW)
                                      : kCanvasWidth - kPanelWidth;
    const int viewH = gEdit.imguiShell ? int(gEdit.viewH) : kCanvasHeight;
    int best = 0;
    for (int i = 0; i < kZoomCount; ++i) {
        const int z = kZoomSteps[i];
        if (map.width * 16 * z <= area && map.height * 16 * z <= viewH)
            best = i;
    }
    return best;
}

void normalizeToolForMode() {
    switch (gEdit.mode) {
        case ModeTerrain:
            if (gEdit.terrainTool == TerrainTool::Place ||
                gEdit.terrainTool == TerrainTool::Select)
                gEdit.terrainTool = TerrainTool::Brush;
            break;
        case ModeUnits:
        case ModeBuildings:
            if (gEdit.terrainTool != TerrainTool::Select)
                gEdit.terrainTool = TerrainTool::Place;
            break;
        default:
            break;
    }
}

int buildingCount() { return int(gBuildings.size()); }

void paletteRect(SDL_FRect& out) { out = ed::paletteRect(); }

void mouseToCell(float mx, float my, const br::MapData& map) {
    int cx = -1;
    int cy = -1;
    screenToCell(gEdit.imguiShell ? mx - gEdit.viewX : mx,
                 gEdit.imguiShell ? my - gEdit.viewY : my,
                 gCam, map, cx, cy);
    gCursorX = (cx >= 0 && cx < map.width) ? cx : -1;
    gCursorY = (cy >= 0 && cy < map.height) ? cy : -1;
    if (gCursorX >= 0 && gCursorY >= 0) {
        gEdit.lastCellX = gCursorX;
        gEdit.lastCellY = gCursorY;
    }
}

bool pickCell(const br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int tile = int(map.tile(std::uint16_t(x), std::uint16_t(y)));
    if (!isTerrainPaintableTile(tile)) {
        gEdit.doc.status = "служебный тайл: пипетка недоступна";
        return false;
    }
    gEdit.brush = tile;
    return true;
}

void applySection(br::MapData& map, std::uint8_t id,
                  const br::json::Value& value) {
    gEdit.doc.change();
    br::setMapSection(map, id, br::json::dump(value));
}

void setField(br::json::Value& obj, const char* key, const std::string& text) {
    if (!obj.isObject()) return;
    for (auto& kv : obj.obj) {
        if (kv.first == key) {
            kv.second.type = br::json::Value::Type::String;
            kv.second.str = text;
            return;
        }
    }
    br::json::Value v;
    v.type = br::json::Value::Type::String;
    v.str = text;
    obj.obj.emplace_back(key, std::move(v));
}

void setNumber(br::json::Value& obj, const char* key, double num) {
    if (!obj.isObject()) return;
    for (auto& kv : obj.obj) {
        if (kv.first == key) {
            kv.second.type = br::json::Value::Type::Number;
            kv.second.num = num;
            return;
        }
    }
    br::json::Value v;
    v.type = br::json::Value::Type::Number;
    v.num = num;
    obj.obj.emplace_back(key, std::move(v));
}

double getNumber(const br::json::Value& obj, const char* key, double fallback) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}

std::string getString(const br::json::Value& obj, const char* key) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace ed
