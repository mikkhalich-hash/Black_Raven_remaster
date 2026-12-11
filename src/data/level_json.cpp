// data/level_json — загрузчик уровней из JSON реверс-инжиниринга.
//
// Формат: out/levels/level_<campaign>_<NN>.json (см. docs/chapters/03).
// В JSON уже лежат карта (tiles), стартовые юниты (units), параметры миссии
// (params), задание (task) и условие конца (logic). Загрузчик собирает из
// этого MapData для ядра и LevelFile для игры.
//
// Ключевые правила:
//   * tiles[y][x] — 64 строки по 64 тайла; tiles[0] — map_type, не тайл;
//   * owner юнита АБСОЛЮТНЫЙ (0 люди, 1 кунги, 2 нейтралы), MASTER — сторона
//     игрока, а не признак «перевернуть владельцев»;
//   * в подземельях зданий нет: диапазон 79..112 — графика стен;
//   * запас шахт берётся из map.objects[].gold_units (datMIN).
//
// Зависимости: core/json.h, core/map.h, core/level_file.h.
#include "data/level_json.h"

#include "core/file_io.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>

#include "core/json.h"
#include "core/unit_limits.h"

namespace br {
namespace data {

namespace {

const json::Value* field(const json::Value& obj, const char* key) {
    return obj.find(key);
}

int intField(const json::Value& obj, const char* key, int fallback = 0) {
    const json::Value* v = field(obj, key);
    return v ? v->asInt(fallback) : fallback;
}

std::string strField(const json::Value& obj, const char* key,
                     const std::string& fallback = {}) {
    const json::Value* v = field(obj, key);
    return v ? v->asString(fallback) : fallback;
}


std::string lower(std::string text) {
    for (char& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// Строка вида "000600" (6 цифр) — как BCD-массив .brmap.
std::vector<int> digits(int value) {
    std::vector<int> out(6, 0);
    for (int i = 5; i >= 0 && value > 0; --i) {
        out[std::size_t(i)] = value % 10;
        value /= 10;
    }
    return out;
}

json::Value jstr(const std::string& text) {
    json::Value v;
    v.type = json::Value::Type::String;
    v.str = text;
    return v;
}

json::Value jarr() {
    json::Value v;
    v.type = json::Value::Type::Array;
    return v;
}

json::Value jobj() {
    json::Value v;
    v.type = json::Value::Type::Object;
    return v;
}

// Маленькие конструкторы значений: у json::Value агрегатная структура,
// поэтому фабрики держим рядом и не раздуваем каждое место сборки.
json::Value jnum(double value) {
    json::Value v;
    v.type = json::Value::Type::Number;
    v.num = value;
    return v;
}

// Строит описание стороны для MISSION (совместимо с loadMission).
json::Value playersJson(const std::set<int>& sides, int master) {
    json::Value list = jarr();
    const char* names[3] = {"humans", "kungi", "neutral"};
    for (auto it = sides.begin(); it != sides.end(); ++it) {
        const int side = *it;
        if (side < 0 || side > 2) continue;
        json::Value p = jobj();
        p.obj.push_back({"id", jnum(side)});
        p.obj.push_back({"side", jstr(names[side])});
        const char* control = (side == master) ? "human"
                              : (side == 2 ? "neutral" : "ai");
        p.obj.push_back({"control", jstr(control)});
        list.arr.push_back(std::move(p));
    }
    return list;
}



const char* biomeName(int biome) {
    switch (biome) {
        case 2: return "Равнины";
        case 3: return "Пустыня";
        case 4: return "Зима";
        default: return "Лес";
    }
}

}  // namespace

std::string loadLevelJson(const std::string& path, MapData& map, LevelFile& meta) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return path + ": " + err;
    if (!root.isObject()) return path + ": ожидался объект уровня";

    // 1. Схема и идентификация.
    const std::string schema = strField(root, "schema");
    if (schema != "black-raven.level/1")
        return path + ": неизвестная схема «" + schema + "»";
    meta = LevelFile{};
    meta.valid = false;
    meta.fromJson = true;
    meta.path = path;
    meta.campaign = lower(strField(root, "campaign"));
    meta.number = intField(root, "level", 0);
    if (meta.campaign != "human" && meta.campaign != "kung")
        return path + ": кампания должна быть human или kung";
    if (meta.number < 1 || meta.number > 99)
        return path + ": номер миссии вне 1..99";

    const json::Value* files = field(root, "files");
    if (!files || !files->isObject()) return path + ": нет объекта files";
    meta.sourceMap = strField(*files, "map");
    meta.name = fileStemUtf8(meta.sourceMap);
    if (meta.name.empty()) meta.name = "level";

    // 2. Параметры миссии.
    const json::Value* params = field(root, "params");
    if (!params || !params->isObject()) return path + ": нет объекта params";
    const int masterRaw = intField(*params, "MASTER", 0);
    if (masterRaw != 0 && masterRaw != 1)
        return path + ": MASTER должен быть 0 или 1";
    meta.master = static_cast<Side>(masterRaw);
    const int biomeRaw = intField(*params, "fsLAND", 1);
    if (biomeRaw < 1 || biomeRaw > 4)
        return path + ": fsLAND вне 1..4";
    meta.biome = static_cast<Biome>(biomeRaw);
    meta.music = intField(*params, "fsMUS", 0);
    if (meta.music < 0 || meta.music > 7)
        return path + ": fsMUS вне 0..7";
    meta.color = intField(*params, "COLOR", 0);
    meta.difficult = intField(*params, "DIFFICULT", 0);
    meta.owner = intField(*params, "OWNER", static_cast<int>(meta.master));
    meta.levMax = intField(*params, "levMAX", 1);
    meta.lev1st = intField(*params, "lev1ST", 150);
    meta.levDel = intField(*params, "levDEL", 100);
    meta.levTyp = intField(*params, "levTYP", 0);
    meta.pntX = intField(*params, "pntX", 32);
    meta.pntY = intField(*params, "pntY", 31);
    meta.pntDel = intField(*params, "pntDEL", 22);
    meta.pntTar = intField(*params, "pntTAR", 0);
    meta.peonW = intField(*params, "peon_W", 0);
    if (meta.levMax < 0 || meta.lev1st < 0 || meta.levDel < 0)
        return path + ": отрицательные параметры волн ИИ";

    // 3. Старт: ресурсы и тип карты.
    const json::Value* start = field(root, "start");
    if (!start || !start->isObject()) return path + ": нет объекта start";
    meta.startMoney = intField(*start, "money", 0);
    meta.startWood = intField(*start, "wood", 0);
    if (meta.startMoney < 0 || meta.startMoney > 999999 ||
        meta.startWood < 0 || meta.startWood > 999999)
        return path + ": стартовые ресурсы вне 0..999999";
    const int mapTypeRaw =
        intField(*start, "lev_t", intField(*start, "map_type", 0));
    if (mapTypeRaw != 0 && mapTypeRaw != 1)
        return path + ": lev_t должен быть 0 или 1";
    meta.mapType = static_cast<MapType>(mapTypeRaw);

    // 4. Карта.
    const json::Value* m = field(root, "map");
    if (!m || !m->isObject()) return path + ": нет объекта map";
    const int width = intField(*m, "width", 64);
    const int height = intField(*m, "height", 64);
    if (width < 8 || width > 256 || height < 8 || height > 256)
        return path + ": размер карты вне 8..256";
    if (intField(*m, "map_type", static_cast<int>(meta.mapType)) !=
        static_cast<int>(meta.mapType))
        return path + ": map.map_type и start.lev_t расходятся";

    const json::Value* tiles = field(*m, "tiles");
    if (!tiles || !tiles->isArray() || int(tiles->items().size()) != height)
        return path + ": tiles должен быть массивом из height строк";
    map = MapData{};
    map.version = 4;
    map.width = std::uint16_t(width);
    map.height = std::uint16_t(height);
    map.tileSize = 16;
    map.tiles.resize(std::size_t(width) * std::size_t(height));

    std::set<int> sides;
    for (int y = 0; y < height; ++y) {
        const json::Value& row = tiles->items()[std::size_t(y)];
        if (!row.isArray() || int(row.items().size()) != width)
            return path + ": строка tiles[" + std::to_string(y) +
                   "] не из " + std::to_string(width) + " тайлов";
        for (int x = 0; x < width; ++x) {
            const int v = row.items()[std::size_t(x)].asInt(-1);
            if (v < 0 || v > 65535)
                return path + ": тайл (" + std::to_string(x) + "," +
                       std::to_string(y) + ") вне 0..65535";
            map.tiles[std::size_t(y) * width + x] = std::uint16_t(v);
        }
    }
    // Первый байт — тип карты; он обязан совпадать с lev_t.
    if (!map.tiles.empty() &&
        int(map.tiles[0]) != static_cast<int>(meta.mapType))
        return path + ": tiles[0] не равен lev_t";
    meta.mapType = static_cast<MapType>(map.tiles.empty() ? 0 : map.tiles[0]);

    // 5. Стартовые юниты.
    const json::Value* units = field(root, "units");
    if (!units || !units->isArray()) return path + ": нет массива units";
    map.units.reserve(units->items().size());
    for (const json::Value& u : units->items()) {
        if (!u.isObject()) return path + ": элемент units не объект";
        UnitRecord rec;
        // side_raw — поле конвертера; side — имя из мастер-документа.
        // Владелец абсолютный (раса), XOR с MASTER здесь не применяется.
        // Диапазоны проверяет json::intInRange до сужения до uint8_t: иначе,
        // например, "x": 260 превратился бы в 4 и прошёл проверку поля как
        // другой юнит.
        int owner = -1;
        if (!json::intInRange(u, "side_raw", 0, 2, owner) &&
            !json::intInRange(u, "side", 0, 2, owner))
            return path + ": side_raw юнита вне 0..2";
        int type = -1;
        if (!json::intInRange(u, "type", 0, kMaxUnitTypeId, type))
            return path + ": тип юнита вне 0.." + std::to_string(kMaxUnitTypeId);
        int ux = -1;
        int uy = -1;
        if (!json::intInRange(u, "x", 1, width - 1, ux) ||
            !json::intInRange(u, "y", 1, height - 1, uy))
            return path + ": юнит вне игрового поля";
        rec.owner = std::uint8_t(owner);
        rec.type = std::uint8_t(type);
        rec.x = std::uint8_t(ux);
        rec.y = std::uint8_t(uy);
        rec.level = 0;
        rec.direction = 0;
        sides.insert(rec.owner);
        map.units.push_back(rec);
    }
    if (sides.empty()) sides.insert(static_cast<int>(meta.master));
    if (sides.find(static_cast<int>(meta.master)) == sides.end()) sides.insert(static_cast<int>(meta.master));
    map.players = std::uint8_t(std::max<std::size_t>(2, sides.size()));

    // 6. Шахты: запас золота (datMIN). Только поверхность.
    if (const json::Value* objects = field(*m, "objects");
        objects && objects->isArray() && meta.mapType == MapType::Surface) {
        for (const json::Value& o : objects->items()) {
            if (lower(strField(o, "kind")) != "mine") continue;
            MineStock stock;
            // Запас ходок проверяем сразу: отрицательный сделал бы шахту
            // пустой с первого же тика.
            if (!json::intInRange(o, "x", 1, width - 1, stock.x) ||
                !json::intInRange(o, "y", 1, height - 1, stock.y))
                continue;
            if (!json::intInRange(o, "gold_units", 0, 100000, stock.trips))
                stock.trips = 100;
            map.mineStocks.push_back(stock);
        }
    }

    // 7. Задание и условие конца.
    if (const json::Value* task = field(root, "task")) {
        if (const json::Value* lines = field(*task, "lines"); lines && lines->isArray())
            for (const json::Value& line : lines->items())
                meta.taskLines.push_back(line.asString());
    }
    if (const json::Value* logic = field(root, "logic")) {
        meta.endCondition = strField(*logic, "end_condition", "standard");
        if (const json::Value* patterns = field(*logic, "patterns");
            patterns && patterns->isArray())
            for (const json::Value& p : patterns->items())
                meta.patterns.push_back(p.asString());
    }
    meta.end = parseEndCondition(meta.endCondition);

    // 8. Синтез секций карты: миссия, музыка, набор тайлов, лимиты.
    {
        json::Value mission(json::Value::Type::Object);
        mission.obj.push_back({"name", jstr(meta.name)});
        mission.obj.push_back({"source", jstr(meta.sourceMap)});
        mission.obj.push_back({"human", jnum(static_cast<int>(meta.master))});
        mission.obj.push_back({"players", playersJson(sides, static_cast<int>(meta.master))});
        mission.obj.push_back({"victory", jarr()});
        json::Value briefing(json::Value::Type::Array);
        for (const std::string& line : meta.taskLines)
            briefing.arr.push_back(jstr(line));
        mission.obj.push_back({"briefing", std::move(briefing)});
        json::Value startObj(json::Value::Type::Object);
        json::Value money(json::Value::Type::Array);
        json::Value wood(json::Value::Type::Array);
        for (int d : digits(meta.startMoney)) money.arr.push_back(jnum(d));
        for (int d : digits(meta.startWood)) wood.arr.push_back(jnum(d));
        startObj.obj.push_back({"money", std::move(money)});
        startObj.obj.push_back({"wood", std::move(wood)});
        mission.obj.push_back({"start", std::move(startObj)});
        mission.obj.push_back({"level", jnum(meta.number)});
        mission.obj.push_back({"campaign", jstr(meta.campaign)});
        mission.obj.push_back({"end_condition", jstr(meta.endCondition)});
        mission.obj.push_back({"biome", jnum(static_cast<int>(meta.biome))});
        mission.obj.push_back({"music", jnum(meta.music)});
        mission.obj.push_back({"lev_t", jnum(static_cast<int>(meta.mapType))});
        map.missionJson = json::dump(mission);
    }
    {
        json::Value music(json::Value::Type::Object);
        music.obj.push_back({"mode", jstr("auto")});
        music.obj.push_back({"index", jnum(meta.music)});
        music.obj.push_back({"volume", jnum(100)});
        map.musicJson = json::dump(music);
    }
    {
        const std::string id = "w" + std::to_string(static_cast<int>(meta.biome)) + "land";
        json::Value ts(json::Value::Type::Object);
        ts.obj.push_back({"id", jstr(id)});
        ts.obj.push_back({"name", jstr(biomeName(static_cast<int>(meta.biome)))});
        ts.obj.push_back({"file", jstr("tilesets/" + id + ".png")});
        ts.obj.push_back({"tile_size", jnum(16)});
        ts.obj.push_back({"tiles", jnum(385)});
        map.tilesetJson = json::dump(ts);
    }
    {
        // Секция LEVEL: лимиты стороны, точка сбора, пустые счётчики конца.
        json::Value sidesObj(json::Value::Type::Object);
        auto add = [&](const char* key, int value) {
            sidesObj.obj.push_back({key, jnum(value)});
        };
        add("hTOWER", intField(*params, "hTOWER", 1));
        add("hARC", intField(*params, "hARC", 0));
        add("hHORSE", intField(*params, "hHORSE", 0));
        add("hSHILD", intField(*params, "hSHILD", 0));
        add("hBLADE", intField(*params, "hBLADE", 0));
        add("hmaxC", intField(*params, "hmaxC", 0));
        add("hmaxW", intField(*params, "hmaxW", 0));
        add("hmaxB1", intField(*params, "hmaxB1", 0));
        add("hmaxB2", intField(*params, "hmaxB2", 0));
        add("hWALL", intField(*params, "hWALL", 0));
        add("kTOWER", intField(*params, "kTOWER", 1));
        add("kARC", intField(*params, "kARC", 0));
        add("kHORSE", intField(*params, "kHORSE", 0));
        add("kSHILD", intField(*params, "kSHILD", 0));
        add("kBLADE", intField(*params, "kBLADE", 0));
        add("kmaxC", intField(*params, "kmaxC", 0));
        add("kmaxW", intField(*params, "kmaxW", 0));
        // [АРХИТЕКТУРНАЯ ПРЕДПОСЫЛКА / ОТСТУПЛЕНИЕ ОТ ОРИГИНАЛА]
        // В оригинале лимиты зданий задавались одним набором hmaxB1/hmaxB2/hWALL
        // для активной стороны. JSON ремастера поддерживает раздельные поля кунгов
        // kmaxB1/kmaxB2/kWALL; сначала читаем их, затем откатываемся к общим h*.
        add("kmaxB1", intField(*params, "kmaxB1", intField(*params, "hmaxB1", 0)));
        add("kmaxB2", intField(*params, "kmaxB2", intField(*params, "hmaxB2", 0)));
        add("kWALL", intField(*params, "kWALL", intField(*params, "hWALL", 0)));
        add("levMAX", intField(*params, "levMAX", 1));
        add("levDEL", intField(*params, "levDEL", 100));
        add("lev1ST", intField(*params, "lev1ST", 150));
        add("levTYP", intField(*params, "levTYP", 0));
        add("COLOR", meta.color);
        add("LEVEL", meta.number);
        add("MASTER", intField(*params, "MASTER", 0));
        add("pntTAR", intField(*params, "pntTAR", 0));
        add("peon_W", intField(*params, "peon_W", 0));
        add("onPAUS", intField(*params, "onPAUS", 0));

        json::Value level(json::Value::Type::Object);
        level.obj.push_back({"sides", std::move(sidesObj)});
        json::Value rally(json::Value::Type::Object);
        rally.obj.push_back({"pntX", jnum(intField(*params, "pntX", 32))});
        rally.obj.push_back({"pntY", jnum(intField(*params, "pntY", 31))});
        rally.obj.push_back({"pntDEL", jnum(intField(*params, "pntDEL", 22))});
        level.obj.push_back({"rally", std::move(rally)});
        level.obj.push_back({"end", jobj()});
        map.levelJson = json::dump(level);
    }

    meta.valid = true;
    return {};
}

std::string scanLevels(const std::string& dir, std::vector<LevelFile>& out) {
    out.clear();
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return "каталог уровней не найден: " + dir;
    std::vector<std::filesystem::path> paths;
    // directory_iterator сообщает об ошибке через ec, а не исключением.
    // Без этой проверки каталог, который не удалось перечислить (права,
    // сбой ввода-вывода), давал бы «успех» с пустым списком миссий — меню
    // выглядело бы как «уровни не установлены».
    std::filesystem::directory_iterator it(dir, ec);
    if (ec)
        return "каталог уровней не читается: " + dir + " (" + ec.message() +
               ")";
    for (; it != std::filesystem::directory_iterator(); ++it) {
        const std::filesystem::directory_entry& entry = *it;
        std::error_code fileEc;
        if (!entry.is_regular_file(fileEc) || fileEc) continue;
        if (lower(entry.path().extension().string()) != ".json") continue;
        paths.push_back(entry.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        MapData scratch;
        LevelFile meta;
        const std::string err = loadLevelJson(p.string(), scratch, meta);
        if (err.empty() && meta.valid) out.push_back(meta);
    }
    std::sort(out.begin(), out.end(), [](const LevelFile& a, const LevelFile& b) {
        if (a.campaign != b.campaign) return a.campaign < b.campaign;
        return a.number < b.number;
    });
    return {};
}

std::string scanLevels(const AssetManifest& manifest,
                       std::vector<LevelFile>& out) {
    out.clear();
    const std::vector<std::string> dirs =
        resolveAssetDirs(manifest, "levels");
    if (dirs.empty()) return "каталог уровней не найден";

    std::string firstErr;
    for (const std::string& dir : dirs) {
        std::vector<LevelFile> batch;
        const std::string dirErr = scanLevels(dir, batch);
        if (!dirErr.empty()) {
            // Ошибку одного каталога не глотаем: если из остальных ничего не
            // нашлось, вызывающий должен увидеть причину, а не пустой список.
            if (firstErr.empty()) firstErr = dirErr;
            continue;
        }
        for (LevelFile& lf : batch) {
            bool replaced = false;
            for (LevelFile& existing : out) {
                if (existing.campaign == lf.campaign &&
                    existing.number == lf.number) {
                    existing = std::move(lf);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) out.push_back(std::move(lf));
        }
    }
    std::sort(out.begin(), out.end(),
              [](const LevelFile& a, const LevelFile& b) {
                  if (a.campaign != b.campaign)
                      return a.campaign < b.campaign;
                  return a.number < b.number;
              });
    if (out.empty() && !firstErr.empty()) return firstErr;
    return {};
}

std::string levelPath(const std::string& dir, const std::string& campaign,
                      int number) {
    char numBuf[16];
    std::snprintf(numBuf, sizeof(numBuf), "%02d", number);
    const std::string name =
        "level_" + campaign + "_" + std::string(numBuf) + ".json";
    return (std::filesystem::path(dir) / name).string();
}

std::string levelPath(const AssetManifest& manifest,
                      const std::string& campaign, int number) {
    char numBuf[16];
    std::snprintf(numBuf, sizeof(numBuf), "%02d", number);
    const std::string name =
        "level_" + campaign + "_" + std::string(numBuf) + ".json";
    return resolveRelativeAsset(manifest, std::string("levels/") + name);
}

}  // namespace data
}  // namespace br
