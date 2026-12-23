#include "editor/autosave.h"

#include <filesystem>
#include <string>

#include "core/file_io.h"
#include "core/json.h"
#include "core/map.h"
#include "core/mission.h"
#include "editor/persistence.h"

namespace ed {

namespace {

std::string join(const std::string& directory, const char* file) {
    return directory + "/" + file;
}

void jsonStringField(br::json::Value& obj, const char* key,
                     const std::string& value) {
    br::json::Value v;
    v.type = br::json::Value::Type::String;
    v.str = value;
    obj.obj.emplace_back(key, std::move(v));
}

std::string jsonField(const br::json::Value& obj, const char* key) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

std::string defaultAutosaveDirectory() { return "saves/editor_autosave"; }

bool hasAutosave(const std::string& directory, AutosaveInfo* info) {
    AutosaveInfo out;
    const std::string meta = join(directory, "draft.json");
    br::json::Value root;
    std::string err;
    if (br::json::parseFile(meta, root, err) && root.isObject()) {
        out.mapPath = jsonField(root, "map_path");
        out.outPath = jsonField(root, "out_path");
        out.missionPath = jsonField(root, "mission_path");
        out.exists = br::fileExistsUtf8(join(directory, "draft.brmap"));
    }
    if (info) *info = out;
    return out.exists;
}

bool writeAutosave(const EditorDocument& doc, const std::string& directory,
                   std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) {
        if (error) *error = "не создать каталог черновика: " + directory;
        return false;
    }
    // Автосохранение обязано включать текущие зоны/триггеры и для карты
    // без внешней миссии.
    EditorDocument copy = doc;
    syncMissionSections(copy);

    std::string err;
    err = br::saveMap(copy.map, join(directory, "draft.brmap"));
    if (!err.empty()) {
        if (error) *error = err;
        return false;
    }
    if (!br::writeFileAtomicallyUtf8(
            join(directory, "draft.mission.json"),
            br::dumpMission(copy.mission), &err)) {
        if (error) *error = err.empty() ? "не записать миссию черновика" : err;
        return false;
    }
    br::json::Value root(br::json::Value::Type::Object);
    br::json::Value version;
    version.type = br::json::Value::Type::Number;
    version.num = 1;
    root.obj.emplace_back("version", std::move(version));
    jsonStringField(root, "map_path", doc.mapPath);
    jsonStringField(root, "out_path", doc.outPath);
    jsonStringField(root, "mission_path", doc.missionPath);
    if (!br::writeFileAtomicallyUtf8(join(directory, "draft.json"),
                                     br::json::dump(root), &err)) {
        if (error) *error = err.empty() ? "не записать метаданные черновика" : err;
        return false;
    }
    return true;
}

bool readAutosave(EditorDocument& doc, const std::string& directory,
                  std::string* error) {
    AutosaveInfo info;
    if (!hasAutosave(directory, &info)) {
        if (error) *error = "черновик не найден";
        return false;
    }
    const auto mapR = br::loadMap(join(directory, "draft.brmap"));
    if (!mapR) {
        if (error) *error = mapR.error().message;
        return false;
    }
    br::Mission mission = doc.mission;
    const auto missionR =
        br::loadMission(join(directory, "draft.mission.json"));
    if (missionR) mission = *missionR;
    else if (!info.missionPath.empty()) mission = br::Mission{};
    mission.sourcePath = info.missionPath;
    doc.reset(*mapR, mission, info.missionPath);
    doc.mapPath = info.mapPath;
    doc.outPath = info.outPath.empty() ? info.mapPath : info.outPath;
    doc.currentFile = info.mapPath;
    doc.dirty = true;
    doc.missionDirty = !info.missionPath.empty();
    doc.status = "восстановлен черновик редактора";
    return true;
}

void clearAutosave(const std::string& directory) {
    std::error_code ec;
    std::filesystem::remove(join(directory, "draft.brmap"), ec);
    std::filesystem::remove(join(directory, "draft.mission.json"), ec);
    std::filesystem::remove(join(directory, "draft.json"), ec);
}

}  // namespace ed
