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

// Читает строковое поле объекта.
std::string fieldStr(const json::Value& obj, const char* key,
                     const std::string& fallback = std::string()) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : fallback;
}

}  // namespace

// Идентификатор мода: одно имя каталога, без разделителей и «..».
bool safeModId(const std::string& id) {
    return !id.empty() && id != "." && id != ".." &&
           id.find_first_of("/\\:") == std::string::npos;
}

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
    out.missionsDir = fieldStr(root, "missions_dir", "data/missions");
    if (!isSafeRelativePath(out.root) || !isSafeRelativePath(out.modsDir) ||
        !isSafeRelativePath(out.missionsDir))
        return path +
               ": root/mods_dir/missions_dir должны быть относительными путями";

    // Убираем хвостовые разделители: иначе склейка путей даёт «assets//rel».
    auto stripTrailing = [](std::string& s) {
        while (!s.empty() && (s.back() == '/' || s.back() == '\\'))
            s.pop_back();
    };
    stripTrailing(out.root);
    stripTrailing(out.modsDir);
    stripTrailing(out.missionsDir);
    if (out.root.empty() || out.modsDir.empty() || out.missionsDir.empty())
        return path + ": root/mods_dir/missions_dir не должны быть пустыми";

    out.mods.clear();
    if (const json::Value* mods = root.find("mods")) {
        // null трактуем как «модов нет»: так проще в манифестах.
        if (!mods->isArray() && !mods->isNull())
            return path + ": mods должен быть массивом или null";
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
        if (!isSafeRelativePath(kv.second.asString()))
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
    if (!isSafeRelativePath(relPath)) return std::string();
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
    if (!isSafeRelativePath(relDir)) return dirs;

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
