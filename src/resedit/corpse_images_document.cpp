#include "resedit/corpse_images_document.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>

#include "core/file_io.h"
#include "core/json.h"

namespace re {
namespace {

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
    char block[8192];
    std::size_t n = 0;
    while ((n = std::fread(block, 1, sizeof block, file)) > 0)
        out.append(block, n);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    return !failed;
}

std::string resolvePng(const std::string& assetsRoot, const std::string& raw) {
    if (raw.rfind("assets/", 0) == 0) return assetsRoot + "/" + raw.substr(7);
    if (!raw.empty() && (raw[0] == '/' || raw[0] == '\\')) return raw;
    return assetsRoot + "/" + raw;
}

}  // namespace

bool CorpseImagesDocument::load(const std::string& root, std::string& error) {
    error.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    br::json::Value doc;
    std::string parseError;
    if (!br::json::parseFile(assetsRoot + "/data/corpses.json", doc,
                             parseError)) {
        error = parseError.empty() ? "не прочитать corpses.json" : parseError;
        return false;
    }
    const char* keys[2] = {"sprite", "big"};
    for (int i = 0; i < 2; ++i) {
        const br::json::Value* group = doc.find(keys[i]);
        const br::json::Value* png = group ? group->find("png") : nullptr;
        if (!png) {
            error = std::string("corpses.json: нет png в ") + keys[i];
            return false;
        }
        paths[i] = resolvePng(assetsRoot, png->asString());
        if (!loadRgbaImage(paths[i], images[i], error)) {
            error = std::string("труп ") + keys[i] + ": " + error;
            return false;
        }
        imageDirty[i] = false;
    }
    loaded = true;
    return true;
}

bool CorpseImagesDocument::dirty() const {
    return imageDirty[0] || imageDirty[1];
}

bool CorpseImagesDocument::paintBrush(int imageIndex, int px, int py,
                                      Color color, int size) {
    if (!loaded || imageIndex < 0 || imageIndex > 1) return false;
    RgbaImage& image = images[imageIndex];
    if (!image.valid()) return false;
    const int radius = std::max(1, size);
    bool changed = false;
    for (int dy = 0; dy < radius; ++dy)
        for (int dx = 0; dx < radius; ++dx) {
            const int x = px + dx;
            const int y = py + dy;
            if (x < 0 || y < 0 || x >= image.width || y >= image.height)
                continue;
            setPixelRgba(image, x, y, color);
            changed = true;
        }
    if (changed) imageDirty[imageIndex] = true;
    return changed;
}

bool CorpseImagesDocument::save(std::string& error) {
    error.clear();
    if (!dirty()) return true;
    const std::filesystem::path assets(assetsRoot);
    std::filesystem::path backupRoot =
        assets.parent_path() / "saves" / "resedit_backups" / timestampName();
    for (int suffix = 1; std::filesystem::exists(backupRoot); ++suffix)
        backupRoot = assets.parent_path() / "saves" / "resedit_backups" /
                     (timestampName() + "_" + std::to_string(suffix));
    std::error_code ec;
    std::filesystem::create_directories(backupRoot, ec);
    if (ec) {
        error = "не создать папку резервных копий";
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (!imageDirty[i]) continue;
        std::string old;
        if (readBytes(paths[i], old)) {
            const std::filesystem::path backup =
                backupRoot / "assets" / "sprites" / "corpses" /
                std::filesystem::path(paths[i]).filename();
            std::filesystem::create_directories(backup.parent_path(), ec);
            if (ec || !br::writeFileAtomicallyUtf8(backup.generic_string(),
                                                    old, &error)) {
                error = "не сделать резервную копию PNG трупа";
                return false;
            }
        }
        if (!saveRgbaImageAtomically(paths[i], images[i], error)) {
            error = "не записать PNG трупа: " + error;
            return false;
        }
        imageDirty[i] = false;
    }
    return true;
}

}  // namespace re
