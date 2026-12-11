// core/content — загрузка содержания: реализация.
//
// Подробное описание — в core/content.h.
//
// Зависимости: модули ядра, читающие форматы.
#include "core/content.h"

#include "core/file_io.h"
#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Ищет data/missions/<stem>.json по приоритету модов, затем в корне
// манифеста. Это не зависит от того, подменил ли мод весь каталог data.
std::string findMissionPath(const AssetManifest& manifest,
                            const std::string& stem) {
    // "<missions_dir>/<stem>.json" всегда безопасен: stem — имя файла
    // без разделителей (fileStemUtf8). Правила обхода модов — общие
    // с resolveRelativeAsset.
    return resolveRelativeAsset(manifest,
                                manifest.missionsDir + "/" + stem + ".json");
}

// Обязательные ассеты: без них игра не запустится.
const char* const kRequired[] = {
    "terrain", "units_sprites", "units_rules", "buildings", "tech",
    "resources", "spells",
    // Читаются loadContent без проверки на пустой путь — их отсутствие
    // даёт фатальную ошибку загрузки, поэтому проверяем заранее.
    "tiles_semantics", "tasks", "sounds", "effects", "corpses",
};

// Имя ассета набора тайлов по идентификатору из карты.
// В оригинале идентификаторы w1land..w4land соответствуют файлам w1..w4spr.dat.
const char* tilesetAsset(const std::string& id) {
    if (id == "w1land") return "tileset_w1";
    if (id == "w2land") return "tileset_w2";
    if (id == "w3land") return "tileset_w3";
    if (id == "w4land") return "tileset_w4";
    return nullptr;
}

// Имя цветного атласа того же набора (PNG из W?LAND.bmp).
const char* tilesetColorAsset(const std::string& id) {
    if (id == "w1land") return "tileset_w1_color";
    if (id == "w2land") return "tileset_w2_color";
    if (id == "w3land") return "tileset_w3_color";
    if (id == "w4land") return "tileset_w4_color";
    return nullptr;
}

// Читает roles из tiles_semantics.json (лес, центр шахты, частокол, выход).
tl::expected<TileRoles, LoadError> loadTileRoles(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    const json::Value* roles = root.find("roles");
    if (!roles) return TileRoles{};
    if (!roles->isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "roles",
                                        "roles должен быть объектом"});
    }

    TileRoles out;
    auto readList = [&](const json::Value& obj, const char* key,
                        std::vector<int>& dst)
        -> tl::expected<void, LoadError> {
        const json::Value* list = obj.find(key);
        if (!list) return {};
        if (!list->isArray()) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, key,
                std::string("roles.") + key + " должен быть массивом"});
        }
        dst.clear();
        for (const json::Value& v : list->items()) {
            int tile = -1;
            if (v.type != json::Value::Type::Number) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, key,
                    std::string("roles.") + key + ": ожидалось число"});
            }
            if (!json::intInRange(v, 0, kTileCount - 1, tile)) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, key,
                    std::string("roles.") + key + ": тайл вне 0.." +
                        std::to_string(kTileCount - 1)});
            }
            dst.push_back(tile);
        }
        return {};
    };

    if (auto e = readList(*roles, "forest", out.forest); !e)
        return tl::unexpected(e.error());
    if (auto e = readList(*roles, "mine_center", out.mineCenter); !e)
        return tl::unexpected(e.error());
    if (auto e = readList(*roles, "wall", out.wall); !e)
        return tl::unexpected(e.error());
    if (auto e = readList(*roles, "cave_exit", out.caveExit); !e)
        return tl::unexpected(e.error());
    return out;
}

}  // namespace

std::vector<std::string> checkContentAssets(const AssetManifest& manifest) {
    std::vector<std::string> names;
    for (const char* n : kRequired) names.emplace_back(n);
    return missingAssets(manifest, names);
}

tl::expected<Content, LoadError> loadContent(
    const std::string& manifestPath, const std::string& mapPath,
    const std::vector<std::string>& modsOverride,
    const MapData* preparedMap) {
    Content out;

    // Хелперы для единообразной упаковки ошибок:
    //   fromErr — для migrated expected-загрузчиков;
    //   fromStr — для string-based (до полной миграции primitives).
    auto fromErr = [](LoadError e, const char* category)
        -> tl::unexpected<LoadError> {
        if (e.category.empty()) e.category = category;
        return tl::unexpected(std::move(e));
    };
    auto fromStr = [](std::string msg, const std::string& path,
                      const char* category) -> tl::unexpected<LoadError> {
        // primitive-загрузчики часто уже добавили "<path>: " к тексту
        // (json::parseFile). Путь теперь хранится в LoadError.path —
        // снимаем дубль, иначе обёртка печатает путь дважды.
        if (!path.empty()) {
            const std::string prefix = path + ": ";
            if (msg.compare(0, prefix.size(), prefix) == 0)
                msg = msg.substr(prefix.size());
        }
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        {}, std::move(msg), category});
    };

    // 1. Манифест.
    auto manifestR = loadManifest(manifestPath);
    if (!manifestR) return fromErr(manifestR.error(), "манифест");
    out.manifest = std::move(*manifestR);
    if (!modsOverride.empty()) out.manifest.mods = modsOverride;

    // Включённый мод без каталога — не ошибка, но сказать об этом надо:
    // иначе непонятно, почему мод «не работает».
    out.warnings.clear();
    for (const std::string& id : out.manifest.mods) {
        // modsOverride приходит из ключа --mods и не проходит проверку
        // манифеста; небезопасный id не должен даже участвовать в
        // проверке существования каталога.
        if (!safeModId(id)) {
            out.warnings.push_back("недопустимый id мода: " + id);
            continue;
        }
        const std::string dir = out.manifest.modsDir + "/" + id;
        if (!fileExistsUtf8(dir))
            out.warnings.push_back("мод не найден: " + dir);
    }

    // 2. Наличие обязательных файлов.
    const std::vector<std::string> missing = checkContentAssets(out.manifest);
    if (!missing.empty()) {
        std::string text = "не хватает ассетов:";
        for (const std::string& m : missing) text += "\n  " + m;
        return fromStr(std::move(text), manifestPath, "манифест");
    }

    // Карта: если путь не задан явно, имя map_default должно быть
    // в манифесте. Если оно есть, но файла нет — loadMap ниже сообщит
    // об этом с конкретным путём.
    if (mapPath.empty() && out.manifest.find("map_default") == nullptr)
        return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                        manifestPath, "map_default",
                                        "нет ассета map_default",
                                        "манифест"});

    // 3. Местность.
    {
        const std::string p = resolveAsset(out.manifest, "terrain");
        auto r = loadTerrain(p);
        if (!r) return fromErr(r.error(), "местность");
        out.terrain = std::move(*r);
    }

    // 4. Правила.
    {
        std::string e = loadRules(out.manifest, out.rules);
        if (!e.empty()) return fromStr(std::move(e), {}, "правила");
    }

    // 4в. Роли тайлов (лес/шахта) — из tiles_semantics.json.
    {
        const std::string p = resolveAsset(out.manifest, "tiles_semantics");
        auto r = loadTileRoles(p);
        if (!r) return fromErr(r.error(), "роли тайлов");
        out.tileRoles = std::move(*r);
    }

    // 5. Ресурсы.
    {
        const std::string p = resolveAsset(out.manifest, "resources");
        auto r = loadResources(p);
        if (!r) return fromErr(r.error(), "ресурсы");
        out.resources = std::move(*r);
    }

    // 6. Карта: путь из аргумента или по умолчанию. Для JSON-уровня карта
    // уже собрана загрузчиком data/level_json — файл не перечитываем.
    out.mapPath = mapPath.empty() ? resolveAsset(out.manifest, "map_default")
                                  : mapPath;
    if (preparedMap) {
        out.map = *preparedMap;
    } else {
        std::string e = loadMap(out.mapPath, out.map);
        if (!e.empty()) return fromStr(std::move(e), out.mapPath, "карта");
    }

    // Пределы миссии из секции LEVEL (может отсутствовать — тогда нули).
    {
        const std::string limErr =
            loadLevelLimits(out.map.levelJson, out.limits);
        if (!limErr.empty())
            out.warnings.push_back("лимиты миссии: " + limErr);
    }

    // Блоки зданий собираем один раз: дальше их использует и симуляция,
    // и отрисовка, а карта во время игры не меняется.
    out.buildings = collectBuildings(out.map, &out.buildingMask);

    // Тексты заданий (брифинги) — из tasks/tasks.json.
    {
        const std::string p = resolveAsset(out.manifest, "tasks");
        auto r = loadTasks(p);
        if (!r) return fromErr(r.error(), "задания");
        out.tasks = std::move(*r);
    }

    // Миссия: внешний файл data/missions/<id>.json, иначе — из секций карты.
    {
        const std::string stem = fileStemUtf8(out.mapPath);
        const std::string missionPath = findMissionPath(out.manifest, stem);
        out.mission.id = stem;
        if (fileExistsUtf8(missionPath)) {
            std::string e = loadMission(missionPath, out.mission);
            if (!e.empty())
                return fromStr(std::move(e), missionPath, "миссия");
        } else {
            out.mission.name = jsonString(out.map.missionJson, "name");
            out.mission.human = jsonInt(out.map.missionJson, "human", 0);
            out.mission.zones = out.map.zones;
            out.mission.triggers = out.map.triggers;
        }
        // Файл миссии замещает зоны и триггеры карты.
        if (!out.mission.zones.empty()) out.map.zones = out.mission.zones;
        if (!out.mission.triggers.empty())
            out.map.triggers = out.mission.triggers;
        if (out.mission.name.empty()) out.mission.name = stem;
        // Строки брифинга по id из tasks.json.
        if (!out.mission.briefing.empty())
            if (const TaskText* t = out.tasks.find(out.mission.briefing))
                out.mission.briefingLines = t->lines;
    }

    // 7. Набор тайлов — номер берётся из раздела карты.
    out.tilesetId = jsonString(out.map.tilesetJson, "id");
    const char* asset = tilesetAsset(out.tilesetId);
    if (!asset)
        return tl::unexpected(LoadError{
            LoadError::Code::InvalidData, out.mapPath, "tileset",
            "неизвестный набор тайлов " + out.tilesetId, "карта"});
    out.tilesetPath = resolveAsset(out.manifest, asset);
    {
        std::string e = loadTileset(out.tilesetPath, out.tiles);
        if (!e.empty())
            return fromStr(std::move(e), out.tilesetPath, "тайлы");
    }

    // Цветной атлас того же набора — необязательный: если файла нет,
    // остаётся обычная раскраска по terrain.json.
    out.tilesetColorPath.clear();
    if (const char* colorAsset = tilesetColorAsset(out.tilesetId)) {
        const std::string colorPath = resolveAsset(out.manifest, colorAsset);
        if (!colorPath.empty() && assetExists(colorPath))
            out.tilesetColorPath = colorPath;
    }

    // Таблица координат тайлов в исходном листе 256x576.
    out.tileRectsPath = resolveAsset(out.manifest, "tile_rects");
    if (!out.tileRectsPath.empty() && assetExists(out.tileRectsPath)) {
        std::string e =
            loadTileRects(out.tileRectsPath, out.tilesetId, out.tileRects);
        if (!e.empty())
            return fromStr(std::move(e), out.tileRectsPath,
                           "координаты тайлов");
    }

    // Меню юнитов: тип -> список кнопок.
    const std::string menuPath = resolveAsset(out.manifest, "unit_menu");
    if (!menuPath.empty() && assetExists(menuPath)) {
        auto r = loadUnitMenu(menuPath);
        if (!r) return fromErr(r.error(), "меню юнитов");
        out.unitMenu = std::move(*r);
    }

    // Меню зданий: ключ -> последовательность кнопок.
    const std::string bmenuPath = resolveAsset(out.manifest, "building_menu");
    if (!bmenuPath.empty() && assetExists(bmenuPath)) {
        auto r = loadBuildingMenus(bmenuPath);
        if (!r) return fromErr(r.error(), "меню зданий");
        out.buildingMenus = std::move(*r);
    }

    // Рамки зданий: центр -> 3x3/2x2 цветных тайла. Если набора нет
    // (подземелья W3), список остаётся пустым — рисуем общими тайлами.
    if (const std::string framesPath =
            resolveAsset(out.manifest, "building_frames");
        !framesPath.empty() && assetExists(framesPath)) {
        std::string e =
            loadBuildingFrames(framesPath, out.tilesetId, out.buildingFrames);
        if (!e.empty())
            return fromStr(std::move(e), framesPath, "рамки зданий");
    }

    // 8. Остальные данные: исследования, звуки, эффекты, заклинания,
    //    трупы и каталог юнитов (цветные PNG; .dat-листы не читаем).
    {
        const std::string p = resolveAsset(out.manifest, "tech");
        auto r = loadTech(p);
        if (!r) return fromErr(r.error(), "исследования");
        out.tech = std::move(*r);
    }

    {
        const std::string p = resolveAsset(out.manifest, "sounds");
        auto r = loadSounds(p);
        if (!r) return fromErr(r.error(), "звуки");
        out.sounds = std::move(*r);
    }

    {
        const std::string p = resolveAsset(out.manifest, "effects");
        auto r = loadEffects(p);
        if (!r) return fromErr(r.error(), "эффекты");
        out.effects = std::move(*r);
    }

    {
        const std::string p = resolveAsset(out.manifest, "spells");
        auto r = loadSpells(p);
        if (!r) return fromErr(r.error(), "заклинания");
        out.spells = std::move(*r);
    }

    {
        const std::string p = resolveAsset(out.manifest, "corpses");
        auto r = loadCorpses(p);
        if (!r) return fromErr(r.error(), "трупы");
        out.corpses = std::move(*r);
    }

    {
        const std::string p = resolveAsset(out.manifest, "units_sprites");
        auto r = loadUnitCatalog(p);
        if (!r) return fromErr(r.error(), "каталог юнитов");
        out.catalog = std::move(*r);
    }
    // Цветные PNG юнитов обязательны; чёрно-белые .dat-листы не читаем.

    return out;
}

std::string loadContent(const std::string& manifestPath,
                        const std::string& mapPath, Content& out,
                        const std::vector<std::string>& modsOverride,
                        const MapData* preparedMap) {
    auto r = loadContent(manifestPath, mapPath, modsOverride, preparedMap);
    if (!r) {
        const LoadError& e = r.error();
        std::string text;
        if (!e.category.empty()) text += e.category + ": ";
        if (!e.path.empty()) text += e.path + ": ";
        text += e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*r);
    return {};
}

}  // namespace br
