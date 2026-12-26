#pragma once

#include <string>
#include <vector>

#include "core/effects.h"
#include "core/json.h"
#include "resedit/palette.h"
#include "resedit/tile_document.h"

namespace re {

struct EffectSpriteRecord {
    int jsonIndex = -1;
    br::EffectSprite data;
    RgbaImage image;
    bool imageDirty = false;
};

struct EffectProjectileRecord {
    int jsonIndex = -1;
    br::EffectProjectile data;
};

class EffectDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error);
    bool dirty() const;

    std::vector<EffectSpriteRecord> sprites;
    std::vector<EffectProjectileRecord> projectiles;
    std::string assetsRoot;
    std::string path;
    br::json::Value doc;

    bool setSprite(int index, const br::EffectSprite& data, std::string& error);
    bool setProjectile(int index, const br::EffectProjectile& data,
                       std::string& error);
    bool paintBrush(int spriteIndex, int px, int py, Color color, int size);
    int cloneSprite(int sourceIndex, std::string& error);
    int cloneProjectile(int sourceIndex, std::string& error);
    bool eraseSprite(int index, std::string& error);
    bool eraseProjectile(int index, std::string& error);
    std::string spriteReferenceReason(int index) const;
    std::string projectileReferenceReason(int index) const;
    std::vector<std::string> validate() const;

private:
    bool writeSprite(br::json::Value& object, const br::EffectSprite& data);
    bool writeProjectile(br::json::Value& object,
                         const br::EffectProjectile& data);
    bool readSprite(int index, br::EffectSprite& data, std::string& error) const;
    bool readProjectile(int index, br::EffectProjectile& data,
                        std::string& error) const;

    std::vector<std::string> pendingRemovedPngs_;
    bool dirtyJson_ = false;
};

}  // namespace re
