// resedit/tile_document — редактируемые тайлы, их атласы и Undo/Redo.
//
// Документ хранит исходное дерево tile_rects.json и RGBA-пиксели каждого
// набора. Неизменённые поля JSON сохраняются. Все операции изменения идут
// через жесты: одно протягивание кистью или одна команда — один шаг истории.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/json.h"
#include "resedit/palette.h"

namespace re {

struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    bool valid() const {
        return width > 0 && height > 0 &&
               pixels.size() ==
                   std::size_t(width) * std::size_t(height) * 4u;
    }
};

struct TileRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

inline bool operator==(const TileRect& a, const TileRect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

struct TileSetData {
    std::string key;
    std::string atlasRel;
    std::string atlasPath;
    std::vector<std::optional<TileRect>> rects;
    RgbaImage image;

    // Снимок последнего успешного сохранения — для «Сбросить».
    std::vector<std::optional<TileRect>> savedRects;
    RgbaImage savedImage;

    bool imageDirty = false;
    bool rectsDirty = false;
};

bool loadRgbaImage(const std::string& path, RgbaImage& out, std::string& error);
bool saveRgbaImageAtomically(const std::string& path, const RgbaImage& image,
                             std::string& error);
Color pixelAt(const RgbaImage& image, int x, int y);
void setPixelRgba(RgbaImage& image, int x, int y, Color color);

class TileDocument {
public:
    TileDocument() = default;

    bool load(const std::string& assetsRoot, std::string& error);

    // Пишет только изменённые файлы, предварительно делая их резервные
    // копии в saves/resedit_backups/<дата-время>/.
    bool save(std::string& error);

    bool dirty() const;
    bool setDirty(int index) const;

    // Изменение пикселей и прямоугольников.
    bool paintBrush(int setIndex, int tileIndex, int px, int py, Color color,
                    int size = 1);
    bool paintTileRect(int setIndex, int tileIndex, int px, int py, int w,
                       int h, Color color);
    bool pasteTilePixels(int setIndex, int tileIndex, int px, int py, int w,
                         int h, const std::vector<Color>& pixels);
    bool floodFill(int setIndex, int tileIndex, int px, int py, Color color,
                   int* changed = nullptr);
    bool setTileRect(int setIndex, int tileIndex,
                     std::optional<TileRect> rect, std::string& error);
    bool setTileImage(int setIndex, int tileIndex, const RgbaImage& source,
                      std::string& error);
    bool addTile(int setIndex, int& newTileIndex, std::string& error);
    bool resetTile(int setIndex, int tileIndex);

    // Перекраска по палитре. Возвращает число изменённых пикселей.
    int recolorTile(int setIndex, int tileIndex, const Palette& palette);
    int recolorSet(int setIndex, const Palette& palette);

    // Предпросмотр перекраски выбранного тайла без изменения документа.
    RgbaImage recoloredTilePreview(int setIndex, int tileIndex,
                                   const Palette& palette, int* changed = nullptr) const;

    std::vector<Color> collectTileColors(int setIndex, int tileIndex) const;
    int tileAtPixel(int setIndex, int px, int py) const;
    std::vector<std::string> validate() const;

    // Один жест: beginGesture → серия paintBrush/… → endGesture.
    // Если изменение уже изменило документ, повторный beginGesture для того
    // же набора ничего не делает.
    void beginGesture(int setIndex, const std::string& label);
    void endGesture();
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    int lastHistorySet() const { return lastHistorySet_; }

    std::string assetsRoot;
    std::string rectsPath;
    br::json::Value rectsDoc;
    std::vector<TileSetData> sets;

private:
    struct Snapshot {
        int setIndex = -1;
        RgbaImage image;
        std::vector<std::optional<TileRect>> rects;
        bool imageDirty = false;
        bool rectsDirty = false;
        std::string label;
    };

    Snapshot snapshot(int setIndex) const;
    void restore(const Snapshot& snapshot);
    bool tilePixelInBounds(int setIndex, int tileIndex, int& x, int& y,
                           int& w, int& h) const;
    bool syncRectsDocument();
    void refreshDirty(int setIndex);
    std::vector<std::uint8_t> encodePng(const RgbaImage& image,
                                        std::string& error) const;

    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    bool gestureActive_ = false;
    int gestureSet_ = -1;
    bool gestureChanged_ = false;
    Snapshot gestureBefore_;
    int lastHistorySet_ = -1;
};

}  // namespace re
