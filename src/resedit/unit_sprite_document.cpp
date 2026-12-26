#include "resedit/unit_sprite_document.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "core/file_io.h"
#include "resedit/tile_document.h"

namespace re {
namespace {

constexpr std::size_t kHistoryLimit = 64;

std::string joinPath(const std::string& base, const std::string& rel) {
    if (base.empty()) return rel;
    if (!base.empty() && (base.back() == '/' || base.back() == '\\'))
        return base + rel;
    return base + "/" + rel;
}

std::string timestampName() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d_%H%M%S", &local);
    return buf;
}

bool readBytes(const std::string& path, std::string& out) {
    std::FILE* f = br::openFileUtf8(path, "rb");
    if (!f) return false;
    out.clear();
    char chunk[8192];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        out.append(chunk, n);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    return !failed;
}

int fieldInt(const br::json::Value& obj, const char* key, int fallback) {
    const br::json::Value* value = obj.find(key);
    return value ? value->asInt(fallback) : fallback;
}

std::string fieldStr(const br::json::Value& obj, const char* key) {
    const br::json::Value* value = obj.find(key);
    return value ? value->asString() : std::string();
}

void setNumber(br::json::Value& obj, const char* key, int value) {
    for (auto& entry : obj.obj) {
        if (entry.first == key) {
            entry.second = br::json::Value(br::json::Value::Type::Number);
            entry.second.num = double(value);
            return;
        }
    }
    br::json::Value number(br::json::Value::Type::Number);
    number.num = double(value);
    obj.obj.emplace_back(key, std::move(number));
}

void setString(br::json::Value& obj, const char* key, const std::string& value) {
    for (auto& entry : obj.obj) {
        if (entry.first == key) {
            entry.second = br::json::Value(br::json::Value::Type::String);
            entry.second.str = value;
            return;
        }
    }
    br::json::Value text(br::json::Value::Type::String);
    text.str = value;
    obj.obj.emplace_back(key, std::move(text));
}

void eraseField(br::json::Value& obj, const char* key) {
    obj.obj.erase(
        std::remove_if(obj.obj.begin(), obj.obj.end(),
                       [&](const auto& entry) { return entry.first == key; }),
        obj.obj.end());
}

std::string pngPathFor(const std::string& assetsRoot, int id,
                       const std::string& pngField) {
    std::string rel;
    if (!pngField.empty()) {
        rel = pngField;
        if (rel.rfind("assets/", 0) == 0) rel = rel.substr(7);
        return joinPath(assetsRoot, rel);
    }
    return joinPath(assetsRoot, "sprites/units/" + std::to_string(id) + ".png");
}

std::vector<std::uint8_t> encodePng(const std::string& tempPrefix,
                                    const RgbaImage& image,
                                    std::string& error) {
    error.clear();
    if (!image.valid()) {
        error = "невалидное изображение спрайта";
        return {};
    }
    SDL_Surface* surface =
        SDL_CreateSurface(image.width, image.height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        error = "не создать поверхность PNG спрайта";
        return {};
    }
    if (!SDL_LockSurface(surface)) {
        SDL_DestroySurface(surface);
        error = "не заблокировать поверхность PNG спрайта";
        return {};
    }
    for (int y = 0; y < image.height; ++y)
        std::memcpy(static_cast<std::uint8_t*>(surface->pixels) +
                        std::size_t(y) * std::size_t(surface->pitch),
                    image.pixels.data() + std::size_t(y) * image.width * 4u,
                    std::size_t(image.width) * 4u);
    SDL_UnlockSurface(surface);
    const std::string temp = tempPrefix + ".resedit_encode.png";
    const bool saved = SDL_SavePNG(surface, temp.c_str());
    SDL_DestroySurface(surface);
    if (!saved) {
        error = std::string("не закодировать PNG спрайта: ") + SDL_GetError();
        return {};
    }
    std::string bytes;
    const bool read = readBytes(temp, bytes);
    std::remove(temp.c_str());
    if (!read) {
        error = "не прочитать закодированный PNG спрайта";
        return {};
    }
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
}

}  // namespace

int UnitSpriteDocument::indexById(int id) const {
    for (std::size_t i = 0; i < units.size(); ++i)
        if (units[i].id == id) return int(i);
    return -1;
}

bool UnitSpriteDocument::load(const std::string& root, std::string& error) {
    error.clear();
    undo_.clear();
    redo_.clear();
    gestureActive_ = false;
    gestureChanged_ = false;
    structuralDirty_ = false;
    units.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    jsonPath = joinPath(assetsRoot, "data/units_sprites.json");
    std::string parseError;
    if (!br::json::parseFile(jsonPath, doc, parseError)) {
        error = parseError.empty() ? ("не прочитать " + jsonPath) : parseError;
        return false;
    }
    if (!doc.isObject()) {
        error = jsonPath + ": ожидался объект верхнего уровня";
        return false;
    }
    const br::json::Value* list = doc.find("units");
    if (!list || !list->isArray()) {
        error = jsonPath + ": нет массива units";
        return false;
    }
    for (std::size_t i = 0; i < list->arr.size(); ++i) {
        const br::json::Value& item = list->arr[i];
        if (!item.isObject()) {
            error = jsonPath + ": units[" + std::to_string(i) + "] не объект";
            return false;
        }
        UnitSpriteData unit;
        unit.jsonIndex = int(i);
        unit.id = fieldInt(item, "id", -1);
        unit.name = fieldStr(item, "name");
        unit.role = fieldStr(item, "role");
        unit.sheet = fieldStr(item, "sheet");
        unit.pngField = fieldStr(item, "png");
        unit.pngPath = pngPathFor(assetsRoot, unit.id, unit.pngField);
        unit.meta.width = fieldInt(item, "width", 16);
        unit.meta.height = fieldInt(item, "height", 16);
        unit.meta.frames = fieldInt(item, "frames", 0);
        unit.meta.directions = fieldInt(item, "directions", 8);
        unit.meta.steps = fieldInt(item, "steps", 2);
        unit.meta.attackFrames = fieldInt(item, "attack_frames", 0);
        unit.meta.stepTicks = fieldInt(item, "step_ticks", 4);
        unit.meta.attackTicks = fieldInt(item, "attack_ticks", 10);
        if (unit.id < 0 || unit.name.empty()) {
            error = jsonPath + ": units[" + std::to_string(i) +
                    "] без корректных id/name";
            return false;
        }
        std::string imageError;
        if (!loadRgbaImage(unit.pngPath, unit.image, imageError)) {
            error = imageError;
            return false;
        }
        unit.savedMeta = unit.meta;
        unit.savedImage = unit.image;
        units.push_back(std::move(unit));
    }
    if (units.empty()) {
        error = jsonPath + ": нет спрайтов юнитов";
        return false;
    }
    return true;
}

bool UnitSpriteDocument::dirty() const {
    if (structuralDirty_) return true;
    for (const UnitSpriteData& unit : units)
        if (unit.imageDirty || unit.metaDirty) return true;
    return false;
}

UnitSpriteDocument::Snapshot UnitSpriteDocument::snapshot(int unitIndex) const {
    Snapshot s;
    s.unitIndex = unitIndex;
    if (unitIndex >= 0 && unitIndex < int(units.size())) {
        const UnitSpriteData& unit = units[std::size_t(unitIndex)];
        s.image = unit.image;
        s.meta = unit.meta;
        s.imageDirty = unit.imageDirty;
        s.metaDirty = unit.metaDirty;
    }
    return s;
}

void UnitSpriteDocument::refreshDirty(int unitIndex) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return;
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    unit.imageDirty = unit.image.width != unit.savedImage.width ||
                      unit.image.height != unit.savedImage.height ||
                      unit.image.pixels != unit.savedImage.pixels;
    unit.metaDirty = !(unit.meta == unit.savedMeta);
}

void UnitSpriteDocument::restore(const Snapshot& s) {
    if (s.unitIndex < 0 || s.unitIndex >= int(units.size())) return;
    UnitSpriteData& unit = units[std::size_t(s.unitIndex)];
    unit.image = s.image;
    unit.meta = s.meta;
    unit.imageDirty = s.imageDirty;
    unit.metaDirty = s.metaDirty;
    refreshDirty(s.unitIndex);
}

void UnitSpriteDocument::beginGesture(int unitIndex,
                                      const std::string& label) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return;
    if (gestureActive_) {
        if (gestureUnit_ == unitIndex) return;
        endGesture();
    }
    gestureBefore_ = snapshot(unitIndex);
    gestureBefore_.label = label;
    gestureActive_ = true;
    gestureUnit_ = unitIndex;
    gestureChanged_ = false;
}

void UnitSpriteDocument::endGesture() {
    if (!gestureActive_) return;
    if (gestureChanged_) {
        undo_.push_back(gestureBefore_);
        if (undo_.size() > kHistoryLimit) undo_.erase(undo_.begin());
        redo_.clear();
        lastHistoryUnit_ = gestureUnit_;
    }
    gestureActive_ = false;
    gestureChanged_ = false;
    gestureUnit_ = -1;
    gestureBefore_ = Snapshot{};
    for (int i = 0; i < int(units.size()); ++i) refreshDirty(i);
}

bool UnitSpriteDocument::undo() {
    if (gestureActive_) endGesture();
    if (undo_.empty()) return false;
    Snapshot before = undo_.back();
    undo_.pop_back();
    Snapshot current = snapshot(before.unitIndex);
    restore(before);
    redo_.push_back(std::move(current));
    lastHistoryUnit_ = before.unitIndex;
    return true;
}

bool UnitSpriteDocument::redo() {
    if (gestureActive_) endGesture();
    if (redo_.empty()) return false;
    Snapshot after = redo_.back();
    redo_.pop_back();
    Snapshot current = snapshot(after.unitIndex);
    restore(after);
    undo_.push_back(std::move(current));
    lastHistoryUnit_ = after.unitIndex;
    return true;
}

bool UnitSpriteDocument::frameBounds(int unitIndex, int frame, int& left,
                                     int& top, int& width, int& height) const {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return false;
    const UnitSpriteData& unit = units[std::size_t(unitIndex)];
    if (frame < 0 || frame >= unit.meta.frames) return false;
    const int fw = unit.frameWidth();
    if (fw <= 0 || unit.image.width % unit.meta.frames != 0 ||
        unit.image.height <= 0)
        return false;
    left = frame * fw;
    top = 0;
    width = fw;
    height = unit.image.height;
    return left >= 0 && left + width <= unit.image.width;
}

int UnitSpriteDocument::frameFor(const UnitSpriteData& unit, int direction,
                                 int step, bool attacking) {
    const int dirs = std::max(1, unit.meta.directions);
    const int steps = std::max(1, unit.meta.steps);
    const int total = std::max(0, unit.meta.frames);
    if (total == 0) return 0;
    if (attacking && unit.meta.attackFrames > 0) {
        int frame = dirs * steps + (direction % dirs);
        if (frame >= total) frame = total - 1;
        return frame;
    }
    int frame = (direction % dirs) * steps + (step % steps);
    if (frame >= total) frame %= total;
    return frame;
}

bool UnitSpriteDocument::paintBrush(int unitIndex, int frame, int px, int py,
                                    Color color, int size) {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!frameBounds(unitIndex, frame, left, top, width, height)) return false;
    if (px < 0 || py < 0 || px >= width || py >= height) return false;
    if (size < 1) size = 1;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Кисть");
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    bool changed = false;
    const int startX = px - (size - 1) / 2;
    const int startY = py - (size - 1) / 2;
    for (int dy = 0; dy < size; ++dy) {
        for (int dx = 0; dx < size; ++dx) {
            const int x = startX + dx;
            const int y = startY + dy;
            if (x < 0 || y < 0 || x >= width || y >= height) continue;
            if (pixelAt(unit.image, left + x, top + y) == color) continue;
            setPixelRgba(unit.image, left + x, top + y, color);
            changed = true;
        }
    }
    if (changed) {
        unit.imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

bool UnitSpriteDocument::floodFill(int unitIndex, int frame, int px, int py,
                                   Color color, int* changed) {
    if (changed) *changed = 0;
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!frameBounds(unitIndex, frame, left, top, width, height) ||
        px < 0 || py < 0 || px >= width || py >= height)
        return false;
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    const Color target = pixelAt(unit.image, left + px, top + py);
    if (target == color) return false;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Заливка");
    std::vector<int> stack;
    stack.push_back(py * width + px);
    std::vector<char> seen(std::size_t(width) * std::size_t(height), 0);
    int count = 0;
    while (!stack.empty()) {
        const int pos = stack.back();
        stack.pop_back();
        const int x = pos % width;
        const int y = pos / width;
        if (x < 0 || y < 0 || x >= width || y >= height) continue;
        const std::size_t index = std::size_t(y) * width + x;
        if (seen[index]) continue;
        seen[index] = 1;
        if (pixelAt(unit.image, left + x, top + y) != target) continue;
        setPixelRgba(unit.image, left + x, top + y, color);
        ++count;
        if (x > 0) stack.push_back(pos - 1);
        if (x + 1 < width) stack.push_back(pos + 1);
        if (y > 0) stack.push_back(pos - width);
        if (y + 1 < height) stack.push_back(pos + width);
    }
    if (count > 0) {
        unit.imageDirty = true;
        gestureChanged_ = true;
    }
    if (changed) *changed = count;
    if (started) endGesture();
    return count > 0;
}

bool UnitSpriteDocument::setMeta(int unitIndex, const UnitSpriteMeta& meta,
                                 std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный спрайт";
        return false;
    }
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    if (meta.frames <= 0 || meta.frames > unit.image.width ||
        unit.image.width % meta.frames != 0) {
        error = "frames должно делить ширину PNG без остатка";
        return false;
    }
    if (meta.width <= 0 || meta.height <= 0 || meta.directions <= 0 ||
        meta.directions > 8 ||
        meta.steps <= 0 || meta.stepTicks <= 0 || meta.attackTicks <= 0) {
        error = "размеры и тайминги должны быть > 0; directions — 1..8";
        return false;
    }
    if (meta.attackFrames < 0 || meta.attackFrames > meta.frames) {
        error = "attack_frames вне 0..frames";
        return false;
    }
    if (unit.meta == meta) return true;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Свойства спрайта");
    unit.meta = meta;
    unit.metaDirty = true;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

bool UnitSpriteDocument::setImage(int unitIndex, const RgbaImage& image,
                                  std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный спрайт";
        return false;
    }
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    if (!image.valid() || image.width < unit.meta.frames ||
        image.width % unit.meta.frames != 0 || image.height <= 0) {
        error = "ширина PNG должна делиться на frames без остатка";
        return false;
    }
    if (unit.image.width == image.width &&
        unit.image.height == image.height &&
        unit.image.pixels == image.pixels)
        return true;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Импорт полосы PNG");
    unit.image = image;
    unit.imageDirty = true;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

bool UnitSpriteDocument::setName(int unitIndex, const std::string& name,
                                 std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный спрайт";
        return false;
    }
    if (name.empty()) {
        error = "имя спрайта не может быть пустым";
        return false;
    }
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    if (unit.name == name) return true;
    br::json::Value* list = nullptr;
    for (auto& entry : doc.obj)
        if (entry.first == "units") list = &entry.second;
    if (!list || !list->isArray() || unit.jsonIndex < 0 ||
        unit.jsonIndex >= int(list->arr.size()) ||
        !list->arr[std::size_t(unit.jsonIndex)].isObject()) {
        error = "объект units_sprites.json повреждён";
        return false;
    }
    setString(list->arr[std::size_t(unit.jsonIndex)], "name", name);
    unit.name = name;
    structuralDirty_ = true;
    return true;
}

bool UnitSpriteDocument::resetUnit(int unitIndex) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return false;
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Сбросить спрайт");
    unit.image = unit.savedImage;
    unit.meta = unit.savedMeta;
    unit.imageDirty = true;
    unit.metaDirty = true;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

int UnitSpriteDocument::cloneUnit(int sourceIndex, int newId,
                                  const std::string& newName,
                                  std::string& error) {
    error.clear();
    if (sourceIndex < 0 || sourceIndex >= int(units.size())) {
        error = "неизвестный исходный спрайт";
        return -1;
    }
    if (newId < 0 || newId >= 64) {
        error = "новый id должен быть 0..63";
        return -1;
    }
    for (const UnitSpriteData& unit : units)
        if (unit.id == newId) {
            error = "id " + std::to_string(newId) + " уже занят";
            return -1;
        }
    br::json::Value* list = nullptr;
    for (auto& entry : doc.obj)
        if (entry.first == "units") list = &entry.second;
    if (!list || !list->isArray()) {
        error = "в units_sprites.json нет массива units";
        return -1;
    }
    const UnitSpriteData& source = units[std::size_t(sourceIndex)];
    if (source.jsonIndex < 0 ||
        source.jsonIndex >= int(list->arr.size()) ||
        !list->arr[std::size_t(source.jsonIndex)].isObject()) {
        error = "исходный объект units_sprites.json повреждён";
        return -1;
    }
    br::json::Value copy = list->arr[std::size_t(source.jsonIndex)];
    setNumber(copy, "id", newId);
    setString(copy, "name", newName);
    eraseField(copy, "png");
    list->arr.push_back(std::move(copy));

    UnitSpriteData clone = source;
    clone.jsonIndex = int(list->arr.size()) - 1;
    clone.id = newId;
    clone.name = newName;
    clone.pngField.clear();
    clone.pngPath = assetsRoot + "/sprites/units/" + std::to_string(newId) +
                    ".png";
    clone.imageDirty = true;
    clone.metaDirty = true;
    units.push_back(std::move(clone));
    structuralDirty_ = true;
    undo_.clear();
    redo_.clear();
    return int(units.size()) - 1;
}

bool UnitSpriteDocument::eraseUnit(int unitIndex, std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный спрайт";
        return false;
    }
    br::json::Value* list = nullptr;
    for (auto& entry : doc.obj)
        if (entry.first == "units") list = &entry.second;
    if (!list || !list->isArray()) {
        error = "в units_sprites.json нет массива units";
        return false;
    }
    const int jsonIndex = units[std::size_t(unitIndex)].jsonIndex;
    if (jsonIndex < 0 || jsonIndex >= int(list->arr.size())) {
        error = "объект units_sprites.json повреждён";
        return false;
    }
    list->arr.erase(list->arr.begin() + jsonIndex);
    units.erase(units.begin() + unitIndex);
    for (UnitSpriteData& unit : units)
        if (unit.jsonIndex > jsonIndex) --unit.jsonIndex;
    structuralDirty_ = true;
    undo_.clear();
    redo_.clear();
    return true;
}

std::vector<Color> UnitSpriteDocument::collectFrameColors(int unitIndex,
                                                          int frame) const {
    std::vector<Color> colors;
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!frameBounds(unitIndex, frame, left, top, width, height)) return colors;
    const UnitSpriteData& unit = units[std::size_t(unitIndex)];
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const Color c = pixelAt(unit.image, left + x, top + y);
            if (std::find(colors.begin(), colors.end(), c) != colors.end())
                continue;
            if (colors.size() >= kMaxPaletteColors) return colors;
            colors.push_back(c);
        }
    return colors;
}

RgbaImage UnitSpriteDocument::recoloredFramePreview(
    int unitIndex, int frame, const Palette& palette, int* changed) const {
    if (changed) *changed = 0;
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!frameBounds(unitIndex, frame, left, top, width, height))
        return RgbaImage{};
    RgbaImage result = units[std::size_t(unitIndex)].image;
    int count = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Color c = pixelAt(result, left + x, top + y);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(result, left + x, top + y,
                         Color{nc.r, nc.g, nc.b, c.a});
            ++count;
        }
    }
    if (changed) *changed = count;
    return result;
}

int UnitSpriteDocument::recolorFrame(int unitIndex, int frame,
                                     const Palette& palette) {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!frameBounds(unitIndex, frame, left, top, width, height)) return 0;
    if (nearestPaletteColor(Color{0, 0, 0, 255}, palette) < 0) return 0;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Перекрасить кадр");
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    int changed = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Color c = pixelAt(unit.image, left + x, top + y);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(unit.image, left + x, top + y,
                         Color{nc.r, nc.g, nc.b, c.a});
            ++changed;
        }
    }
    if (changed > 0) {
        unit.imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

int UnitSpriteDocument::recolorUnit(int unitIndex, const Palette& palette) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return 0;
    if (nearestPaletteColor(Color{0, 0, 0, 255}, palette) < 0) return 0;
    UnitSpriteData& unit = units[std::size_t(unitIndex)];
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Перекрасить спрайт");
    int changed = 0;
    for (int y = 0; y < unit.image.height; ++y) {
        for (int x = 0; x < unit.image.width; ++x) {
            const Color c = pixelAt(unit.image, x, y);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(unit.image, x, y, Color{nc.r, nc.g, nc.b, c.a});
            ++changed;
        }
    }
    if (changed > 0) {
        unit.imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

std::vector<std::string> UnitSpriteDocument::validate() const {
    std::vector<std::string> issues;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const UnitSpriteData& unit = units[i];
        const std::string label =
            "спрайт " + std::to_string(unit.id) + " (" + unit.name + ")";
        if (!unit.image.valid()) {
            issues.push_back("Ошибка: " + label + " — плохое изображение");
            continue;
        }
        if (unit.meta.directions <= 0 || unit.meta.directions > 8)
            issues.push_back("Ошибка: " + label +
                             " — directions должно быть 1..8");
        if (unit.meta.frames <= 0 ||
            unit.image.width % unit.meta.frames != 0) {
            issues.push_back("Ошибка: " + label +
                             " — ширина PNG не делится на frames");
            continue;
        }
        const int fw = unit.image.width / unit.meta.frames;
        if (fw != unit.meta.width || unit.image.height != unit.meta.height)
            issues.push_back("Предупреждение: " + label +
                             " — размер PNG-кадра " + std::to_string(fw) + "×" +
                             std::to_string(unit.image.height) +
                             " не совпадает с width/height " +
                             std::to_string(unit.meta.width) + "×" +
                             std::to_string(unit.meta.height));
        if (unit.meta.attackFrames > 0 &&
            unit.meta.frames < unit.meta.directions * unit.meta.steps +
                                    unit.meta.directions)
            issues.push_back("Предупреждение: " + label +
                             " — кадров удара меньше, чем направлений");
    }
    return issues;
}

bool UnitSpriteDocument::syncMetaDocument() {
    br::json::Value* listValue = nullptr;
    for (auto& entry : doc.obj)
        if (entry.first == "units") listValue = &entry.second;
    if (!listValue || !listValue->isArray()) return false;
    for (const UnitSpriteData& unit : units) {
        if (unit.jsonIndex < 0 ||
            unit.jsonIndex >= int(listValue->arr.size()))
            return false;
        br::json::Value& obj = listValue->arr[std::size_t(unit.jsonIndex)];
        if (!obj.isObject()) return false;
        setNumber(obj, "width", unit.meta.width);
        setNumber(obj, "height", unit.meta.height);
        setNumber(obj, "frames", unit.meta.frames);
        setNumber(obj, "directions", unit.meta.directions);
        setNumber(obj, "steps", unit.meta.steps);
        setNumber(obj, "attack_frames", unit.meta.attackFrames);
        setNumber(obj, "step_ticks", unit.meta.stepTicks);
        setNumber(obj, "attack_ticks", unit.meta.attackTicks);
    }
    return true;
}

bool UnitSpriteDocument::save(std::string& error) {
    error.clear();
    if (gestureActive_) endGesture();
    if (!dirty()) return true;
    bool metaDirty = structuralDirty_;
    for (const UnitSpriteData& unit : units)
        if (unit.metaDirty) metaDirty = true;
    if (metaDirty && !syncMetaDocument()) {
        error = "не обновить дерево units_sprites.json";
        return false;
    }
    std::vector<std::pair<std::string, std::string>> files;
    if (metaDirty) files.emplace_back(jsonPath, br::json::dump(doc) + "\n");
    for (UnitSpriteData& unit : units) {
        if (!unit.imageDirty) continue;
        std::string encodeError;
        const std::vector<std::uint8_t> bytes =
            encodePng(jsonPath, unit.image, encodeError);
        if (!encodeError.empty()) {
            error = encodeError;
            return false;
        }
        files.emplace_back(unit.pngPath,
                           std::string(bytes.begin(), bytes.end()));
    }
    if (files.empty()) return true;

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
    std::vector<std::pair<std::string, std::string>> backups;
    for (const auto& file : files) {
        const std::string& path = file.first;
        std::string rel = path;
        const std::size_t pos = rel.find(assetsRoot + "/");
        if (pos != std::string::npos) rel = rel.substr(pos + assetsRoot.size() + 1);
        const std::string backup = (backupRoot / rel).generic_string();
        std::error_code dirEc;
        std::filesystem::create_directories(
            std::filesystem::path(backup).parent_path(), dirEc);
        if (dirEc) {
            error = "не создать папку резервной копии";
            return false;
        }
        std::string old;
        if (!br::fileExistsUtf8(path)) {
            backups.emplace_back(path, std::string());
            continue;
        }
        if (!readBytes(path, old)) {
            error = "не прочитать заменяемый файл: " + path;
            return false;
        }
        if (!br::writeFileAtomicallyUtf8(backup, old, &error)) {
            error = "не сделать резервную копию: " + path;
            return false;
        }
        backups.emplace_back(path, backup);
    }
    std::vector<std::size_t> written;
    for (std::size_t i = 0; i < files.size(); ++i) {
        std::string writeError;
        if (!br::writeFileAtomicallyUtf8(files[i].first, files[i].second,
                                         &writeError)) {
            error = writeError.empty() ? ("не записать " + files[i].first)
                                       : writeError;
            for (std::size_t w = 0; w < written.size(); ++w) {
                if (backups[w].second.empty()) {
                    std::remove(backups[w].first.c_str());
                    continue;
                }
                std::string old;
                if (readBytes(backups[w].second, old))
                    (void)br::writeFileAtomicallyUtf8(backups[w].first, old);
            }
            return false;
        }
        written.push_back(i);
    }
    for (UnitSpriteData& unit : units) {
        if (unit.imageDirty) {
            unit.imageDirty = false;
            unit.savedImage = unit.image;
        }
        if (unit.metaDirty) {
            unit.metaDirty = false;
            unit.savedMeta = unit.meta;
        }
    }
    structuralDirty_ = false;
    return true;
}

}  // namespace re
