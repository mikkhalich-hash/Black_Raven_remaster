#include "resedit/json_text_document.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "core/file_io.h"
#include "core/json.h"
#include "core/building_frames.h"
#include "core/building_menu.h"
#include "core/corpses.h"
#include "core/resources.h"
#include "core/rules.h"
#include "core/sounds.h"
#include "core/tech.h"
#include "core/unit_menu.h"

namespace re {
namespace {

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

}  // namespace

bool JsonTextDocument::load(const std::string& root, std::string& error) {
    error.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    paths = {
        "buildings.json", "building_frames.json", "tech.json",
        "resources.json", "sounds.json", "corpses.json",
        "unit_menu.json", "building_menu.json", "tiles_semantics.json",
        "unit_colors.json", "ui.json", "keys.json", "ui_buttons.json",
        "tracks.json"};
    labels = {
        "buildings.json — здания", "building_frames.json — рамки зданий",
        "tech.json — исследования", "resources.json — экономика",
        "sounds.json — звуки", "corpses.json — трупы",
        "unit_menu.json — меню юнитов", "building_menu.json — меню зданий",
        "tiles_semantics.json — роли тайлов",
        "unit_colors.json — цвета юнитов", "ui.json — интерфейс",
        "keys.json — клавиши", "ui_buttons.json — иконки кнопок",
        "tracks.json — музыка"};
    if (fileIndex < 0 || fileIndex >= int(paths.size())) fileIndex = 0;
    return open(fileIndex, error);
}

std::string JsonTextDocument::text() const {
    if (buffer.empty()) return {};
    return std::string(buffer.data(),
                       strnlen(buffer.data(), buffer.size()));
}

bool JsonTextDocument::open(int index, std::string& error) {
    error.clear();
    if (index < 0 || index >= int(paths.size())) {
        error = "неизвестный JSON-файл";
        return false;
    }
    const std::string nextPath = assetsRoot + "/data/" + paths[std::size_t(index)];
    std::string content;
    if (!readBytes(nextPath, content)) {
        error = "не прочитать " + nextPath;
        return false;
    }
    br::json::Value parsed;
    std::string parseError;
    if (!br::json::parse(content, parsed, parseError)) {
        error = paths[std::size_t(index)] + ": " + parseError;
        return false;
    }
    constexpr std::size_t kBufferSize = 1024 * 1024;
    if (content.size() + 1 >= kBufferSize) {
        error = paths[std::size_t(index)] + ": файл больше 1 МиБ";
        return false;
    }
    fileIndex = index;
    path = nextPath;
    savedText = content;
    buffer.assign(kBufferSize, '\0');
    std::memcpy(buffer.data(), content.data(), content.size());
    return true;
}

bool JsonTextDocument::reopenCurrent(std::string& error) {
    if (dirty()) {
        error = "есть несохранённые изменения JSON-файла";
        return false;
    }
    return open(fileIndex, error);
}

bool JsonTextDocument::dirty() const {
    return text() != savedText;
}

bool JsonTextDocument::validate(std::string& error) const {
    error.clear();
    br::json::Value parsed;
    std::string parseError;
    if (!br::json::parse(text(), parsed, parseError)) {
        error = paths.empty() ? "ошибка JSON" : paths[std::size_t(fileIndex)] +
                                                   ": " + parseError;
        return false;
    }
    if (paths.empty() || fileIndex < 0 || fileIndex >= int(paths.size()))
        return true;
    const std::string name = paths[std::size_t(fileIndex)];
    auto needsCoreLoader = [&]() {
        return name == "buildings.json" || name == "building_frames.json" ||
               name == "tech.json" || name == "resources.json" ||
               name == "sounds.json" || name == "corpses.json" ||
               name == "unit_menu.json" || name == "building_menu.json";
    };
    if (!needsCoreLoader()) return true;
    const std::string checkPath = path + ".resedit_check.json";
    {
        std::FILE* check = br::openFileUtf8(checkPath, "wb");
        if (!check) {
            error = "не открыть временный файл проверки " + name;
            return false;
        }
        const std::string content = text();
        const bool wrote = std::fwrite(content.data(), 1, content.size(), check) ==
                           content.size();
        const bool closed = std::fclose(check) == 0;
        if (!wrote || !closed) {
            std::remove(checkPath.c_str());
            error = "не записать временный файл проверки " + name;
            return false;
        }
    }
    bool ok = false;
    std::string loadError;
    if (name == "buildings.json") {
        auto loaded = br::loadRulesFiles(assetsRoot + "/data/units.json",
                                         checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "building_frames.json") {
        ok = true;
        for (const char* tileset : {"w1land", "w2land", "w3land", "w4land"}) {
            auto loaded = br::loadBuildingFrames(checkPath, tileset);
            if (!loaded) {
                ok = false;
                loadError = br::formatError(loaded.error());
                break;
            }
        }
    } else if (name == "tech.json") {
        auto loaded = br::loadTech(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "resources.json") {
        auto loaded = br::loadResources(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "sounds.json") {
        auto loaded = br::loadSounds(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "corpses.json") {
        auto loaded = br::loadCorpses(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "unit_menu.json") {
        auto loaded = br::loadUnitMenu(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    } else if (name == "building_menu.json") {
        auto loaded = br::loadBuildingMenus(checkPath);
        ok = bool(loaded);
        if (!loaded) loadError = br::formatError(loaded.error());
    }
    std::remove(checkPath.c_str());
    error = loadError;
    return ok;
}

bool JsonTextDocument::save(std::string& error) {
    error.clear();
    if (!dirty()) return true;
    if (!validate(error)) return false;
    const std::string content = text();
    std::string old;
    if (!readBytes(path, old)) {
        error = "не прочитать заменяемый " + path;
        return false;
    }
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
    const std::filesystem::path backup =
        backupRoot / "assets" / "data" / paths[std::size_t(fileIndex)];
    std::filesystem::create_directories(backup.parent_path(), ec);
    if (ec || !br::writeFileAtomicallyUtf8(backup.generic_string(), old, &error)) {
        error = "не сделать резервную копию " + paths[std::size_t(fileIndex)];
        return false;
    }
    if (!br::writeFileAtomicallyUtf8(path, content, &error)) {
        (void)br::writeFileAtomicallyUtf8(path, old);
        return false;
    }
    savedText = content;
    return true;
}

}  // namespace re
