// editor/ui_model — типизированные режимы и термины интерфейса.
#pragma once

namespace ed {

// Порядок совпадает с порядком вкладок и Tab-циклом.
enum EditorMode {
    ModeTerrain = 0,
    ModeUnits,
    ModeBuildings,
    ModeZones,
    ModeTriggers,
    ModeCount
};

enum class RightTab { Inspector = 0, Palette, Layers, Problems };

enum class TerrainTool { Brush = 0, Fill, Pick, Select, Place };

inline constexpr int kEditorModeCount = int(ModeCount);

inline const char* editorModeLabel(EditorMode mode) {
    switch (mode) {
        case ModeTerrain: return "Местность";
        case ModeUnits: return "Юниты";
        case ModeBuildings: return "Здания";
        case ModeZones: return "Зоны";
        case ModeTriggers: return "Триггеры";
        default: return "Местность";
    }
}

inline const char* editorModeStatus(EditorMode mode) {
    switch (mode) {
        case ModeTerrain: return "режим местности";
        case ModeUnits: return "режим юнитов";
        case ModeBuildings: return "режим зданий";
        case ModeZones: return "режим зон";
        case ModeTriggers: return "режим триггеров";
        default: return "режим местности";
    }
}

}  // namespace ed
