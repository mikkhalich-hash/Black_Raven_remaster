#include "editor/persistence.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

#include "core/file_io.h"
#include "core/json.h"
#include "core/mission.h"
#include "editor/operations.h"

namespace ed {

namespace {

br::json::Value jstr(const std::string& text) {
    br::json::Value v;
    v.type = br::json::Value::Type::String;
    v.str = text;
    return v;
}

br::json::Value jnum(int number) {
    br::json::Value v;
    v.type = br::json::Value::Type::Number;
    v.num = double(number);
    return v;
}

br::json::Value jarr() { return br::json::Value(br::json::Value::Type::Array); }
br::json::Value jobj() { return br::json::Value(br::json::Value::Type::Object); }

int jsonInt(const br::json::Value& obj, const char* key, int fallback = 0) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string jsonText(const br::json::Value& obj, const char* key) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

int digitsToInt(const br::json::Value* v, int fallback) {
    if (!v) return fallback;
    if (v->type == br::json::Value::Type::Number) return v->asInt(fallback);
    if (!v->isArray()) return fallback;
    int value = 0;
    for (const br::json::Value& digit : v->items())
        value = value * 10 + std::max(0, std::min(9, digit.asInt(0)));
    return value;
}

int tilesetBiome(const std::string& json, int fallback) {
    br::json::Value root;
    std::string err;
    if (!br::json::parse(json, root, err) || !root.isObject()) return fallback;
    const std::string id = jsonText(root, "id");
    if (id.size() >= 2 && id[0] == 'w' && id[1] >= '1' && id[1] <= '4')
        return id[1] - '0';
    return fallback;
}

std::string lowerAscii(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

}  // namespace

// Переносит изменённые зоны/триггеры в сырые секции 7/8 карты. Это нужно
// для карт без внешней миссии и заодно не даёт .brmap разойтись с ней.
void syncMissionSections(EditorDocument& doc) {
    doc.map.zones = doc.mission.zones;
    doc.map.triggers = doc.mission.triggers;
    br::json::Value root;
    std::string err;
    if (!br::json::parse(br::dumpMission(doc.mission), root, err) ||
        !root.isObject())
        return;
    for (int i = 0; i < 2; ++i) {
        const char* key = (i == 0) ? "zones" : "triggers";
        const std::uint8_t sectionId = (i == 0) ? 8 : 7;
        const br::json::Value* list = root.find(key);
        if (!list) continue;
        br::json::Value obj(br::json::Value::Type::Object);
        br::json::Value version;
        version.type = br::json::Value::Type::Number;
        version.num = 1;
        obj.obj.emplace_back("version", std::move(version));
        obj.obj.emplace_back(key, *list);
        // setMapSection обслуживает только текстовые секции 3..6.
        // Зоны и триггеры лежат в сырых секциях 7/8, поэтому обновляем
        // RawSection сами.
        const std::string text = br::json::dump(obj);
        bool updated = false;
        for (br::RawSection& section : doc.map.sections) {
            if (section.id != sectionId) continue;
            section.data.assign(text.begin(), text.end());
            updated = true;
            break;
        }
        if (!updated) {
            br::RawSection section;
            section.id = sectionId;
            section.data.assign(text.begin(), text.end());
            doc.map.sections.push_back(std::move(section));
        }
    }
}

bool hasMapExtension(const std::string& path) {
    constexpr const char* kExt = ".brmap";
    const std::size_t n = 6;
    if (path.size() < n) return false;
    return lowerAscii(path.substr(path.size() - n)) == kExt;
}

std::string ensureMapExtension(const std::string& path) {
    return hasMapExtension(path) ? path : path + ".brmap";
}

bool saveDocument(EditorDocument& doc, const br::Content& content,
                  const std::string& rawPath, std::string* error) {
    std::string fail;
    const std::string target = ensureMapExtension(rawPath);
    if (target.empty()) {
        fail = "пустой путь сохранения";
    } else {
        const std::vector<ValidationIssue> issues = validateDocument(content, doc);
        for (const ValidationIssue& issue : issues) {
            if (issue.error) {
                fail = "карта не прошла проверку: " + issue.text;
                break;
            }
        }
    }
    if (fail.empty()) {
        if (doc.missionDirty) syncMissionSections(doc);
        const std::string mapErr = br::saveMap(doc.map, target);
        if (!mapErr.empty()) fail = mapErr;
    }
    const bool inPlace = target == doc.mapPath;
    if (fail.empty() && doc.missionDirty && inPlace &&
        !doc.missionPath.empty()) {
        const std::string missionText = br::dumpMission(doc.mission);
        if (!br::writeFileAtomicallyUtf8(doc.missionPath, missionText, &fail))
            return false;
    }
    if (!fail.empty()) {
        if (error) *error = fail;
        return false;
    }
    if (!inPlace) {
        // Сохранили копию под другим именем: внешний файл старой миссии
        // не переписываем, действующей становится секция внутри карты.
        doc.missionPath.clear();
    }
    doc.missionDirty = false;
    doc.mapPath = target;
    doc.outPath = target;
    doc.currentFile = target;
    doc.dirty = false;
    return true;
}

bool exportMission(const EditorDocument& doc, const std::string& directory,
                   std::string* outPath, std::string* error) {
    std::string id = doc.mission.id;
    if (id.empty()) id = br::fileStemUtf8(doc.mapPath);
    if (!br::isSafeMissionId(id)) {
        if (error) *error = "недопустимый id миссии для экспорта: " + id;
        return false;
    }
    const std::string path = directory + "/" + id + ".json";
    std::string writeErr;
    if (!br::writeFileAtomicallyUtf8(path, br::dumpMission(doc.mission),
                                     &writeErr)) {
        if (error) *error = writeErr.empty() ? ("не записать " + path) : writeErr;
        return false;
    }
    if (outPath) *outPath = path;
    return true;
}

bool exportLevelJson(const EditorDocument& doc, const br::Content& content,
                     const std::string& directory, std::string* outPath,
                     std::string* error) {
    std::string id = doc.mission.id;
    if (id.empty()) id = br::fileStemUtf8(doc.mapPath);
    if (!br::isSafeMissionId(id)) {
        if (error) *error = "недопустимый id миссии для экспорта уровня";
        return false;
    }
    int number = content.levelFile.valid ? content.levelFile.number : 1;
    if (number < 1 || number > 99) number = 1;
    const std::string campaign =
        doc.mission.human == 1 ? "kung" : "human";
    const int mapType =
        (!doc.map.tiles.empty() && doc.map.tiles[0] == 1) ? 1 : 0;
    for (const br::UnitRecord& u : doc.map.units) {
        if (u.x < 1 || u.y < 1 || u.x >= doc.map.width ||
            u.y >= doc.map.height) {
            if (error)
                *error = "юнит (" + std::to_string(u.x) + "," +
                         std::to_string(u.y) +
                         ") вне игрового поля 1..width-1";
            return false;
        }
    }

    br::json::Value missionRoot;
    std::string parseErr;
    br::json::parse(doc.map.missionJson, missionRoot, parseErr);
    const br::json::Value* startObj =
        missionRoot.isObject() ? missionRoot.find("start") : nullptr;
    int startMoney = content.levelFile.startMoney;
    int startWood = content.levelFile.startWood;
    const br::json::Value* knownSpells = nullptr;
    if (startObj && startObj->isObject()) {
        startMoney = digitsToInt(startObj->find("money"), startMoney);
        startWood = digitsToInt(startObj->find("wood"), startWood);
        knownSpells = startObj->find("known_spells");
    }

    int music = content.levelFile.music;
    {
        br::json::Value m;
        std::string e;
        if (br::json::parse(doc.map.musicJson, m, e) && m.isObject())
            music = jsonInt(m, "index", music);
    }
    if (music < 0 || music > 7) music = 0;
    int biome = tilesetBiome(doc.map.tilesetJson,
                             int(content.levelFile.biome));
    if (biome < 1 || biome > 4) biome = 1;

    br::json::Value root = jobj();
    root.obj.emplace_back("schema", jstr("black-raven.level/1"));
    root.obj.emplace_back("level", jnum(number));
    root.obj.emplace_back("campaign", jstr(campaign));
    br::json::Value files = jobj();
    files.obj.emplace_back("map", jstr(id + ".brmap"));
    root.obj.emplace_back("files", std::move(files));

    br::json::Value params = jobj();
    auto addParam = [&params](const char* key, int value) {
        params.obj.emplace_back(key, jnum(value));
    };
    addParam("MASTER", doc.mission.human);
    addParam("fsLAND", biome);
    addParam("fsMUS", music);
    addParam("COLOR", content.levelFile.color);
    addParam("DIFFICULT", content.levelFile.difficult);
    addParam("levMAX", content.levelFile.levMax);
    addParam("lev1ST", content.levelFile.lev1st);
    addParam("levDEL", content.levelFile.levDel);
    addParam("levTYP", content.levelFile.levTyp);
    addParam("pntX", content.levelFile.pntX);
    addParam("pntY", content.levelFile.pntY);
    addParam("pntDEL", content.levelFile.pntDel);
    addParam("pntTAR", content.levelFile.pntTar);
    addParam("peon_W", content.levelFile.peonW);
    root.obj.emplace_back("params", std::move(params));

    br::json::Value start = jobj();
    start.obj.emplace_back("money", jnum(startMoney));
    start.obj.emplace_back("wood", jnum(startWood));
    start.obj.emplace_back("lev_t", jnum(mapType));
    start.obj.emplace_back("map_type", jnum(mapType));
    if (knownSpells && knownSpells->isObject())
        start.obj.emplace_back("known_spells", *knownSpells);
    root.obj.emplace_back("start", std::move(start));

    br::json::Value task = jobj();
    br::json::Value lines = jarr();
    const std::vector<std::string>& briefing =
        !doc.mission.briefingLines.empty() ? doc.mission.briefingLines
                                           : content.levelFile.taskLines;
    for (const std::string& line : briefing)
        lines.arr.push_back(jstr(line));
    task.obj.emplace_back("lines", std::move(lines));
    root.obj.emplace_back("task", std::move(task));

    br::json::Value map = jobj();
    map.obj.emplace_back("width", jnum(doc.map.width));
    map.obj.emplace_back("height", jnum(doc.map.height));
    map.obj.emplace_back("map_type", jnum(mapType));
    br::json::Value tiles = jarr();
    for (int y = 0; y < doc.map.height; ++y) {
        br::json::Value row = jarr();
        for (int x = 0; x < doc.map.width; ++x)
            row.arr.push_back(jnum(doc.map.tile(
                std::uint16_t(x), std::uint16_t(y))));
        tiles.arr.push_back(std::move(row));
    }
    map.obj.emplace_back("tiles", std::move(tiles));
    br::json::Value objects = jarr();
    for (const br::MineStock& ms : doc.map.mineStocks) {
        br::json::Value o = jobj();
        o.obj.emplace_back("kind", jstr("mine"));
        o.obj.emplace_back("x", jnum(ms.x));
        o.obj.emplace_back("y", jnum(ms.y));
        o.obj.emplace_back("gold_units", jnum(ms.trips));
        objects.arr.push_back(std::move(o));
    }
    map.obj.emplace_back("objects", std::move(objects));
    root.obj.emplace_back("map", std::move(map));

    br::json::Value units = jarr();
    for (const br::UnitRecord& u : doc.map.units) {
        br::json::Value item = jobj();
        item.obj.emplace_back("side_raw", jnum(u.owner));
        item.obj.emplace_back("type", jnum(u.type));
        item.obj.emplace_back("x", jnum(u.x));
        item.obj.emplace_back("y", jnum(u.y));
        units.arr.push_back(std::move(item));
    }
    root.obj.emplace_back("units", std::move(units));

    br::json::Value logic = jobj();
    logic.obj.emplace_back(
        "end_condition",
        jstr(content.levelFile.endCondition.empty()
                 ? "standard"
                 : content.levelFile.endCondition));
    br::json::Value patterns = jarr();
    for (const std::string& pattern : content.levelFile.patterns)
        patterns.arr.push_back(jstr(pattern));
    logic.obj.emplace_back("patterns", std::move(patterns));
    root.obj.emplace_back("logic", std::move(logic));

    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) {
        if (error) *error = "не создать каталог уровней: " + directory;
        return false;
    }
    char numBuf[16];
    std::snprintf(numBuf, sizeof numBuf, "%02d", number);
    const std::string path = directory + "/level_" + campaign + "_" +
                             std::string(numBuf) + ".json";
    std::string writeErr;
    if (!br::writeFileAtomicallyUtf8(path, br::json::dump(root) + "\n",
                                     &writeErr)) {
        if (error) *error = writeErr.empty() ? ("не записать " + path)
                                            : writeErr;
        return false;
    }
    if (outPath) *outPath = path;
    return true;
}

bool exportCampaignBundle(EditorDocument& doc, const br::Content& content,
                          const std::string& directory, std::string* error) {
    std::string id = doc.mission.id;
    if (id.empty()) id = br::fileStemUtf8(doc.mapPath);
    if (!br::isSafeMissionId(id)) {
        if (error) *error = "недопустимый id миссии для комплекта: " + id;
        return false;
    }
    const std::string mapsDir = directory + "/maps";
    const std::string missionsDir = directory + "/missions";
    const std::string levelsDir = directory + "/levels";
    std::error_code ec;
    std::filesystem::create_directories(mapsDir, ec);
    std::filesystem::create_directories(missionsDir, ec);
    std::filesystem::create_directories(levelsDir, ec);
    if (ec) {
        if (error) *error = "не создать каталоги комплекта: " + directory;
        return false;
    }
    EditorDocument copy = doc;
    syncMissionSections(copy);
    std::string err;
    const std::string mapFile = mapsDir + "/" + id + ".brmap";
    err = br::saveMap(copy.map, mapFile);
    if (!err.empty()) {
        if (error) *error = err;
        return false;
    }
    const std::string missionFile = missionsDir + "/" + id + ".json";
    if (!br::writeFileAtomicallyUtf8(missionFile, br::dumpMission(copy.mission),
                                     &err)) {
        if (error) *error = err.empty() ? ("не записать " + missionFile) : err;
        return false;
    }
    std::string levelPath;
    if (!exportLevelJson(doc, content, levelsDir, &levelPath, error))
        return false;
    return true;
}

}  // namespace ed
