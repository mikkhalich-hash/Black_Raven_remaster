// core/assets — реализация поиска ассетов и подмены модами.
//
// Подробное описание — в core/assets.h.
//
// Зависимости: core/json.h, <cstdio>.
#include "core/assets.h"

#include <cstdio>

#include "core/file_io.h"
#include "core/json.h"

namespace br {

namespace {

// Безопасный относительный путь: без абсолютных корней, диска и «..».
bool safeRelative(const std::string& path) {
    if (path.empty()) return false;
    if (path.front() == '/' || path.front() == '\\') return false;
    if (path.find(':') != std::string::npos) return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t end = path.find_first_of("/\\", start);
        const std::string part =
            path.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start);
        if (part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

// Идентификатор мода: одно имя каталога, без разделителей и «..».
bool safeModId(const std::string& id) {
    return !id.empty() && id != "." && id != ".." &&
           id.find_first_of("/\\:") == std::string::npos;
}

// Читает строковое поле объекта.
std::string fieldStr(const json::Value& obj, const char* key,
                     const std::string& fallback = std::string()) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : fallback;
}

}  // namespace

const std::string* AssetManifest::find(const std::string& name) const {
    for (const auto& p : paths)
        if (p.first == name) return &p.second;
    return nullptr;
}

bool assetExists(const std::string& path) {
    return fileExistsUtf8(path);
}

std::string loadManifest(const std::string& path, AssetManifest& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;

    out.root = fieldStr(root, "root", "assets");
    out.modsDir = fieldStr(root, "mods_dir", "mods");
    if (!safeRelative(out.root) || !safeRelative(out.modsDir))
        return path + ": root/mods_dir должны быть относительными путями";

    out.mods.clear();
    if (const json::Value* mods = root.find("mods")) {
        if (mods->isArray()) {
            for (const json::Value& m : mods->items()) {
                const std::string id = m.asString();
                if (!safeModId(id))
                    return path + ": недопустимый id мода «" + id + "»";
                out.mods.push_back(id);
            }
        }
    }

    out.paths.clear();
    const json::Value* paths = root.find("paths");
    if (!paths || !paths->isObject()) return path + ": нет объекта paths";

    // Объект хранится списком пар в порядке файла.
    for (const auto& kv : paths->obj) {
        if (kv.first.empty()) return path + ": пустое имя пути";
        if (kv.second.type != json::Value::Type::String)
            return path + ": путь " + kv.first + " должен быть строкой";
        if (!safeRelative(kv.second.asString()))
            return path + ": путь " + kv.first + " небезопасен (.. или абсолютный)";
        for (const auto& other : out.paths)
            if (other.first == kv.first)
                return path + ": имя " + kv.first + " повторяется";
        out.paths.emplace_back(kv.first, kv.second.asString());
    }

    if (out.paths.empty()) return path + ": пустой список paths";
    return {};
}

std::string resolveAsset(const AssetManifest& manifest, const std::string& name) {
    const std::string* rel = manifest.find(name);
    if (!rel) return std::string();

    // Моды: последний включённый важнее предыдущих.
    for (auto it = manifest.mods.rbegin(); it != manifest.mods.rend(); ++it) {
        if (!safeModId(*it)) continue;
        const std::string candidate =
            manifest.modsDir + "/" + *it + "/" + *rel;
        if (assetExists(candidate)) return candidate;
    }
    return manifest.root + "/" + *rel;
}

std::string resolveRelativeAsset(const AssetManifest& manifest,
                                 const std::string& relPath) {
    if (!safeRelative(relPath)) return relPath;
    for (auto it = manifest.mods.rbegin(); it != manifest.mods.rend(); ++it) {
        if (!safeModId(*it)) continue;
        const std::string candidate =
            manifest.modsDir + "/" + *it + "/" + relPath;
        if (assetExists(candidate)) return candidate;
    }
    return manifest.root + "/" + relPath;
}

std::vector<std::string> resolveAssetDirs(const AssetManifest& manifest,
                                          const std::string& relDir) {
    std::vector<std::string> dirs;
    if (!safeRelative(relDir)) return dirs;

    const std::string base = manifest.root + "/" + relDir;
    if (assetExists(base)) dirs.push_back(base);

    for (const std::string& modId : manifest.mods) {
        if (!safeModId(modId)) continue;
        const std::string modDir =
            manifest.modsDir + "/" + modId + "/" + relDir;
        if (assetExists(modDir)) dirs.push_back(modDir);
    }
    return dirs;
}

std::vector<std::string> missingAssets(const AssetManifest& manifest,
                                       const std::vector<std::string>& names) {
    std::vector<std::string> out;
    for (const std::string& name : names) {
        const std::string path = resolveAsset(manifest, name);
        if (path.empty()) {
            out.push_back("в манифесте нет ассета " + name);
            continue;
        }
        if (!assetExists(path)) out.push_back("нет файла: " + path);
    }
    return out;
}

}  // namespace br
