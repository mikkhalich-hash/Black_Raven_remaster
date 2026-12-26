#include "resedit/tile_document.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "core/file_io.h"

namespace re {
namespace {

constexpr std::size_t kHistoryLimit = 64;

br::json::Value numberValue(int value) {
    br::json::Value v(br::json::Value::Type::Number);
    v.num = double(value);
    return v;
}

br::json::Value* mutableFind(br::json::Value& value, const std::string& key) {
    if (!value.isObject()) return nullptr;
    for (auto& entry : value.obj)
        if (entry.first == key) return &entry.second;
    return nullptr;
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

std::string joinPath(const std::string& base, const std::string& rel) {
    if (base.empty()) return rel;
    if (!base.empty() && (base.back() == '/' || base.back() == '\\'))
        return base + rel;
    return base + "/" + rel;
}

bool isRectValidForImage(const TileRect& r, const RgbaImage& image) {
    return r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0 &&
           r.x <= image.width && r.y <= image.height &&
           r.x + r.w <= image.width && r.y + r.h <= image.height;
}

bool parseRect(const br::json::Value& value, TileRect& out) {
    if (!value.isArray() || value.arr.size() != 4) return false;
    int v[4]{};
    for (int i = 0; i < 4; ++i)
        if (!br::json::intInRange(value.arr[std::size_t(i)],
                                  std::numeric_limits<int>::min(),
                                  std::numeric_limits<int>::max(), v[i]))
            return false;
    out = TileRect{v[0], v[1], v[2], v[3]};
    return true;
}

br::json::Value rectValue(const TileRect& r) {
    br::json::Value arr(br::json::Value::Type::Array);
    arr.arr.reserve(4);
    arr.arr.push_back(numberValue(r.x));
    arr.arr.push_back(numberValue(r.y));
    arr.arr.push_back(numberValue(r.w));
    arr.arr.push_back(numberValue(r.h));
    return arr;
}

}  // namespace

bool loadRgbaImage(const std::string& path, RgbaImage& out, std::string& error) {
    error.clear();
    SDL_Surface* loaded = SDL_LoadPNG(path.c_str());
    if (!loaded) {
        error = "не прочитать PNG: " + path + " (" + SDL_GetError() + ")";
        return false;
    }
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (!rgba) {
        error = "не преобразовать PNG в RGBA32: " + path;
        return false;
    }
    if (rgba->w <= 0 || rgba->h <= 0 || !rgba->pixels) {
        SDL_DestroySurface(rgba);
        error = "пустой PNG: " + path;
        return false;
    }
    if (!SDL_LockSurface(rgba)) {
        error = "не заблокировать поверхность PNG: " + path;
        SDL_DestroySurface(rgba);
        return false;
    }
    RgbaImage image;
    image.width = rgba->w;
    image.height = rgba->h;
    image.pixels.resize(std::size_t(image.width) * std::size_t(image.height) *
                        4u);
    for (int y = 0; y < image.height; ++y) {
        std::memcpy(image.pixels.data() + std::size_t(y) * image.width * 4u,
                    static_cast<const std::uint8_t*>(rgba->pixels) +
                        std::size_t(y) * std::size_t(rgba->pitch),
                    std::size_t(image.width) * 4u);
    }
    SDL_UnlockSurface(rgba);
    SDL_DestroySurface(rgba);
    out = std::move(image);
    return true;
}

bool saveRgbaImageAtomically(const std::string& path, const RgbaImage& image,
                             std::string& error) {
    error.clear();
    if (!image.valid()) {
        error = "невалидное RGBA-изображение";
        return false;
    }
    SDL_Surface* surface =
        SDL_CreateSurface(image.width, image.height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        error = "не создать поверхность PNG";
        return false;
    }
    if (!SDL_LockSurface(surface)) {
        SDL_DestroySurface(surface);
        error = "не заблокировать поверхность PNG";
        return false;
    }
    for (int y = 0; y < image.height; ++y) {
        std::memcpy(static_cast<std::uint8_t*>(surface->pixels) +
                        std::size_t(y) * std::size_t(surface->pitch),
                    image.pixels.data() + std::size_t(y) * image.width * 4u,
                    std::size_t(image.width) * 4u);
    }
    SDL_UnlockSurface(surface);

    const std::string temp = path + ".resedit_png";
    const bool saved = SDL_SavePNG(surface, temp.c_str());
    SDL_DestroySurface(surface);
    if (!saved) {
        error = "не записать временный PNG: " + path + " (" + SDL_GetError() +
                ")";
        return false;
    }
    std::string bytes;
    const bool read = readBytes(temp, bytes);
    std::remove(temp.c_str());
    if (!read) {
        error = "не прочитать временный PNG";
        return false;
    }
    return br::writeFileAtomicallyUtf8(path, bytes, &error);
}

Color pixelAt(const RgbaImage& image, int x, int y) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height ||
        !image.valid())
        return Color{};
    const std::size_t i =
        (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u;
    return Color{image.pixels[i], image.pixels[i + 1], image.pixels[i + 2],
                 image.pixels[i + 3]};
}

void setPixelRgba(RgbaImage& image, int x, int y, Color color) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height ||
        !image.valid())
        return;
    const std::size_t i =
        (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u;
    image.pixels[i] = color.r;
    image.pixels[i + 1] = color.g;
    image.pixels[i + 2] = color.b;
    image.pixels[i + 3] = color.a;
}

bool TileDocument::load(const std::string& root, std::string& error) {
    error.clear();
    undo_.clear();
    redo_.clear();
    sets.clear();
    gestureActive_ = false;
    gestureChanged_ = false;
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    rectsPath = joinPath(assetsRoot, "data/tile_rects.json");
    std::string parseError;
    if (!br::json::parseFile(rectsPath, rectsDoc, parseError)) {
        error = parseError.empty() ? ("не прочитать " + rectsPath) : parseError;
        return false;
    }
    if (!rectsDoc.isObject()) {
        error = rectsPath + ": ожидался объект верхнего уровня";
        return false;
    }
    const br::json::Value* setsNode = rectsDoc.find("sets");
    if (!setsNode || !setsNode->isObject()) {
        error = rectsPath + ": нет объекта sets";
        return false;
    }
    for (const auto& entry : setsNode->obj) {
        const br::json::Value& set = entry.second;
        if (!set.isObject()) {
            error = rectsPath + ": набор " + entry.first + " не объект";
            return false;
        }
        const br::json::Value* atlas = set.find("atlas");
        const br::json::Value* rects = set.find("rects");
        if (!atlas ||
            atlas->type != br::json::Value::Type::String || atlas->str.empty() ||
            !rects || !rects->isArray()) {
            error = rectsPath + ": у набора " + entry.first +
                    " нет atlas/rects";
            return false;
        }
        TileSetData data;
        data.key = entry.first;
        data.atlasRel = atlas->str;
        data.atlasPath = joinPath(assetsRoot, data.atlasRel);
        std::string imageError;
        if (!loadRgbaImage(data.atlasPath, data.image, imageError)) {
            error = imageError;
            return false;
        }
        data.rects.reserve(rects->arr.size());
        for (std::size_t i = 0; i < rects->arr.size(); ++i) {
            const br::json::Value& item = rects->arr[i];
            if (item.isNull()) {
                data.rects.push_back(std::nullopt);
                continue;
            }
            TileRect rect;
            if (!parseRect(item, rect)) {
                error = rectsPath + ": " + entry.first + ".rects[" +
                        std::to_string(i) + "] должен быть null или [x,y,w,h]";
                return false;
            }
            data.rects.push_back(rect);
        }
        data.savedRects = data.rects;
        data.savedImage = data.image;
        sets.push_back(std::move(data));
    }
    if (sets.empty()) {
        error = rectsPath + ": нет наборов тайлов";
        return false;
    }
    return true;
}

bool TileDocument::dirty() const {
    for (const TileSetData& set : sets)
        if (set.imageDirty || set.rectsDirty) return true;
    return false;
}

bool TileDocument::setDirty(int index) const {
    return index >= 0 && index < int(sets.size()) &&
           (sets[std::size_t(index)].imageDirty ||
            sets[std::size_t(index)].rectsDirty);
}

TileDocument::Snapshot TileDocument::snapshot(int setIndex) const {
    Snapshot s;
    s.setIndex = setIndex;
    if (setIndex >= 0 && setIndex < int(sets.size())) {
        const TileSetData& set = sets[std::size_t(setIndex)];
        s.image = set.image;
        s.rects = set.rects;
        s.imageDirty = set.imageDirty;
        s.rectsDirty = set.rectsDirty;
    }
    return s;
}

void TileDocument::restore(const Snapshot& s) {
    if (s.setIndex < 0 || s.setIndex >= int(sets.size())) return;
    TileSetData& set = sets[std::size_t(s.setIndex)];
    set.image = s.image;
    set.rects = s.rects;
    set.imageDirty = s.imageDirty;
    set.rectsDirty = s.rectsDirty;
    refreshDirty(s.setIndex);
}

void TileDocument::refreshDirty(int setIndex) {
    if (setIndex < 0 || setIndex >= int(sets.size())) return;
    TileSetData& set = sets[std::size_t(setIndex)];
    set.imageDirty =
        set.image.width != set.savedImage.width ||
        set.image.height != set.savedImage.height ||
        set.image.pixels != set.savedImage.pixels;
    set.rectsDirty = set.rects != set.savedRects;
}

void TileDocument::beginGesture(int setIndex, const std::string& label) {
    if (setIndex < 0 || setIndex >= int(sets.size())) return;
    if (gestureActive_) {
        if (gestureSet_ == setIndex) return;
        endGesture();
    }
    gestureBefore_ = snapshot(setIndex);
    gestureBefore_.label = label;
    gestureActive_ = true;
    gestureSet_ = setIndex;
    gestureChanged_ = false;
}

void TileDocument::endGesture() {
    if (!gestureActive_) return;
    if (gestureChanged_) {
        undo_.push_back(gestureBefore_);
        if (undo_.size() > kHistoryLimit) undo_.erase(undo_.begin());
        redo_.clear();
        lastHistorySet_ = gestureSet_;
    }
    gestureActive_ = false;
    gestureChanged_ = false;
    gestureSet_ = -1;
    gestureBefore_ = Snapshot{};
    for (int i = 0; i < int(sets.size()); ++i) refreshDirty(i);
}

bool TileDocument::undo() {
    if (gestureActive_) endGesture();
    if (undo_.empty()) return false;
    Snapshot before = undo_.back();
    undo_.pop_back();
    Snapshot current = snapshot(before.setIndex);
    restore(before);
    redo_.push_back(std::move(current));
    lastHistorySet_ = before.setIndex;
    return true;
}

bool TileDocument::redo() {
    if (gestureActive_) endGesture();
    if (redo_.empty()) return false;
    Snapshot after = redo_.back();
    redo_.pop_back();
    Snapshot current = snapshot(after.setIndex);
    restore(after);
    undo_.push_back(std::move(current));
    lastHistorySet_ = after.setIndex;
    return true;
}

bool TileDocument::tilePixelInBounds(int setIndex, int tileIndex, int& x,
                                     int& y, int& w, int& h) const {
    if (setIndex < 0 || setIndex >= int(sets.size())) return false;
    const TileSetData& set = sets[std::size_t(setIndex)];
    if (tileIndex < 0 || tileIndex >= int(set.rects.size())) return false;
    const auto& rect = set.rects[std::size_t(tileIndex)];
    if (!rect || !isRectValidForImage(*rect, set.image)) return false;
    x = rect->x;
    y = rect->y;
    w = rect->w;
    h = rect->h;
    return true;
}

bool TileDocument::paintBrush(int setIndex, int tileIndex, int px, int py,
                              Color color, int size) {
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh)) return false;
    if (px < 0 || py < 0 || px >= rw || py >= rh) return false;
    if (size < 1) size = 1;
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Кисть");
    bool changed = false;
    const int startX = px - (size - 1) / 2;
    const int startY = py - (size - 1) / 2;
    for (int dy = 0; dy < size; ++dy) {
        for (int dx = 0; dx < size; ++dx) {
            const int tx = startX + dx;
            const int ty = startY + dy;
            if (tx < 0 || ty < 0 || tx >= rw || ty >= rh) continue;
            const int ix = rx + tx;
            const int iy = ry + ty;
            if (pixelAt(sets[std::size_t(setIndex)].image, ix, iy) == color)
                continue;
            setPixelRgba(sets[std::size_t(setIndex)].image, ix, iy, color);
            changed = true;
        }
    }
    if (changed) {
        sets[std::size_t(setIndex)].imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

bool TileDocument::paintTileRect(int setIndex, int tileIndex, int px, int py,
                                 int w, int h, Color color) {
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh) || w <= 0 ||
        h <= 0 || px < 0 || py < 0 || px + w > rw || py + h > rh)
        return false;
    const bool started = !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Прямоугольная кисть");
    RgbaImage& image = sets[std::size_t(setIndex)].image;
    bool changed = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int ix = rx + px + x;
            const int iy = ry + py + y;
            if (pixelAt(image, ix, iy) == color) continue;
            setPixelRgba(image, ix, iy, color);
            changed = true;
        }
    if (changed) {
        sets[std::size_t(setIndex)].imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

bool TileDocument::pasteTilePixels(int setIndex, int tileIndex, int px, int py,
                                   int w, int h,
                                   const std::vector<Color>& pixels) {
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh) || w <= 0 ||
        h <= 0 || px < 0 || py < 0 || px + w > rw || py + h > rh ||
        pixels.size() != std::size_t(w) * std::size_t(h))
        return false;
    const bool started = !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Вставка");
    RgbaImage& image = sets[std::size_t(setIndex)].image;
    bool changed = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Color color = pixels[std::size_t(y) * w + x];
            const int ix = rx + px + x;
            const int iy = ry + py + y;
            if (pixelAt(image, ix, iy) == color) continue;
            setPixelRgba(image, ix, iy, color);
            changed = true;
        }
    if (changed) {
        sets[std::size_t(setIndex)].imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

bool TileDocument::floodFill(int setIndex, int tileIndex, int px, int py,
                             Color color, int* changed) {
    if (changed) *changed = 0;
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh) ||
        px < 0 || py < 0 || px >= rw || py >= rh)
        return false;
    RgbaImage& image = sets[std::size_t(setIndex)].image;
    const Color target = pixelAt(image, rx + px, ry + py);
    if (target == color) return false;
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Заливка");
    std::vector<int> stack;
    stack.push_back(py * rw + px);
    std::vector<char> seen(std::size_t(rw) * std::size_t(rh), 0);
    int count = 0;
    while (!stack.empty()) {
        const int pos = stack.back();
        stack.pop_back();
        const int x = pos % rw;
        const int y = pos / rw;
        if (x < 0 || y < 0 || x >= rw || y >= rh) continue;
        const std::size_t sidx = std::size_t(y) * rw + x;
        if (seen[sidx]) continue;
        seen[sidx] = 1;
        const int ix = rx + x;
        const int iy = ry + y;
        if (pixelAt(image, ix, iy) != target) continue;
        setPixelRgba(image, ix, iy, color);
        ++count;
        if (x > 0) stack.push_back(pos - 1);
        if (x + 1 < rw) stack.push_back(pos + 1);
        if (y > 0) stack.push_back(pos - rw);
        if (y + 1 < rh) stack.push_back(pos + rw);
    }
    if (count > 0) {
        sets[std::size_t(setIndex)].imageDirty = true;
        gestureChanged_ = true;
    }
    if (changed) *changed = count;
    if (started) endGesture();
    return count > 0;
}

bool TileDocument::setTileRect(int setIndex, int tileIndex,
                               std::optional<TileRect> rect,
                               std::string& error) {
    error.clear();
    if (setIndex < 0 || setIndex >= int(sets.size())) {
        error = "неизвестный набор";
        return false;
    }
    TileSetData& set = sets[std::size_t(setIndex)];
    if (tileIndex < 0 || tileIndex >= int(set.rects.size())) {
        error = "неизвестный тайл";
        return false;
    }
    if (rect && !isRectValidForImage(*rect, set.image)) {
        error = "прямоугольник должен быть внутри листа и иметь размер > 0";
        return false;
    }
    if (set.rects[std::size_t(tileIndex)] == rect) return true;
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Прямоугольник");
    set.rects[std::size_t(tileIndex)] = rect;
    set.rectsDirty = true;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

bool TileDocument::setTileImage(int setIndex, int tileIndex,
                                const RgbaImage& source, std::string& error) {
    error.clear();
    if (setIndex < 0 || setIndex >= int(sets.size())) {
        error = "неизвестный набор";
        return false;
    }
    TileSetData& set = sets[std::size_t(setIndex)];
    if (tileIndex < 0 || tileIndex >= int(set.rects.size()) ||
        !set.rects[std::size_t(tileIndex)]) {
        error = "тайл не выбран";
        return false;
    }
    const TileRect rect = *set.rects[std::size_t(tileIndex)];
    if (!source.valid() || source.width != rect.w ||
        source.height != rect.h) {
        error = "PNG должен быть " + std::to_string(rect.w) + "×" +
                std::to_string(rect.h);
        return false;
    }
    if (!isRectValidForImage(rect, set.image)) {
        error = "прямоугольник тайла вне листа";
        return false;
    }
    const bool started = !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Импорт PNG тайла");
    for (int y = 0; y < rect.h; ++y)
        for (int x = 0; x < rect.w; ++x)
            setPixelRgba(set.image, rect.x + x, rect.y + y,
                         pixelAt(source, x, y));
    set.imageDirty = true;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

bool TileDocument::addTile(int setIndex, int& newTileIndex,
                           std::string& error) {
    error.clear();
    newTileIndex = -1;
    if (setIndex < 0 || setIndex >= int(sets.size())) {
        error = "неизвестный набор";
        return false;
    }
    TileSetData& set = sets[std::size_t(setIndex)];
    int emptySlot = -1;
    for (std::size_t i = 0; i < set.rects.size(); ++i)
        if (!set.rects[i]) {
            emptySlot = int(i);
            break;
        }
    constexpr int kSize = 16;
    std::optional<TileRect> candidate;
    for (int y = 0; y + kSize <= set.image.height && !candidate; y += kSize) {
        for (int x = 0; x + kSize <= set.image.width && !candidate; x += kSize) {
            const TileRect rect{x, y, kSize, kSize};
            bool overlap = false;
            for (const auto& existing : set.rects) {
                if (!existing) continue;
                if (rect.x < existing->x + existing->w &&
                    rect.x + rect.w > existing->x &&
                    rect.y < existing->y + existing->h &&
                    rect.y + rect.h > existing->y) {
                    overlap = true;
                    break;
                }
            }
            if (!overlap) candidate = rect;
        }
    }
    bool grew = false;
    if (!candidate) {
        if (set.image.width != 256 || set.image.height > 65535 - kSize) {
            error = "в листе нет свободного участка 16×16 и его нельзя расширить";
            return false;
        }
        const int oldHeight = set.image.height;
        set.image.height += kSize;
        set.image.pixels.resize(std::size_t(set.image.width) *
                                    std::size_t(set.image.height) * 4u,
                                0);
        candidate = TileRect{0, oldHeight, kSize, kSize};
        grew = true;
    }
    const bool append = emptySlot < 0;
    if (append) {
        if (set.rects.size() >= 65535) {
            error = "достигнут предел id тайла 65534";
            return false;
        }
        emptySlot = int(set.rects.size());
        set.rects.push_back(std::nullopt);
        undo_.clear();
        redo_.clear();
        lastHistorySet_ = -1;
    }
    const bool started = !gestureActive_ || gestureSet_ != setIndex;
    if (!append && started) beginGesture(setIndex, "Новый тайл");
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x)
            setPixelRgba(set.image, candidate->x + x, candidate->y + y,
                         Color{0, 0, 0, 0});
    set.rects[std::size_t(emptySlot)] = candidate;
    set.imageDirty = true;
    set.rectsDirty = true;
    if (!append) gestureChanged_ = true;
    if (grew) set.imageDirty = true;
    newTileIndex = emptySlot;
    if (!append && started) endGesture();
    return true;
}

bool TileDocument::resetTile(int setIndex, int tileIndex) {
    if (setIndex < 0 || setIndex >= int(sets.size())) return false;
    TileSetData& set = sets[std::size_t(setIndex)];
    if (tileIndex < 0 || tileIndex >= int(set.rects.size())) return false;
    if (tileIndex >= int(set.savedRects.size())) return false;
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Сбросить тайл");
    set.rects[std::size_t(tileIndex)] = set.savedRects[std::size_t(tileIndex)];
    set.rectsDirty = true;
    gestureChanged_ = true;
    const auto& current = set.rects[std::size_t(tileIndex)];
    const auto& saved = set.savedRects[std::size_t(tileIndex)];
    if (current && saved && set.savedImage.valid() && set.image.valid()) {
        for (int y = 0; y < saved->h; ++y)
            for (int x = 0; x < saved->w; ++x)
                setPixelRgba(set.image, saved->x + x, saved->y + y,
                             pixelAt(set.savedImage, saved->x + x,
                                     saved->y + y));
        set.imageDirty = true;
    }
    if (started) endGesture();
    return true;
}

std::vector<Color> TileDocument::collectTileColors(int setIndex,
                                                    int tileIndex) const {
    std::vector<Color> colors;
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh)) return colors;
    const RgbaImage& image = sets[std::size_t(setIndex)].image;
    for (int y = 0; y < rh; ++y) {
        for (int x = 0; x < rw; ++x) {
            const Color c = pixelAt(image, rx + x, ry + y);
            if (std::find(colors.begin(), colors.end(), c) != colors.end())
                continue;
            if (colors.size() >= kMaxPaletteColors) return colors;
            colors.push_back(c);
        }
    }
    return colors;
}

int TileDocument::tileAtPixel(int setIndex, int px, int py) const {
    if (setIndex < 0 || setIndex >= int(sets.size())) return -1;
    const TileSetData& set = sets[std::size_t(setIndex)];
    for (std::size_t i = 0; i < set.rects.size(); ++i) {
        const auto& r = set.rects[i];
        if (r && px >= r->x && py >= r->y && px < r->x + r->w &&
            py < r->y + r->h)
            return int(i);
    }
    return -1;
}

RgbaImage TileDocument::recoloredTilePreview(int setIndex, int tileIndex,
                                             const Palette& palette,
                                             int* changed) const {
    if (changed) *changed = 0;
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh))
        return RgbaImage{};
    RgbaImage result = sets[std::size_t(setIndex)].image;
    int count = 0;
    for (int y = 0; y < rh; ++y) {
        for (int x = 0; x < rw; ++x) {
            const int ix = rx + x;
            const int iy = ry + y;
            const Color c = pixelAt(result, ix, iy);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(result, ix, iy, Color{nc.r, nc.g, nc.b, c.a});
            ++count;
        }
    }
    if (changed) *changed = count;
    return result;
}

int TileDocument::recolorTile(int setIndex, int tileIndex,
                              const Palette& palette) {
    int rx = 0;
    int ry = 0;
    int rw = 0;
    int rh = 0;
    if (!tilePixelInBounds(setIndex, tileIndex, rx, ry, rw, rh)) return 0;
    if (nearestPaletteColor(Color{0, 0, 0, 255}, palette) < 0) return 0;
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Перекрасить тайл");
    RgbaImage& image = sets[std::size_t(setIndex)].image;
    int changed = 0;
    for (int y = 0; y < rh; ++y) {
        for (int x = 0; x < rw; ++x) {
            const int ix = rx + x;
            const int iy = ry + y;
            const Color c = pixelAt(image, ix, iy);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(image, ix, iy, Color{nc.r, nc.g, nc.b, c.a});
            ++changed;
        }
    }
    if (changed > 0) {
        sets[std::size_t(setIndex)].imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

int TileDocument::recolorSet(int setIndex, const Palette& palette) {
    if (setIndex < 0 || setIndex >= int(sets.size())) return 0;
    if (nearestPaletteColor(Color{0, 0, 0, 255}, palette) < 0) return 0;
    TileSetData& set = sets[std::size_t(setIndex)];
    const bool started =
        !gestureActive_ || gestureSet_ != setIndex;
    if (started) beginGesture(setIndex, "Перекрасить набор");
    int changed = 0;
    for (int y = 0; y < set.image.height; ++y) {
        for (int x = 0; x < set.image.width; ++x) {
            const Color c = pixelAt(set.image, x, y);
            if (c.a == 0) continue;
            const int index = nearestPaletteColor(c, palette);
            if (index < 0) continue;
            const Color nc = palette.colors[std::size_t(index)];
            if (nc.r == c.r && nc.g == c.g && nc.b == c.b) continue;
            setPixelRgba(set.image, x, y, Color{nc.r, nc.g, nc.b, c.a});
            ++changed;
        }
    }
    if (changed > 0) {
        set.imageDirty = true;
        gestureChanged_ = true;
    }
    if (started) endGesture();
    return changed;
}

std::vector<std::string> TileDocument::validate() const {
    std::vector<std::string> issues;
    for (std::size_t si = 0; si < sets.size(); ++si) {
        const TileSetData& set = sets[si];
        if (!set.image.valid()) {
            issues.push_back("Ошибка: набор " + set.key +
                             " — невалидное изображение");
            continue;
        }
        std::vector<std::pair<int, TileRect>> valid;
        for (std::size_t ti = 0; ti < set.rects.size(); ++ti) {
            const auto& rect = set.rects[ti];
            if (!rect) continue;
            if (!isRectValidForImage(*rect, set.image)) {
                issues.push_back("Ошибка: " + set.key + " / тайл " +
                                 std::to_string(ti) +
                                 " — прямоугольник вне листа");
                continue;
            }
            valid.emplace_back(int(ti), *rect);
        }
        for (std::size_t a = 0; a < valid.size(); ++a) {
            for (std::size_t b = a + 1; b < valid.size(); ++b) {
                const TileRect& r = valid[a].second;
                const TileRect& s = valid[b].second;
                if (r.x < s.x + s.w && r.x + r.w > s.x &&
                    r.y < s.y + s.h && r.y + r.h > s.y) {
                    issues.push_back(
                        "Предупреждение: " + set.key + " — тайлы " +
                        std::to_string(valid[a].first) + " и " +
                        std::to_string(valid[b].first) + " перекрываются");
                }
            }
        }
    }
    return issues;
}

bool TileDocument::syncRectsDocument() {
    br::json::Value* setsNode = mutableFind(rectsDoc, "sets");
    if (!setsNode || !setsNode->isObject()) return false;
    for (const TileSetData& set : sets) {
        br::json::Value* setNode = mutableFind(*setsNode, set.key);
        if (!setNode || !setNode->isObject()) return false;
        br::json::Value* rects = mutableFind(*setNode, "rects");
        if (!rects) return false;
        br::json::Value arr(br::json::Value::Type::Array);
        arr.arr.reserve(set.rects.size());
        for (const auto& rect : set.rects) {
            if (!rect)
                arr.arr.emplace_back();
            else
                arr.arr.push_back(rectValue(*rect));
        }
        *rects = std::move(arr);
    }
    return true;
}

std::vector<std::uint8_t> TileDocument::encodePng(const RgbaImage& image,
                                                    std::string& error) const {
    error.clear();
    if (!image.valid()) {
        error = "невалидное изображение для PNG";
        return {};
    }
    SDL_Surface* surface =
        SDL_CreateSurface(image.width, image.height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        error = "не создать поверхность PNG";
        return {};
    }
    if (!SDL_LockSurface(surface)) {
        SDL_DestroySurface(surface);
        error = "не заблокировать поверхность PNG";
        return {};
    }
    for (int y = 0; y < image.height; ++y)
        std::memcpy(static_cast<std::uint8_t*>(surface->pixels) +
                        std::size_t(y) * std::size_t(surface->pitch),
                    image.pixels.data() + std::size_t(y) * image.width * 4u,
                    std::size_t(image.width) * 4u);
    SDL_UnlockSurface(surface);
    const std::string temp = rectsPath + ".resedit_encode.png";
    const bool saved = SDL_SavePNG(surface, temp.c_str());
    SDL_DestroySurface(surface);
    if (!saved) {
        error = std::string("не закодировать PNG: ") + SDL_GetError();
        return {};
    }
    std::string bytes;
    const bool read = readBytes(temp, bytes);
    std::remove(temp.c_str());
    if (!read) {
        error = "не прочитать закодированный PNG";
        return {};
    }
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
}

bool TileDocument::save(std::string& error) {
    error.clear();
    if (gestureActive_) endGesture();
    if (!dirty()) return true;

    const std::vector<std::string> issues = validate();
    for (const std::string& issue : issues)
        if (issue.rfind("Ошибка:", 0) == 0) {
            error = issue;
            return false;
        }

    bool rectsDirty = false;
    for (const TileSetData& set : sets)
        if (set.rectsDirty) rectsDirty = true;
    if (rectsDirty && !syncRectsDocument()) {
        error = "не обновить дерево tile_rects.json";
        return false;
    }

    std::vector<std::pair<std::string, std::string>> files;
    if (rectsDirty)
        files.emplace_back(rectsPath, br::json::dump(rectsDoc) + "\n");
    for (TileSetData& set : sets) {
        if (!set.imageDirty) continue;
        std::string encodeError;
        const std::vector<std::uint8_t> bytes = encodePng(set.image, encodeError);
        if (!encodeError.empty()) {
            error = encodeError;
            return false;
        }
        files.emplace_back(set.atlasPath,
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
    const std::string assetPrefix = assetsRoot + "/";
    for (const auto& [path, unused] : files) {
        (void)unused;
        std::string rel = path;
        const std::size_t pos = rel.find(assetPrefix);
        if (pos != std::string::npos) rel = rel.substr(pos + assetPrefix.size());
        const std::string backup = (backupRoot / rel).generic_string();
        std::error_code dirEc;
        std::filesystem::create_directories(
            std::filesystem::path(backup).parent_path(), dirEc);
        if (dirEc) {
            error = "не создать папку резервной копии";
            return false;
        }
        std::string old;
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
                std::string old;
                if (readBytes(backups[w].second, old))
                    (void)br::writeFileAtomicallyUtf8(backups[w].first, old);
            }
            return false;
        }
        written.push_back(i);
    }

    if (rectsDirty)
        for (TileSetData& set : sets) set.rectsDirty = false;
    for (TileSetData& set : sets) {
        if (set.imageDirty) {
            set.imageDirty = false;
            set.savedImage = set.image;
        }
        if (!set.rectsDirty) set.savedRects = set.rects;
    }
    return true;
}

}  // namespace re
