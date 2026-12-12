// data/game_content — единая загрузка содержания: реализация.
#include "data/game_content.h"

#include <algorithm>
#include <cctype>

#include "core/map.h"
#include "data/level_json.h"

namespace br {
namespace data {

namespace {

std::string lower(std::string text) {
    for (char& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool endsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

bool isLevelJson(const std::string& path) {
    return endsWith(lower(path), ".json");
}

void fillLegacyLevel(Content& content) {
    LevelFile& lf = content.levelFile;
    if (lf.valid) return;
    lf = LevelFile{};
    lf.path = content.mapPath;
    lf.name = content.mission.name.empty() ? content.mission.id
                                           : content.mission.name;
    lf.master = static_cast<Side>(content.mission.human);
    lf.campaign = lf.master == Side::Kung ? "kung" : "human";
    lf.number = content.limits.valid ? content.limits.level : 0;
    lf.mapType = (!content.map.tiles.empty() && content.map.tiles[0] == 1)
                      ? MapType::Underground
                      : MapType::Surface;
    const std::string tilesetId = jsonString(content.map.tilesetJson, "id");
    // id набора тайлов — шесть символов: w1land .. w4land. При другой длине
    // проверка индексов [0]/[2] пропускала бы неверный формат.
    if (tilesetId.size() == 6 && tilesetId[0] == 'w' && tilesetId[2] == 'l') {
        const char digit = tilesetId[1];
        if (digit >= '1' && digit <= '4')
            lf.biome = static_cast<Biome>(digit - '0');
    }
    lf.music = jsonInt(content.map.musicJson, "index", 0);
    lf.color = 0;
    lf.startMoney = 0;
    lf.startWood = 0;
    lf.endCondition = "standard";
    lf.end = EndCondition::Standard;
    lf.taskLines = content.mission.briefingLines;
    lf.sourceMap = content.mapPath;
    lf.valid = true;
}

std::string loadGameContent(const std::string& manifestPath,
                            const std::string& path, Content& out,
                            const std::vector<std::string>& mods) {
    // Не оставляем брифинг/метаданные предыдущей миссии, если загрузка
    // следующей карты не перезапишет какое-то поле.
    out.mission = Mission{};
    out.levelFile = LevelFile{};
    if (!isLevelJson(path)) {
        auto r = loadContent(manifestPath, path, mods);
        if (!r) {
            const LoadError& e = r.error();
            std::string text;
            if (!e.category.empty()) text += e.category + ": ";
            if (!e.path.empty()) text += e.path + ": ";
            text += e.message;
            return text;
        }
        out = std::move(*r);
        fillLegacyLevel(out);
        // Для .brmap брифинг берётся из tasks.json внутри loadContent.
        return {};
    }

    // JSON-уровень: сначала карта, затем общий загрузчик содержания с
    // готовой картой (файл .brmap не нужен).
    auto docR = loadLevelJson(path);
    if (!docR) {
        const LoadError& e = docR.error();
        std::string text;
        if (!e.path.empty()) text += e.path + ": ";
        text += e.message;
        return "уровень: " + text;
    }
    MapData map = std::move(docR->map);
    LevelFile meta = std::move(docR->meta);

    auto common = loadContent(manifestPath, path, mods, &map);
    if (!common) {
        const LoadError& e = common.error();
        std::string text;
        if (!e.category.empty()) text += e.category + ": ";
        if (!e.path.empty()) text += e.path + ": ";
        text += e.message;
        return text;
    }
    out = std::move(*common);

    out.levelFile = meta;
    // Имя миссии и брифинг: в JSON-уровне нет ссылки на tasks.json,
    // строки задания уже лежат в task.lines.
    out.mission.name = meta.name;
    out.mission.human = static_cast<int>(meta.master);
    out.mission.id = std::to_string(meta.number);
    out.mission.briefingLines = meta.taskLines;
    // Секция LEVEL из JSON уже разобрана loadContent в out.limits.
    return {};
}

}  // namespace data
}  // namespace br
