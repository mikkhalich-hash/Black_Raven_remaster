// resedit/unit_sprite_document — спрайты юнитов: units_sprites.json и полосы PNG.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/json.h"
#include "resedit/palette.h"
#include "resedit/tile_document.h"

namespace re {

struct UnitSpriteMeta {
    int width = 16;
    int height = 16;
    int frames = 24;
    int directions = 8;
    int steps = 2;
    int attackFrames = 0;
    int stepTicks = 4;
    int attackTicks = 10;
};

inline bool operator==(const UnitSpriteMeta& a, const UnitSpriteMeta& b) {
    return a.width == b.width && a.height == b.height &&
           a.frames == b.frames && a.directions == b.directions &&
           a.steps == b.steps && a.attackFrames == b.attackFrames &&
           a.stepTicks == b.stepTicks && a.attackTicks == b.attackTicks;
}

// Предпросмотр ходьбы в braresedit идёт в два раза медленнее игры:
// один кадр держится 2 × step_ticks. Само значение step_ticks в данных
// и игровая анимация не меняются.
inline int spritePreviewStepTicks(int stepTicks) {
    return (stepTicks > 0 ? stepTicks : 1) * 2;
}

struct UnitSpriteData {
    int jsonIndex = -1;
    int id = 0;
    std::string name;
    std::string role;
    std::string sheet;
    std::string pngField;
    std::string pngPath;
    UnitSpriteMeta meta;
    UnitSpriteMeta savedMeta;
    RgbaImage image;
    RgbaImage savedImage;
    bool imageDirty = false;
    bool metaDirty = false;

    int frameWidth() const {
        return meta.frames > 0 ? image.width / meta.frames : 0;
    }
    TileRect frameRect(int frame) const {
        const int fw = frameWidth();
        return TileRect{frame * fw, 0, fw, image.height};
    }
};

class UnitSpriteDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error);
    bool dirty() const;

    bool paintBrush(int unitIndex, int frame, int px, int py, Color color,
                    int size = 1);
    bool floodFill(int unitIndex, int frame, int px, int py, Color color,
                   int* changed = nullptr);
    bool setMeta(int unitIndex, const UnitSpriteMeta& meta, std::string& error);
    bool setImage(int unitIndex, const RgbaImage& image, std::string& error);
    bool setName(int unitIndex, const std::string& name, std::string& error);
    bool resetUnit(int unitIndex);
    int cloneUnit(int sourceIndex, int newId, const std::string& newName,
                  std::string& error);
    bool eraseUnit(int unitIndex, std::string& error);
    int recolorFrame(int unitIndex, int frame, const Palette& palette);
    int recolorUnit(int unitIndex, const Palette& palette);
    RgbaImage recoloredFramePreview(int unitIndex, int frame,
                                    const Palette& palette,
                                    int* changed = nullptr) const;
    std::vector<Color> collectFrameColors(int unitIndex, int frame) const;
    std::vector<std::string> validate() const;

    void beginGesture(int unitIndex, const std::string& label);
    void endGesture();
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    int lastHistoryUnit() const { return lastHistoryUnit_; }

    int indexById(int id) const;
    static int frameFor(const UnitSpriteData& unit, int direction, int step,
                        bool attacking);

    std::string assetsRoot;
    std::string jsonPath;
    br::json::Value doc;
    std::vector<UnitSpriteData> units;

private:
    struct Snapshot {
        int unitIndex = -1;
        RgbaImage image;
        UnitSpriteMeta meta;
        bool imageDirty = false;
        bool metaDirty = false;
        std::string label;
    };
    Snapshot snapshot(int unitIndex) const;
    void restore(const Snapshot& snapshot);
    void refreshDirty(int unitIndex);
    bool syncMetaDocument();
    bool frameBounds(int unitIndex, int frame, int& left, int& top,
                     int& width, int& height) const;

    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    bool gestureActive_ = false;
    bool structuralDirty_ = false;
    int gestureUnit_ = -1;
    bool gestureChanged_ = false;
    Snapshot gestureBefore_;
    int lastHistoryUnit_ = -1;
};

}  // namespace re
