// core/level_file — метаданные уровня: реализация.
//
// Зависимости: core/level_file.h.
#include "core/level_file.h"

#include <string>
#include <utility>

#include "core/file_io.h"
#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Строчные ASCII-буквы: campaign в JSON может быть "Human".
std::string lowerAscii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

const json::Value* field(const json::Value& obj, const char* key) {
    return obj.find(key);
}

std::string strField(const json::Value& obj, const char* key,
                     const std::string& fallback = std::string()) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : fallback;
}

int intField(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

struct EndPrefix {
    const char* prefix;
    EndCondition cond;
};

// Условия с параметром через «_»: wave_activation_16, timed_assault_8,
// boss_patch_200. Точные условия (cave_exit, build_7_houses) — отдельно.
constexpr EndPrefix kEndPrefixes[] = {
    {"wave_activation", EndCondition::WaveActivation},
    {"timed_assault", EndCondition::TimedAssault},
    {"boss_patch", EndCondition::BossPatch},
};

// Точное совпадение или префикс + «_» (защита от "my_wave_activation").
bool matchesPrefix(const std::string& text, const char* prefix) {
    const std::string p(prefix);
    if (text == p) return true;   // без параметра
    return text.size() > p.size() &&
           text.compare(0, p.size(), p) == 0 &&
           text[p.size()] == '_';
}

std::string trimAscii(std::string s) {
    std::size_t begin = 0;
    while (begin < s.size() &&
           (s[begin] == ' ' || s[begin] == '\t' || s[begin] == '\r' ||
            s[begin] == '\n'))
        ++begin;
    std::size_t end = s.size();
    while (end > begin &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' ||
            s[end - 1] == '\r' || s[end - 1] == '\n'))
        --end;
    return s.substr(begin, end - begin);
}

// Возвращает false для неизвестного токена. standard и отключённые
// античит-маркеры допустимы, но не выбирают особое условие.
bool parseEndToken(const std::string& token, EndCondition& out) {
    if (token == "standard") {
        out = EndCondition::Standard;
        return true;
    }
    if (token.rfind("anti_tamper_", 0) == 0) {
        out = EndCondition::Standard;
        return true;
    }
    if (token == "cave_exit") {
        out = EndCondition::CaveExit;
        return true;
    }
    if (token == "build_7_houses") {
        out = EndCondition::BuildSevenHouses;
        return true;
    }
    for (const auto& e : kEndPrefixes) {
        if (matchesPrefix(token, e.prefix)) {
            out = e.cond;
            return true;
        }
    }
    return false;
}

}  // namespace

tl::expected<LevelFile, LoadError> loadLevelFileFromJson(
    const json::Value& root, const std::string& path) {
    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                        path, {}, std::move(msg)});
    };

    if (!root.isObject()) return bad(path + ": ожидался объект уровня");
    const std::string schema = strField(root, "schema");
    if (schema != "black-raven.level/1") {
        return tl::unexpected(LoadError{
            LoadError::Code::Unsupported, path, "schema",
            "неизвестная схема «" + schema + "»"});
    }

    LevelFile v;
    v.path = path;
    v.fromJson = true;

    // 1. Идентификация.
    v.campaign = lowerAscii(strField(root, "campaign"));
    if (v.campaign != "human" && v.campaign != "kung")
        return bad(path + ": кампания должна быть human или kung");
    v.number = intField(root, "level", 0);
    if (v.number < 1 || v.number > 99)
        return bad(path + ": номер миссии вне 1..99");

    const json::Value* files = field(root, "files");
    if (!files || !files->isObject()) return bad(path + ": нет объекта files");
    v.sourceMap = strField(*files, "map");
    v.name = fileStemUtf8(v.sourceMap);
    if (v.name.empty()) v.name = "level";

    // 2. Параметры миссии.
    const json::Value* params = field(root, "params");
    if (!params || !params->isObject()) return bad(path + ": нет объекта params");
    const int masterRaw = intField(*params, "MASTER", 0);
    if (masterRaw != 0 && masterRaw != 1)
        return bad(path + ": MASTER должен быть 0 или 1");
    v.master = static_cast<Side>(masterRaw);
    const int biomeRaw = intField(*params, "fsLAND", 1);
    if (biomeRaw < 1 || biomeRaw > 4)
        return bad(path + ": fsLAND вне 1..4");
    v.biome = static_cast<Biome>(biomeRaw);
    v.music = intField(*params, "fsMUS", 0);
    if (v.music < 0 || v.music > 7)
        return bad(path + ": fsMUS вне 0..7");
    v.color = intField(*params, "COLOR", 0);
    v.difficult = intField(*params, "DIFFICULT", 0);
    v.owner = intField(*params, "OWNER", static_cast<int>(v.master));
    v.levMax = intField(*params, "levMAX", 1);
    v.lev1st = intField(*params, "lev1ST", 150);
    v.levDel = intField(*params, "levDEL", 100);
    v.levTyp = intField(*params, "levTYP", 0);
    v.pntX = intField(*params, "pntX", 32);
    v.pntY = intField(*params, "pntY", 31);
    v.pntDel = intField(*params, "pntDEL", 22);
    v.pntTar = intField(*params, "pntTAR", 0);
    v.peonW = intField(*params, "peon_W", 0);
    if (v.levMax < 0 || v.lev1st < 0 || v.levDel < 0)
        return bad(path + ": отрицательные параметры волн ИИ");

    // 3. Старт: ресурсы и тип карты.
    const json::Value* start = field(root, "start");
    if (!start || !start->isObject()) return bad(path + ": нет объекта start");
    v.startMoney = intField(*start, "money", 0);
    v.startWood = intField(*start, "wood", 0);
    if (v.startMoney < 0 || v.startMoney > 999999 ||
        v.startWood < 0 || v.startWood > 999999)
        return bad(path + ": стартовые ресурсы вне 0..999999");
    const int mapTypeRaw =
        intField(*start, "lev_t", intField(*start, "map_type", 0));
    if (mapTypeRaw != 0 && mapTypeRaw != 1)
        return bad(path + ": lev_t должен быть 0 или 1");
    v.mapType = static_cast<MapType>(mapTypeRaw);
    if (const json::Value* known = field(*start, "known_spells")) {
        if (!known->isObject())
            return bad(path + ": start.known_spells должен быть объектом");
        const int cleric = intField(*known, "cleric", 0);
        const int wizard = intField(*known, "wizard", 0);
        if (cleric < 0 || cleric > 3 || wizard < 0 || wizard > 3)
            return bad(path + ": start.known_spells вне 0..3");
        v.knownCleric = cleric;
        v.knownWizard = wizard;
    }

    // 4. Задание и условие конца.
    if (const json::Value* task = field(root, "task")) {
        const json::Value* lines = field(*task, "lines");
        if (lines && lines->isArray())
            for (const json::Value& line : lines->items())
                v.taskLines.push_back(line.asString());
    }
    if (const json::Value* logic = field(root, "logic")) {
        v.endCondition = strField(*logic, "end_condition", "standard");
        const json::Value* patterns = field(*logic, "patterns");
        if (patterns && patterns->isArray())
            for (const json::Value& p : patterns->items())
                v.patterns.push_back(p.asString());
    }
    v.end = parseEndCondition(v.endCondition);

    v.valid = true;
    return v;
}

tl::expected<LevelFile, LoadError> loadLevelFile(
    const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    return loadLevelFileFromJson(*loaded, path);
}


EndCondition parseEndCondition(const std::string& text) {
    if (text.empty()) return EndCondition::Standard;
    EndCondition result = EndCondition::Standard;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t plus = text.find('+', start);
        const std::size_t end =
            plus == std::string::npos ? text.size() : plus;
        const std::string token =
            trimAscii(text.substr(start, end - start));
        EndCondition part = EndCondition::Standard;
        if (token.empty() || !parseEndToken(token, part))
            return EndCondition::Standard;
        const bool baseOrIgnored =
            token == "standard" || token.rfind("anti_tamper_", 0) == 0;
        if (!baseOrIgnored) {
            if (result != EndCondition::Standard && result != part)
                return EndCondition::Standard;
            result = part;
        }
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    return result;
}

const char* endConditionName(EndCondition value) {
    switch (value) {
        case EndCondition::CaveExit: return "cave_exit";
        case EndCondition::BuildSevenHouses: return "build_7_houses";
        case EndCondition::WaveActivation: return "wave_activation";
        case EndCondition::TimedAssault: return "timed_assault";
        case EndCondition::BossPatch: return "boss_patch";
        default: return "standard";
    }
}

}  // namespace br
