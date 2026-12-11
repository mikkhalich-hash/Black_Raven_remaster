// core/effects — спрайты эффектов и снарядов: реализация.
//
// Подробное описание — в core/effects.h.
//
// Зависимости: core/json.h, core/load_util.h.
#include "core/effects.h"

#include "core/file_io.h"
#include "core/json.h"
#include "core/load_util.h"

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

tl::expected<EffectsData, LoadError> loadEffects(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    if (!root.isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path, "",
                                        "ожидался объект"});
    }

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

    EffectsData out;
    if (const json::Value* list = root.find("sprites")) {
        if (!list->isArray()) {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            "sprites", "не массив"});
        }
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
            if (s.id.empty()) {
                return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                                path, "sprites",
                                                "у спрайта нет id"});
            }
            if (s.width <= 0 || s.height <= 0 || s.frameBytes <= 0 ||
                s.width > kMaxSpriteDim || s.height > kMaxSpriteDim ||
                s.frameBytes > kMaxFrameBytes) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, s.id,
                    "некорректная геометрия спрайта"});
            }
            if (s.offset < 0 || s.offset > kMaxOffset) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, s.id,
                    "смещение спрайта вне 0.." + std::to_string(kMaxOffset)});
            }
            if (s.frames <= 0) s.frames = 1;
            if (s.directions < 1) s.directions = 1;
            if (s.directions > kMaxDirections) s.directions = kMaxDirections;
            resolve(s.file);
            if (!s.png.empty()) resolve(s.png);
            if (s.file.empty() && s.png.empty()) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, s.id,
                    "не найден файл (путь отклонён или отсутствует)"});
            }
            out.sprites.push_back(std::move(s));
        }
    }
    if (out.sprites.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "sprites", "пустой список"});
    }

    if (const json::Value* list = root.find("projectiles")) {
        if (!list->isArray()) {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            "projectiles", "не массив"});
        }
        for (const json::Value& item : list->items()) {
            EffectProjectile p;
            p.type = fieldInt(item, "type", -1);
            p.name = fieldStr(item, "name");
            p.sprite = fieldStr(item, "sprite");
            if (p.type <= 0) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "projectiles",
                    "некорректный type у снаряда"});
            }
            if (p.sprite.empty() || !out.sprite(p.sprite)) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "projectiles",
                    "снаряд ссылается на неизвестный спрайт «" + p.sprite +
                        "»"});
            }
            out.projectiles.push_back(std::move(p));
        }
    }
    return out;
}

std::string loadEffects(const std::string& path, EffectsData& out) {
    auto result = loadEffects(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br
