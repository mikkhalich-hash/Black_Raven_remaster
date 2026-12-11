// core/effects — спрайты эффектов и снарядов: реализация.
//
// Подробное описание — в core/effects.h.
//
// Зависимости: core/json.h.
#include "core/effects.h"
#include "core/file_io.h"

#include <cstdio>

#include "core/json.h"

namespace br {

namespace {

constexpr int kMaxSpriteDim   = 256;
constexpr int kMaxFrameBytes  = 64 * 1024;
constexpr int kMaxOffset      = 1 << 28;
constexpr int kMaxDirections  = 16;

std::string fieldStr(const json::Value& obj, const char* key,
                     const std::string& fallback = std::string()) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : fallback;
}

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

bool fieldBool(const json::Value& obj, const char* key, bool fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asBool(fallback) : fallback;
}

}  // namespace

const EffectSprite* EffectsData::sprite(const std::string& id) const {
    for (const EffectSprite& s : sprites)
        if (s.id == id) return &s;
    return nullptr;
}

int EffectsData::spriteIndex(const std::string& id) const {
    for (std::size_t i = 0; i < sprites.size(); ++i)
        if (sprites[i].id == id) return int(i);
    return -1;
}

const EffectProjectile* EffectsData::projectile(int type) const {
    for (const EffectProjectile& p : projectiles)
        if (p.type == type) return &p;
    return nullptr;
}

std::string loadEffects(const std::string& path, EffectsData& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    if (!root.isObject()) return path + ": ожидался объект";

    // Путь ищем рядом с json; если рядом нет — оставляем исходный
    // (он задан от корня проекта). Небезопасные пути отклоняем.
    auto resolve = [&path](std::string& name) {
        if (name.empty()) return;
        if (!isSafeRelativePath(name)) {
            name.clear();
            return;
        }
        const std::string resolved = resolveRelativePath(path, name);
        if (!resolved.empty()) {
            name = resolved;
            return;
        }
        // Файла рядом с json нет и от корня проекта нет — сигналим
        // «не найден» через пустое имя (ниже есть проверка).
        if (!fileExistsUtf8(name)) name.clear();
    };

    out.sprites.clear();
    if (const json::Value* list = root.find("sprites")) {
        if (!list->isArray()) return path + ": sprites не массив";
        for (const json::Value& item : list->items()) {
            EffectSprite s;
            s.id = fieldStr(item, "id");
            s.file = fieldStr(item, "file", "wmisc.dat");
            s.png = fieldStr(item, "png");
            s.offset = fieldInt(item, "offset", 0);
            s.width = fieldInt(item, "width", 8);
            s.height = fieldInt(item, "height", 16);
            s.frames = fieldInt(item, "frames", 1);
            s.frameBytes = fieldInt(item, "frame_bytes", 32);
            s.directional = fieldBool(item, "directional", false);
            s.directions = fieldInt(item, "directions", 1);
            if (s.id.empty()) return path + ": у спрайта нет id";
            if (s.width <= 0 || s.height <= 0 || s.frameBytes <= 0 ||
                s.width > kMaxSpriteDim || s.height > kMaxSpriteDim ||
                s.frameBytes > kMaxFrameBytes)
                return path + ": у спрайта «" + s.id +
                       "» некорректная геометрия";
            if (s.offset < 0 || s.offset > kMaxOffset)
                return path + ": у спрайта «" + s.id +
                       "» смещение вне 0.." + std::to_string(kMaxOffset);
            if (s.frames <= 0) s.frames = 1;
            if (s.directions < 1) s.directions = 1;
            if (s.directions > kMaxDirections) s.directions = kMaxDirections;
            resolve(s.file);
            if (!s.png.empty()) resolve(s.png);
            if (s.file.empty() && s.png.empty())
                return path + ": у спрайта «" + s.id +
                       "» не найден файл (путь отклонён или отсутствует)";
            out.sprites.push_back(std::move(s));
        }
    }
    if (out.sprites.empty()) return path + ": пустой список sprites";

    out.projectiles.clear();
    if (const json::Value* list = root.find("projectiles")) {
        if (!list->isArray()) return path + ": projectiles не массив";
        for (const json::Value& item : list->items()) {
            EffectProjectile p;
            p.type = fieldInt(item, "type", -1);
            p.name = fieldStr(item, "name");
            p.sprite = fieldStr(item, "sprite");
            if (p.type <= 0)
                return path + ": некорректный type у снаряда";
            if (p.sprite.empty() || !out.sprite(p.sprite))
                return path + ": снаряд ссылается на неизвестный спрайт «" +
                       p.sprite + "»";
            out.projectiles.push_back(std::move(p));
        }
    }
    return {};
}

}  // namespace br
