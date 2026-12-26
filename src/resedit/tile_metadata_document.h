// resedit/tile_metadata_document — точечные типы/палитра и анимации тайлов.
//
// Типы и палитра редактируются как overrides в terrain.json, анимации — в
// отдельном tile_animations.json. Документ сохраняет оба файла атомарно с
// резервными копиями; при сохранении проверяет кадры по TileDocument.
#pragma once

#include <string>
#include <vector>

#include "core/json.h"
#include "core/terrain.h"
#include "core/tile_animations.h"

namespace re {

class TileDocument;

struct TileMetadataSnapshot {
    br::TerrainData terrain;
    br::TileAnimations animations;
    bool terrainEdited = false;
    bool animationsEdited = false;
};

class TileMetadataDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error, const TileDocument* tiles = nullptr);
    bool dirty() const { return terrainEdited || animationsEdited; }

    br::TerrainData terrain;
    br::TileAnimations animations;
    br::json::Value terrainDoc;
    br::json::Value animationsDoc;

    std::string assetsRoot;
    std::string terrainPath;
    std::string animationsPath;
    bool terrainEdited = false;
    bool animationsEdited = false;

    br::TerrainRange* overrideFor(int tile);
    const br::TerrainRange* overrideFor(int tile) const;
    // Создаёт override из текущего диапазона; для нового id — значения по
    // умолчанию. После создания поля можно менять до сохранения.
    br::TerrainRange& ensureOverride(int tile);
    bool removeOverride(int tile);
    bool effectivePalette(int tile) const;

    const br::TileAnimation* findAnimation(const std::string& setId,
                                           int base) const;
    br::TileAnimation* findAnimation(const std::string& setId, int base);
    br::TileAnimation& ensureAnimation(const std::string& setId, int base);
    bool removeAnimation(const std::string& setId, int base);
    bool validate(const TileDocument& tiles, std::string& error) const;
    TileMetadataSnapshot snapshot() const;
    void recordUndo(const TileMetadataSnapshot& previous);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool undo();
    bool redo();

private:
    bool syncTerrainDocument();
    bool syncAnimationsDocument();
    void restore(const TileMetadataSnapshot& snapshot);

    std::vector<TileMetadataSnapshot> undo_;
    std::vector<TileMetadataSnapshot> redo_;
};

}  // namespace re
