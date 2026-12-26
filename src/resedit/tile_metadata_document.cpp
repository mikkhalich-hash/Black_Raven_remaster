#include "resedit/tile_metadata_document.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <set>
#include <utility>

#include "core/file_io.h"
#include "core/json.h"
#include "resedit/tile_document.h"

namespace re {
namespace {

bool legacyPalette(int tile) {
    if (tile < 0 || tile > 65535) return false;
    if (tile >= 78 && tile <= 112) return false;
    if (tile >= 113 && tile <= 127) return false;
    if (tile >= 128 && tile <= 382) return false;
    return true;
}

br::json::Value numberValue(int value) {
    br::json::Value v(br::json::Value::Type::Number);
    v.num = double(value);
    return v;
}

br::json::Value stringValue(std::string value) {
    br::json::Value v(br::json::Value::Type::String);
    v.str = std::move(value);
    return v;
}

br::json::Value boolValue(bool value) {
    br::json::Value v(br::json::Value::Type::Bool);
    v.b = value;
    return v;
}

br::json::Value* field(br::json::Value& object, const std::string& key) {
    if (!object.isObject()) return nullptr;
    for (auto& entry : object.obj)
        if (entry.first == key) return &entry.second;
    return nullptr;
}

void put(br::json::Value& object, const std::string& key,
         br::json::Value value) {
    if (br::json::Value* existing = field(object, key)) {
        *existing = std::move(value);
        return;
    }
    object.obj.emplace_back(key, std::move(value));
}

std::string hex6(std::uint32_t color) {
    char text[8];
    std::snprintf(text, sizeof text, "#%06X",
                  unsigned(color & 0xFFFFFFu));
    return text;
}

std::string timestampName() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d_%H%M%S", &local);
    return text;
}

bool readBytes(const std::string& path, std::string& out) {
    std::FILE* file = br::openFileUtf8(path, "rb");
    if (!file) return false;
    out.clear();
    char buffer[8192];
    std::size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof buffer, file)) > 0)
        out.append(buffer, count);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    return !failed;
}

bool sameRange(const br::TerrainRange& a, const br::TerrainRange& b) {
    return a.from == b.from && a.to == b.to && a.kind == b.kind &&
           a.name == b.name && a.ink == b.ink && a.paper == b.paper &&
           a.passable == b.passable && a.hasPalette == b.hasPalette &&
           a.palette == b.palette && a.paletteGroup == b.paletteGroup;
}

bool sameTerrain(const br::TerrainData& a, const br::TerrainData& b) {
    if (a.defaultPassable != b.defaultPassable || a.goMax != b.goMax ||
        a.ranges.size() != b.ranges.size() ||
        a.overrides.size() != b.overrides.size())
        return false;
    for (std::size_t i = 0; i < a.ranges.size(); ++i)
        if (!sameRange(a.ranges[i], b.ranges[i])) return false;
    for (std::size_t i = 0; i < a.overrides.size(); ++i)
        if (!sameRange(a.overrides[i], b.overrides[i])) return false;
    return true;
}

bool sameAnimation(const br::TileAnimation& a, const br::TileAnimation& b) {
    return a.base == b.base && a.frames == b.frames &&
           a.frameMs == b.frameMs && a.loop == b.loop;
}

bool sameAnimations(const br::TileAnimations& a, const br::TileAnimations& b) {
    if (a.sets.size() != b.sets.size()) return false;
    for (std::size_t i = 0; i < a.sets.size(); ++i) {
        if (a.sets[i].first != b.sets[i].first ||
            a.sets[i].second.size() != b.sets[i].second.size())
            return false;
        for (std::size_t j = 0; j < a.sets[i].second.size(); ++j)
            if (!sameAnimation(a.sets[i].second[j], b.sets[i].second[j]))
                return false;
    }
    return true;
}

bool writeWithBackups(const std::string& assetsRoot,
                      const std::vector<std::pair<std::string, std::string>>& files,
                      std::string& error) {
    if (files.empty()) return true;
    const std::filesystem::path assets(assetsRoot);
    std::filesystem::path backupRoot =
        assets.parent_path() / "saves" / "resedit_backups" /
        timestampName();
    for (int suffix = 1; std::filesystem::exists(backupRoot); ++suffix)
        backupRoot = assets.parent_path() / "saves" / "resedit_backups" /
                     (timestampName() + "_" + std::to_string(suffix));
    std::error_code ec;
    std::filesystem::create_directories(backupRoot, ec);
    if (ec) {
        error = "не создать папку резервных копий";
        return false;
    }
    const std::string prefix = assetsRoot + "/";
    std::vector<std::pair<std::string, std::string>> previous;
    for (const auto& file : files) {
        previous.emplace_back(file.first, std::string());
        if (!readBytes(file.first, previous.back().second)) {
            error = "не прочитать заменяемый файл: " + file.first;
            return false;
        }
        std::string relative = file.first;
        const std::size_t pos = relative.find(prefix);
        if (pos != std::string::npos)
            relative = relative.substr(pos + prefix.size());
        const std::filesystem::path backup = backupRoot / relative;
        std::error_code directoryError;
        std::filesystem::create_directories(backup.parent_path(),
                                            directoryError);
        if (directoryError ||
            !br::writeFileAtomicallyUtf8(backup.generic_string(),
                                         previous.back().second, &error)) {
            error = "не сделать резервную копию: " + file.first;
            return false;
        }
    }
    std::size_t written = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        std::string writeError;
        if (!br::writeFileAtomicallyUtf8(files[i].first, files[i].second,
                                         &writeError)) {
            error = writeError.empty()
                        ? "не записать " + files[i].first
                        : writeError;
            for (std::size_t j = 0; j < written; ++j)
                (void)br::writeFileAtomicallyUtf8(previous[j].first,
                                                   previous[j].second);
            return false;
        }
        ++written;
    }
    return true;
}

}  // namespace

bool TileMetadataDocument::load(const std::string& root,
                                std::string& error) {
    error.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    terrainPath = assetsRoot + "/data/terrain.json";
    animationsPath = assetsRoot + "/data/tile_animations.json";
    std::string parseError;
    if (!br::json::parseFile(terrainPath, terrainDoc, parseError)) {
        error = parseError.empty() ? "не прочитать " + terrainPath : parseError;
        return false;
    }
    auto loadedTerrain = br::loadTerrain(terrainPath);
    if (!loadedTerrain) {
        error = loadedTerrain.error().message;
        return false;
    }
    terrain = std::move(*loadedTerrain);
    if (!br::json::parseFile(animationsPath, animationsDoc, parseError)) {
        error = parseError.empty() ? "не прочитать " + animationsPath
                                   : parseError;
        return false;
    }
    auto loadedAnimations = br::loadTileAnimations(animationsPath);
    if (!loadedAnimations) {
        error = loadedAnimations.error().message;
        return false;
    }
    animations = std::move(*loadedAnimations);
    terrainEdited = false;
    animationsEdited = false;
    undo_.clear();
    redo_.clear();
    return true;
}

br::TerrainRange* TileMetadataDocument::overrideFor(int tile) {
    for (br::TerrainRange& range : terrain.overrides)
        if (range.from == tile) return &range;
    return nullptr;
}

const br::TerrainRange* TileMetadataDocument::overrideFor(int tile) const {
    for (const br::TerrainRange& range : terrain.overrides)
        if (range.from == tile) return &range;
    return nullptr;
}

br::TerrainRange& TileMetadataDocument::ensureOverride(int tile) {
    if (br::TerrainRange* existing = overrideFor(tile)) return *existing;
    const br::TerrainRange* current = br::terrainFor(terrain, tile);
    br::TerrainRange range;
    if (current) {
        range = *current;
    } else {
        range.kind = "unused";
        range.name = "Тайл " + std::to_string(tile);
        range.ink = 0x808080;
        range.paper = 0x000000;
        range.passable = false;
    }
    range.from = tile;
    range.to = tile;
    if (!range.hasPalette) {
        range.hasPalette = true;
        range.palette = legacyPalette(tile);
    }
    terrain.overrides.push_back(std::move(range));
    terrainEdited = true;
    return terrain.overrides.back();
}

bool TileMetadataDocument::removeOverride(int tile) {
    const auto it = std::remove_if(
        terrain.overrides.begin(), terrain.overrides.end(),
        [tile](const br::TerrainRange& range) { return range.from == tile; });
    if (it == terrain.overrides.end()) return false;
    terrain.overrides.erase(it, terrain.overrides.end());
    terrainEdited = true;
    return true;
}

bool TileMetadataDocument::effectivePalette(int tile) const {
    const br::TerrainRange* range = br::terrainFor(terrain, tile);
    if (range && range->hasPalette) return range->palette;
    return legacyPalette(tile);
}

const br::TileAnimation* TileMetadataDocument::findAnimation(
    const std::string& setId, int base) const {
    return animations.find(setId, base);
}

br::TileAnimation* TileMetadataDocument::findAnimation(
    const std::string& setId, int base) {
    for (auto& set : animations.sets) {
        if (set.first != setId) continue;
        for (br::TileAnimation& animation : set.second)
            if (animation.base == base) return &animation;
    }
    return nullptr;
}

br::TileAnimation& TileMetadataDocument::ensureAnimation(
    const std::string& setId, int base) {
    if (br::TileAnimation* existing = findAnimation(setId, base))
        return *existing;
    for (auto& set : animations.sets) {
        if (set.first != setId) continue;
        set.second.push_back(br::TileAnimation{base, {base}, 200, true});
        animationsEdited = true;
        return set.second.back();
    }
    animations.sets.push_back(
        {setId, {br::TileAnimation{base, {base}, 200, true}}});
    animationsEdited = true;
    return animations.sets.back().second.back();
}

bool TileMetadataDocument::removeAnimation(const std::string& setId,
                                           int base) {
    for (auto& set : animations.sets) {
        if (set.first != setId) continue;
        const auto it = std::remove_if(
            set.second.begin(), set.second.end(),
            [base](const br::TileAnimation& animation) {
                return animation.base == base;
            });
        if (it == set.second.end()) return false;
        set.second.erase(it, set.second.end());
        animationsEdited = true;
        return true;
    }
    return false;
}

bool TileMetadataDocument::validate(const TileDocument& tiles,
                                    std::string& error) const {
    error.clear();
    for (const br::TerrainRange& range : terrain.overrides)
        if (range.kind.empty()) {
            error = "override тайла " + std::to_string(range.from) +
                    ": пустой kind";
            return false;
        }
    for (const auto& set : tiles.sets) {
        br::TileRects rects;
        rects.byTile.resize(set.rects.size());
        for (std::size_t i = 0; i < set.rects.size(); ++i)
            if (set.rects[i])
                rects.byTile[i] = br::TileRect{
                    set.rects[i]->x, set.rects[i]->y,
                    set.rects[i]->w, set.rects[i]->h};
        if (!br::validateTileAnimations(animations, set.key, rects, error)) {
            error = "набор " + set.key + ": " + error;
            return false;
        }
    }
    for (const auto& set : animations.sets) {
        std::set<int> bases;
        for (const br::TileAnimation& animation : set.second) {
            if (!bases.insert(animation.base).second) {
                error = "набор " + set.first + ": повторяется base " +
                        std::to_string(animation.base);
                return false;
            }
            if ((animation.base >= 61 && animation.base <= 63) ||
                (animation.base >= 120 && animation.base <= 127)) {
                error = "набор " + set.first + ": base " +
                        std::to_string(animation.base) +
                        " занят специальной логикой resolveTile";
                return false;
            }
            if (animation.frameMs <= 0 || animation.frames.empty()) {
                error = "набор " + set.first + ": некорректная анимация " +
                        std::to_string(animation.base);
                return false;
            }
            if (std::find(animation.frames.begin(), animation.frames.end(),
                          animation.base) == animation.frames.end()) {
                error = "набор " + set.first + ": frames не содержит base " +
                        std::to_string(animation.base);
                return false;
            }
        }
        for (const br::TileAnimation& animation : set.second)
            for (const br::TileAnimation& other : set.second)
                if (animation.base != other.base &&
                    std::find(other.frames.begin(), other.frames.end(),
                              animation.base) != other.frames.end()) {
                    error = "набор " + set.first + ": base " +
                            std::to_string(animation.base) +
                            " является кадром другой анимации";
                    return false;
                }
    }
    return true;
}

bool TileMetadataDocument::syncTerrainDocument() {
    if (!terrainDoc.isObject()) return false;
    br::json::Value list(br::json::Value::Type::Array);
    for (const br::TerrainRange& range : terrain.overrides) {
        br::json::Value item(br::json::Value::Type::Object);
        item.obj.emplace_back("tile", numberValue(range.from));
        item.obj.emplace_back("kind", stringValue(range.kind));
        item.obj.emplace_back("name", stringValue(range.name));
        item.obj.emplace_back("ink", stringValue(hex6(range.ink)));
        item.obj.emplace_back("paper", stringValue(hex6(range.paper)));
        item.obj.emplace_back("passable", boolValue(range.passable));
        if (range.hasPalette) {
            item.obj.emplace_back("palette", boolValue(range.palette));
            if (!range.paletteGroup.empty())
                item.obj.emplace_back("palette_group",
                                      stringValue(range.paletteGroup));
        }
        list.arr.push_back(std::move(item));
    }
    put(terrainDoc, "overrides", std::move(list));
    return true;
}

bool TileMetadataDocument::syncAnimationsDocument() {
    if (!animationsDoc.isObject())
        animationsDoc = br::json::Value(br::json::Value::Type::Object);
    if (!field(animationsDoc, "version"))
        animationsDoc.obj.emplace_back("version", numberValue(1));
    br::json::Value sets(br::json::Value::Type::Object);
    for (const auto& set : animations.sets) {
        br::json::Value list(br::json::Value::Type::Array);
        for (const br::TileAnimation& animation : set.second) {
            br::json::Value item(br::json::Value::Type::Object);
            item.obj.emplace_back("base", numberValue(animation.base));
            br::json::Value frames(br::json::Value::Type::Array);
            for (int frame : animation.frames)
                frames.arr.push_back(numberValue(frame));
            item.obj.emplace_back("frames", std::move(frames));
            item.obj.emplace_back("frame_ms", numberValue(animation.frameMs));
            item.obj.emplace_back("loop", boolValue(animation.loop));
            list.arr.push_back(std::move(item));
        }
        sets.obj.emplace_back(set.first, std::move(list));
    }
    put(animationsDoc, "sets", std::move(sets));
    return true;
}

bool TileMetadataDocument::save(std::string& error,
                                const TileDocument* tiles) {
    error.clear();
    if (!dirty()) return true;
    if (tiles && !validate(*tiles, error)) return false;
    std::vector<std::pair<std::string, std::string>> files;
    if (terrainEdited) {
        if (!syncTerrainDocument()) {
            error = "не обновить terrain.json";
            return false;
        }
        files.emplace_back(terrainPath, br::json::dump(terrainDoc) + "\n");
    }
    if (animationsEdited) {
        if (!syncAnimationsDocument()) {
            error = "не обновить tile_animations.json";
            return false;
        }
        files.emplace_back(animationsPath,
                           br::json::dump(animationsDoc) + "\n");
    }
    if (!writeWithBackups(assetsRoot, files, error)) return false;
    terrainEdited = false;
    animationsEdited = false;
    undo_.clear();
    redo_.clear();
    return true;
}

TileMetadataSnapshot TileMetadataDocument::snapshot() const {
    TileMetadataSnapshot snapshot;
    snapshot.terrain = terrain;
    snapshot.animations = animations;
    snapshot.terrainEdited = terrainEdited;
    snapshot.animationsEdited = animationsEdited;
    return snapshot;
}

void TileMetadataDocument::recordUndo(const TileMetadataSnapshot& previous) {
    if (sameTerrain(previous.terrain, terrain) &&
        sameAnimations(previous.animations, animations))
        return;
    undo_.push_back(previous);
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}

void TileMetadataDocument::restore(const TileMetadataSnapshot& snapshot) {
    terrain = snapshot.terrain;
    animations = snapshot.animations;
    terrainEdited = snapshot.terrainEdited;
    animationsEdited = snapshot.animationsEdited;
}

bool TileMetadataDocument::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    const TileMetadataSnapshot previous = undo_.back();
    undo_.pop_back();
    restore(previous);
    return true;
}

bool TileMetadataDocument::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    const TileMetadataSnapshot next = redo_.back();
    redo_.pop_back();
    restore(next);
    return true;
}

}  // namespace re
