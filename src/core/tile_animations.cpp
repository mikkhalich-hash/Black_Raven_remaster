#include "core/tile_animations.h"

#include <algorithm>
#include <limits>
#include <set>
#include <string>

#include "core/json.h"
#include "core/load_util.h"

namespace br {
namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* value = obj.find(key);
    return value ? value->asInt(fallback) : fallback;
}

bool isReservedBase(int tile) {
    // 61..63 — лес, который resolveTile заменяет на 384 у одиночной клетки;
    // 120..127 — кайма зданий, которую resolveTile разворачивает в 128..382.
    return (tile >= 61 && tile <= 63) || (tile >= 120 && tile <= 127);
}

}  // namespace

const TileAnimation* TileAnimations::find(const std::string& tilesetId,
                                          int base) const {
    for (const auto& set : sets) {
        if (set.first != tilesetId) continue;
        for (const TileAnimation& animation : set.second)
            if (animation.base == base) return &animation;
    }
    return nullptr;
}

int TileAnimations::frameFor(const std::string& tilesetId, int base,
                             std::uint64_t timeMs) const {
    const TileAnimation* animation = find(tilesetId, base);
    if (!animation || animation->frames.empty() || animation->frameMs <= 0)
        return base;
    const std::uint64_t step =
        timeMs / std::uint64_t(animation->frameMs);
    const std::size_t index = animation->loop
        ? std::size_t(step % animation->frames.size())
        : std::min<std::size_t>(std::size_t(step),
                                animation->frames.size() - 1);
    return animation->frames[index];
}

bool TileAnimations::isAnimationFrame(const std::string& tilesetId,
                                      int tile) const {
    for (const auto& set : sets) {
        if (set.first != tilesetId) continue;
        for (const TileAnimation& animation : set.second) {
            if (animation.base == tile) continue;
            if (std::find(animation.frames.begin(), animation.frames.end(),
                          tile) != animation.frames.end())
                return true;
        }
    }
    return false;
}

tl::expected<TileAnimations, LoadError> loadTileAnimations(
    const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;

    auto bad = [&](std::string field, std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    const json::Value* sets = root.find("sets");
    if (!sets || !sets->isObject())
        return bad("sets", "tile_animations: нет объекта sets");

    TileAnimations out;
    for (const auto& entry : sets->obj) {
        const std::string& setId = entry.first;
        const json::Value& list = entry.second;
        if (!list.isArray())
            return bad("sets." + setId,
                       "tile_animations: анимации набора должны быть массивом");
        std::vector<TileAnimation> animations;
        std::set<int> bases;
        for (std::size_t index = 0; index < list.arr.size(); ++index) {
            const json::Value& item = list.arr[index];
            const std::string field =
                "sets." + setId + "[" + std::to_string(index) + "]";
            if (!item.isObject())
                return bad(field, "tile_animations: анимация должна быть объектом");
            const json::Value* baseValue = item.find("base");
            int base = -1;
            if (!baseValue || !json::intInRange(*baseValue, 0, 65535, base))
                return bad(field + ".base",
                           "tile_animations: base должен быть целым 0..65535");
            if (!bases.insert(base).second)
                return bad(field + ".base",
                           "tile_animations: повторяется base " +
                               std::to_string(base));
            if (isReservedBase(base))
                return bad(field + ".base",
                           "tile_animations: base " + std::to_string(base) +
                               " занят специальной логикой resolveTile");
            const json::Value* frames = item.find("frames");
            if (!frames || !frames->isArray() || frames->arr.empty())
                return bad(field + ".frames",
                           "tile_animations: frames должен быть непустым массивом");
            TileAnimation animation;
            animation.base = base;
            std::set<int> seen;
            for (std::size_t fi = 0; fi < frames->arr.size(); ++fi) {
                int frame = -1;
                if (!json::intInRange(frames->arr[fi], 0, 65535, frame))
                    return bad(field + ".frames[" + std::to_string(fi) + "]",
                               "tile_animations: кадр должен быть целым 0..65535");
                if (!seen.insert(frame).second)
                    return bad(field + ".frames[" + std::to_string(fi) + "]",
                               "tile_animations: повторяется кадр " +
                                   std::to_string(frame));
                animation.frames.push_back(frame);
            }
            if (!seen.count(base))
                return bad(field + ".frames",
                           "tile_animations: frames должен включать base");
            animation.frameMs = fieldInt(item, "frame_ms", 200);
            if (animation.frameMs <= 0 || animation.frameMs > 600000)
                return bad(field + ".frame_ms",
                           "tile_animations: frame_ms должен быть 1..600000");
            if (const json::Value* loop = item.find("loop")) {
                if (loop->type != json::Value::Type::Bool)
                    return bad(field + ".loop",
                               "tile_animations: loop должен быть bool");
                animation.loop = loop->asBool(true);
            }
            animations.push_back(std::move(animation));
        }
        // Кадр не может одновременно быть базой другой анимации.
        for (const TileAnimation& animation : animations)
            for (const TileAnimation& other : animations) {
                if (animation.base == other.base) continue;
                if (std::find(other.frames.begin(), other.frames.end(),
                              animation.base) != other.frames.end())
                    return bad("sets." + setId,
                               "tile_animations: base " +
                                   std::to_string(animation.base) +
                                   " используется как кадр другой анимации");
            }
        out.sets.emplace_back(setId, std::move(animations));
    }
    return out;
}

bool validateTileAnimations(const TileAnimations& animations,
                            const std::string& tilesetId,
                            const TileRects& rects, std::string& error) {
    error.clear();
    for (const auto& set : animations.sets) {
        if (set.first != tilesetId) continue;
        for (const TileAnimation& animation : set.second) {
            for (std::size_t i = 0; i < animation.frames.size(); ++i) {
                const int frame = animation.frames[i];
                if (frame < 0 || std::size_t(frame) >= rects.byTile.size() ||
                    !rects.byTile[std::size_t(frame)].valid()) {
                    error = "анимация base " +
                            std::to_string(animation.base) +
                            ": кадр " + std::to_string(frame) +
                            " отсутствует в tile_rects набора " + tilesetId;
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace br
