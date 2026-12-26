#include "resedit/effects_document.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <set>

#include "core/file_io.h"

namespace re {
namespace {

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
const br::json::Value* field(const br::json::Value& object,
                             const std::string& key) {
    if (!object.isObject()) return nullptr;
    for (const auto& entry : object.obj)
        if (entry.first == key) return &entry.second;
    return nullptr;
}
void put(br::json::Value& object, const char* key, br::json::Value value) {
    if (br::json::Value* existing = field(object, key)) {
        *existing = std::move(value);
        return;
    }
    object.obj.emplace_back(key, std::move(value));
}
int fieldInt(const br::json::Value& object, const char* key, int fallback) {
    const br::json::Value* v = field(object, key);
    return v ? v->asInt(fallback) : fallback;
}
std::string fieldStr(const br::json::Value& object, const char* key,
                     const std::string& fallback = {}) {
    const br::json::Value* v = field(object, key);
    return v ? v->asString(fallback) : fallback;
}
bool fieldBool(const br::json::Value& object, const char* key, bool fallback) {
    const br::json::Value* v = field(object, key);
    return v ? v->asBool(fallback) : fallback;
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
std::string resolvePngPath(const std::string& assetsRoot,
                          const std::string& raw) {
    if (raw.rfind("assets/", 0) == 0)
        return assetsRoot + "/" + raw.substr(7);
    if (!raw.empty() && (raw[0] == '/' || raw[0] == '\\' ||
                         (raw.size() > 1 && raw[1] == ':')))
        return raw;
    return assetsRoot + "/" + raw;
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
bool hasPngReference(const std::vector<EffectSpriteRecord>& sprites,
                     const std::string& path) {
    for (const EffectSpriteRecord& record : sprites)
        if (record.data.png == path) return true;
    return false;
}

}  // namespace

bool EffectDocument::load(const std::string& root, std::string& error) {
    error.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    path = assetsRoot + "/data/effects.json";
    std::string parseError;
    if (!br::json::parseFile(path, doc, parseError)) {
        error = parseError.empty() ? "не прочитать " + path : parseError;
        return false;
    }
    auto loaded = br::loadEffects(path);
    if (!loaded) {
        error = br::formatError(loaded.error());
        return false;
    }
    const br::json::Value* list = doc.find("sprites");
    const br::json::Value* plist = doc.find("projectiles");
    if (!list || !list->isArray() || !plist || !plist->isArray()) {
        error = "effects.json: нет массивов sprites/projectiles";
        return false;
    }
    sprites.clear();
    projectiles.clear();
    pendingRemovedPngs_.clear();
    dirtyJson_ = false;
    for (std::size_t i = 0; i < list->arr.size(); ++i) {
        const br::json::Value& object = list->arr[i];
        EffectSpriteRecord record;
        record.jsonIndex = int(i);
        record.data.id = fieldStr(object, "id");
        record.data.file = fieldStr(object, "file", "wmisc.dat");
        record.data.png = fieldStr(object, "png");
        record.data.offset = fieldInt(object, "offset", 0);
        record.data.width = fieldInt(object, "width", 8);
        record.data.height = fieldInt(object, "height", 16);
        record.data.frames = fieldInt(object, "frames", 1);
        record.data.frameBytes = fieldInt(object, "frame_bytes", 32);
        record.data.directional = fieldBool(object, "directional", false);
        record.data.directions = fieldInt(object, "directions", 1);
        if (record.data.png.empty()) {
            error = "effects.json: спрайт " + record.data.id + " без png";
            return false;
        }
        if (!loadRgbaImage(resolvePngPath(assetsRoot, record.data.png),
                           record.image, error)) {
            error = "спрайт " + record.data.id + ": " +
                    (error.empty() ? "не загрузить PNG" : error);
            return false;
        }
        sprites.push_back(std::move(record));
    }
    for (std::size_t i = 0; i < plist->arr.size(); ++i) {
        const br::json::Value& object = plist->arr[i];
        EffectProjectileRecord record;
        record.jsonIndex = int(i);
        record.data.type = fieldInt(object, "type", -1);
        record.data.name = fieldStr(object, "name");
        record.data.sprite = fieldStr(object, "sprite");
        projectiles.push_back(std::move(record));
    }
    return true;
}

bool EffectDocument::dirty() const {
    if (dirtyJson_) return true;
    for (const EffectSpriteRecord& record : sprites)
        if (record.imageDirty) return true;
    return false;
}

bool EffectDocument::writeSprite(br::json::Value& object,
                                 const br::EffectSprite& data) {
    if (!object.isObject()) return false;
    put(object, "id", stringValue(data.id));
    put(object, "png", stringValue(data.png));
    put(object, "width", numberValue(data.width));
    put(object, "height", numberValue(data.height));
    put(object, "frames", numberValue(data.frames));
    put(object, "directional", boolValue(data.directional));
    put(object, "directions", numberValue(data.directions));
    return true;
}

bool EffectDocument::writeProjectile(br::json::Value& object,
                                     const br::EffectProjectile& data) {
    if (!object.isObject()) return false;
    put(object, "type", numberValue(data.type));
    put(object, "name", stringValue(data.name));
    put(object, "sprite", stringValue(data.sprite));
    return true;
}

bool EffectDocument::setSprite(int index, const br::EffectSprite& data,
                               std::string& error) {
    error.clear();
    if (index < 0 || index >= int(sprites.size())) {
        error = "неизвестный спрайт эффекта";
        return false;
    }
    EffectSpriteRecord& record = sprites[std::size_t(index)];
    if (record.data.id != data.id) {
        error = "id спрайта эффекта менять нельзя";
        return false;
    }
    if (data.width <= 0 || data.height <= 0 || data.frames <= 0 ||
        data.directions < 1) {
        error = "размеры, frames и directions должны быть положительными";
        return false;
    }
    if (data.png.empty()) {
        error = "нужен путь PNG";
        return false;
    }
    if (data.png != record.data.png) {
        RgbaImage image;
        if (!loadRgbaImage(resolvePngPath(assetsRoot, data.png), image,
                           error)) {
            error = "новый PNG недоступен: " + error;
            return false;
        }
        record.image = std::move(image);
        record.imageDirty = true;
    }
    br::json::Value* list = field(doc, "sprites");
    if (!list || !list->isArray() || record.jsonIndex < 0 ||
        record.jsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return false;
    }
    record.data = data;
    writeSprite(list->arr[std::size_t(record.jsonIndex)], data);
    dirtyJson_ = true;
    return true;
}

bool EffectDocument::setProjectile(int index,
                                   const br::EffectProjectile& data,
                                   std::string& error) {
    error.clear();
    if (index < 0 || index >= int(projectiles.size())) {
        error = "неизвестный снаряд";
        return false;
    }
    if (data.type <= 0) {
        error = "type снаряда должен быть > 0";
        return false;
    }
    for (std::size_t i = 0; i < projectiles.size(); ++i)
        if (int(i) != index && projectiles[i].data.type == data.type) {
            error = "тип снаряда уже используется";
            return false;
        }
    bool spriteExists = false;
    for (const EffectSpriteRecord& record : sprites)
        if (record.data.id == data.sprite) spriteExists = true;
    if (!spriteExists) {
        error = "спрайт «" + data.sprite + "» не найден";
        return false;
    }
    EffectProjectileRecord& record = projectiles[std::size_t(index)];
    br::json::Value* list = field(doc, "projectiles");
    if (!list || !list->isArray() || record.jsonIndex < 0 ||
        record.jsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return false;
    }
    record.data = data;
    writeProjectile(list->arr[std::size_t(record.jsonIndex)], data);
    dirtyJson_ = true;
    return true;
}

bool EffectDocument::paintBrush(int index, int px, int py, Color color,
                                int size) {
    if (index < 0 || index >= int(sprites.size())) return false;
    EffectSpriteRecord& record = sprites[std::size_t(index)];
    if (!record.image.valid()) return false;
    const int radius = std::max(1, size);
    bool changed = false;
    for (int dy = 0; dy < radius; ++dy)
        for (int dx = 0; dx < radius; ++dx) {
            const int x = px + dx;
            const int y = py + dy;
            if (x < 0 || y < 0 || x >= record.image.width ||
                y >= record.image.height)
                continue;
            setPixelRgba(record.image, x, y, color);
            changed = true;
        }
    if (changed) record.imageDirty = true;
    return changed;
}

int EffectDocument::cloneSprite(int sourceIndex, std::string& error) {
    error.clear();
    if (sourceIndex < 0 || sourceIndex >= int(sprites.size())) {
        error = "неизвестный исходный спрайт";
        return -1;
    }
    const EffectSpriteRecord& source = sprites[std::size_t(sourceIndex)];
    std::string newId = source.data.id + "_copy";
    int suffix = 2;
    while (true) {
        bool used = false;
        for (const EffectSpriteRecord& record : sprites)
            if (record.data.id == newId) used = true;
        if (!used) break;
        newId = source.data.id + "_copy" + std::to_string(suffix++);
    }
    EffectSpriteRecord copy = source;
    copy.jsonIndex = int(sprites.size());
    copy.data.id = newId;
    copy.data.png = "assets/sprites/projectiles/" + newId + ".png";
    copy.imageDirty = true;
    br::json::Value* list = field(doc, "sprites");
    if (!list || !list->isArray() || source.jsonIndex < 0 ||
        source.jsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return -1;
    }
    br::json::Value object = list->arr[std::size_t(source.jsonIndex)];
    writeSprite(object, copy.data);
    list->arr.push_back(std::move(object));
    sprites.push_back(std::move(copy));
    dirtyJson_ = true;
    return int(sprites.size()) - 1;
}

int EffectDocument::cloneProjectile(int sourceIndex, std::string& error) {
    error.clear();
    if (sourceIndex < 0 || sourceIndex >= int(projectiles.size())) {
        error = "неизвестный исходный снаряд";
        return -1;
    }
    std::set<int> used;
    int maxType = 0;
    for (const EffectProjectileRecord& record : projectiles) {
        used.insert(record.data.type);
        maxType = std::max(maxType, record.data.type);
    }
    int newType = maxType + 1;
    while (used.count(newType)) ++newType;
    if (newType > 255) {
        error = "нет свободного type для снаряда";
        return -1;
    }
    EffectProjectileRecord copy = projectiles[std::size_t(sourceIndex)];
    const int sourceJsonIndex = copy.jsonIndex;
    copy.jsonIndex = int(projectiles.size());
    copy.data.type = newType;
    copy.data.name += " (копия)";
    br::json::Value* list = field(doc, "projectiles");
    if (!list || !list->isArray() || sourceJsonIndex < 0 ||
        sourceJsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return -1;
    }
    br::json::Value object = list->arr[std::size_t(sourceJsonIndex)];
    writeProjectile(object, copy.data);
    list->arr.push_back(std::move(object));
    projectiles.push_back(std::move(copy));
    dirtyJson_ = true;
    return int(projectiles.size()) - 1;
}

std::string EffectDocument::spriteReferenceReason(int index) const {
    if (index < 0 || index >= int(sprites.size())) return "неизвестный спрайт";
    const std::string id = sprites[std::size_t(index)].data.id;
    for (const EffectProjectileRecord& projectile : projectiles)
        if (projectile.data.sprite == id)
            return "на спрайт ссылается снаряд type " +
                   std::to_string(projectile.data.type);
    static const char* const hardcoded[] = {
        "arrow_hum", "building_boom", "cat_boom", "fire_weak", "fire_strong",
        "smoke", "rain", "stars", "fire_boom_wizard"};
    for (const char* name : hardcoded)
        if (id == name) return "id используется жёстко в игровом коде";
    return {};
}

std::string EffectDocument::projectileReferenceReason(int index) const {
    if (index < 0 || index >= int(projectiles.size()))
        return "неизвестный снаряд";
    const int type = projectiles[std::size_t(index)].data.type;
    br::json::Value units;
    std::string parseError;
    if (br::json::parseFile(assetsRoot + "/data/units.json", units,
                            parseError)) {
        const br::json::Value* list = units.find("units");
        if (list && list->isArray())
            for (const br::json::Value& unit : list->arr) {
                const br::json::Value* projectile =
                    unit.find("attack_projectile");
                if (projectile && projectile->asInt(-1) == type)
                    return "на type ссылается attack_projectile юнита " +
                           std::to_string(fieldInt(unit, "id", -1));
            }
    }
    return {};
}

bool EffectDocument::eraseSprite(int index, std::string& error) {
    error.clear();
    if (index < 0 || index >= int(sprites.size())) {
        error = "неизвестный спрайт";
        return false;
    }
    const std::string reason = spriteReferenceReason(index);
    if (!reason.empty()) {
        error = "спрайт используется: " + reason;
        return false;
    }
    br::json::Value* list = field(doc, "sprites");
    const int jsonIndex = sprites[std::size_t(index)].jsonIndex;
    if (!list || !list->isArray() || jsonIndex < 0 ||
        jsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return false;
    }
    std::string png = sprites[std::size_t(index)].data.png;
    list->arr.erase(list->arr.begin() + jsonIndex);
    sprites.erase(sprites.begin() + index);
    for (EffectSpriteRecord& record : sprites)
        if (record.jsonIndex > jsonIndex) --record.jsonIndex;
    if (!png.empty() && !hasPngReference(sprites, png) &&
        std::find(pendingRemovedPngs_.begin(), pendingRemovedPngs_.end(), png) ==
            pendingRemovedPngs_.end())
        pendingRemovedPngs_.push_back(png);
    dirtyJson_ = true;
    return true;
}

bool EffectDocument::eraseProjectile(int index, std::string& error) {
    error.clear();
    if (index < 0 || index >= int(projectiles.size())) {
        error = "неизвестный снаряд";
        return false;
    }
    const std::string reason = projectileReferenceReason(index);
    if (!reason.empty()) {
        error = "снаряд используется: " + reason;
        return false;
    }
    br::json::Value* list = field(doc, "projectiles");
    const int jsonIndex = projectiles[std::size_t(index)].jsonIndex;
    if (!list || !list->isArray() || jsonIndex < 0 ||
        jsonIndex >= int(list->arr.size())) {
        error = "объект effects.json повреждён";
        return false;
    }
    list->arr.erase(list->arr.begin() + jsonIndex);
    projectiles.erase(projectiles.begin() + index);
    for (EffectProjectileRecord& record : projectiles)
        if (record.jsonIndex > jsonIndex) --record.jsonIndex;
    dirtyJson_ = true;
    return true;
}

std::vector<std::string> EffectDocument::validate() const {
    std::vector<std::string> issues;
    std::set<std::string> ids;
    for (const EffectSpriteRecord& record : sprites) {
        const br::EffectSprite& sprite = record.data;
        const std::string label = "спрайт " + sprite.id;
        if (sprite.id.empty())
            issues.push_back("Ошибка: у спрайта пустой id");
        if (!ids.insert(sprite.id).second)
            issues.push_back("Ошибка: повторяется id спрайта " + sprite.id);
        if (sprite.width <= 0 || sprite.height <= 0 || sprite.frames <= 0 ||
            sprite.directions < 1)
            issues.push_back("Ошибка: " + label +
                             ": ширина/высота/frames/directions");
        if (!record.image.valid() ||
            record.image.width != sprite.width * sprite.frames ||
            record.image.height != sprite.height)
            issues.push_back("Ошибка: " + label +
                             ": PNG должен быть " +
                             std::to_string(sprite.width * sprite.frames) + "x" +
                             std::to_string(sprite.height) + ", сейчас " +
                             std::to_string(record.image.width) + "x" +
                             std::to_string(record.image.height));
    }
    std::set<int> types;
    for (const EffectProjectileRecord& record : projectiles) {
        const br::EffectProjectile& projectile = record.data;
        if (projectile.type <= 0 || projectile.type > 255)
            issues.push_back("Ошибка: type снаряда вне 1..255");
        if (!types.insert(projectile.type).second)
            issues.push_back("Ошибка: повторяется type снаряда " +
                             std::to_string(projectile.type));
        if (!ids.count(projectile.sprite))
            issues.push_back("Ошибка: снаряд " +
                             std::to_string(projectile.type) +
                             " ссылается на неизвестный спрайт " +
                             projectile.sprite);
    }
    return issues;
}

bool EffectDocument::save(std::string& error) {
    error.clear();
    if (!dirty()) return true;
    for (const std::string& issue : validate())
        if (issue.rfind("Ошибка:", 0) == 0) {
            error = issue;
            return false;
        }
    // Новый PNG (например, копия спрайта) должен существовать до вызова
    // loadEffects: штатная проверка ищет файл по пути из JSON.
    for (const EffectSpriteRecord& record : sprites) {
        if (!record.imageDirty) continue;
        std::error_code ec;
        const std::string png = resolvePngPath(assetsRoot, record.data.png);
        if (std::filesystem::exists(std::filesystem::path(png), ec))
            continue;
        std::filesystem::create_directories(
            std::filesystem::path(png).parent_path(), ec);
        if (!saveRgbaImageAtomically(png, record.image, error)) {
            error = "не записать новый PNG " + record.data.png + ": " + error;
            return false;
        }
    }
    const std::string text = br::json::dump(doc) + "\n";
    const std::string checkPath = path + ".resedit_check.json";
    {
        std::FILE* check = br::openFileUtf8(checkPath, "wb");
        if (!check) {
            error = "не открыть временный файл проверки effects.json";
            return false;
        }
        const bool wrote = std::fwrite(text.data(), 1, text.size(), check) ==
                           text.size();
        const bool closed = std::fclose(check) == 0;
        if (!wrote || !closed) {
            std::remove(checkPath.c_str());
            error = "не записать временный файл проверки effects.json";
            return false;
        }
    }
    auto loaded = br::loadEffects(checkPath);
    std::remove(checkPath.c_str());
    if (!loaded) {
        error = br::formatError(loaded.error());
        return false;
    }
    const std::filesystem::path assets(assetsRoot);
    const std::string stamp = timestampName();
    std::filesystem::path backupRoot =
        assets.parent_path() / "saves" / "resedit_backups" / stamp;
    for (int suffix = 1; std::filesystem::exists(backupRoot); ++suffix)
        backupRoot = assets.parent_path() / "saves" / "resedit_backups" /
                     (stamp + "_" + std::to_string(suffix));
    std::error_code ec;
    std::filesystem::create_directories(backupRoot, ec);
    if (ec) {
        error = "не создать папку резервных копий";
        return false;
    }
    std::string oldJson;
    const bool haveOld = readBytes(path, oldJson);
    for (const EffectSpriteRecord& record : sprites) {
        if (!record.imageDirty) continue;
        const std::string pngPath =
            resolvePngPath(assetsRoot, record.data.png);
        const std::filesystem::path png(pngPath);
        const std::filesystem::path backup = backupRoot / png;
        std::string old;
        if (readBytes(pngPath, old)) {
            std::filesystem::create_directories(backup.parent_path(), ec);
            if (ec || !br::writeFileAtomicallyUtf8(backup.generic_string(), old,
                                                    &error)) {
                error = "не сделать резервную копию " + record.data.png;
                return false;
            }
        }
        std::filesystem::create_directories(png.parent_path(), ec);
        if (!saveRgbaImageAtomically(pngPath, record.image, error)) {
            error = "не записать " + record.data.png + ": " + error;
            return false;
        }
    }
    if (dirtyJson_) {
        if (haveOld) {
            const std::string backup =
                (backupRoot / "assets" / "data" / "effects.json").generic_string();
            std::filesystem::create_directories(
                std::filesystem::path(backup).parent_path(), ec);
            if (ec || !br::writeFileAtomicallyUtf8(backup, oldJson, &error)) {
                error = "не сделать резервную копию effects.json";
                return false;
            }
        }
        if (!br::writeFileAtomicallyUtf8(path, text, &error)) return false;
    }
    for (EffectSpriteRecord& record : sprites) record.imageDirty = false;
    dirtyJson_ = false;
    for (const std::string& png : pendingRemovedPngs_) {
        if (png.empty()) continue;
        std::string old;
        const std::string pngPath = resolvePngPath(assetsRoot, png);
        if (!readBytes(pngPath, old)) continue;
        const std::filesystem::path backup =
            backupRoot / std::filesystem::path(png);
        std::filesystem::create_directories(backup.parent_path(), ec);
        if (!ec) (void)br::writeFileAtomicallyUtf8(backup.generic_string(), old);
        std::filesystem::remove(std::filesystem::path(pngPath), ec);
    }
    pendingRemovedPngs_.clear();
    return true;
}

}  // namespace re
