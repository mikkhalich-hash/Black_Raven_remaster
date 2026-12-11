// core/content — загрузка содержания: реализация.
//
// Подробное описание — в core/content.h.
//
// Зависимости: модули ядра, читающие форматы.
#include "core/content.h"

#include "core/file_io.h"
#include "core/json.h"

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
std::string loadTileRoles(const std::string& path, TileRoles& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    const json::Value* roles = root.find("roles");
    if (!roles) return {};
    if (!roles->isObject()) return path + ": roles должен быть объектом";

    // Индексы тайлов потом используются как индексы в массивах
    // (симуляция, рендер) — значения вне 0..kTileCount-1 недопустимы.
    auto readList = [&path](const json::Value& obj, const char* key,
                            std::vector<int>& out) -> std::string {
        const json::Value* list = obj.find(key);
        if (!list) return {};
        if (!list->isArray())
            return path + ": roles." + key + " должен быть массивом";
        out.clear();
        for (const json::Value& v : list->items()) {
            int tile = -1;
            if (v.type != json::Value::Type::Number)
                return path + ": roles." + key + ": ожидалось число";
            if (!json::intInRange(v, 0, kTileCount - 1, tile))
                return path + ": roles." + key + ": тайл вне 0.." +
                       std::to_string(kTileCount - 1);
            out.push_back(tile);
        }
        return {};
    };

    if (auto e = readList(*roles, "forest", out.forest); !e.empty()) return e;
    if (auto e = readList(*roles, "mine_center", out.mineCenter); !e.empty())
        return e;
    if (auto e = readList(*roles, "wall", out.wall); !e.empty()) return e;
    if (auto e = readList(*roles, "cave_exit", out.caveExit); !e.empty())
        return e;
    return {};
}

}  // namespace

std::vector<std::string> checkContentAssets(const AssetManifest& manifest) {
    std::vector<std::string> names;
    for (const char* n : kRequired) names.emplace_back(n);
    return missingAssets(manifest, names);
}

std::string loadContent(const std::string& manifestPath,
                        const std::string& mapPath, Content& out,
                        const std::vector<std::string>& modsOverride,
                        const MapData* preparedMap) {
    // Повторная загрузка (рестарт, следующая миссия) не должна тащить
    // данные предыдущего уровня: сбрасываем всё выходное состояние.
    out = Content{};
    // 1. Манифест.
    std::string err = loadManifest(manifestPath, out.manifest);
    if (!err.empty()) return "манифест: " + err;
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
        return text;
    }

    // Карта: если путь не задан явно, имя map_default должно быть
    // в манифесте. Если оно есть, но файла нет — loadMap ниже сообщит
    // об этом с конкретным путём.
    if (mapPath.empty() && out.manifest.find("map_default") == nullptr)
        return "манифест: нет ассета map_default";

    // 3. Местность.
    err = loadTerrain(resolveAsset(out.manifest, "terrain"), out.terrain);
    if (!err.empty()) return "местность: " + err;

    // 4. Правила.
    err = loadRules(out.manifest, out.rules);
    if (!err.empty()) return "правила: " + err;

    // 4в. Роли тайлов (лес/шахта) — из tiles_semantics.json.
    err = loadTileRoles(resolveAsset(out.manifest, "tiles_semantics"),
                        out.tileRoles);
    if (!err.empty()) return "роли тайлов: " + err;

    // 5. Ресурсы.
    err = loadResources(resolveAsset(out.manifest, "resources"), out.resources);
    if (!err.empty()) return "ресурсы: " + err;

    // 6. Карта: путь из аргумента или по умолчанию. Для JSON-уровня карта
    // уже собрана загрузчиком data/level_json — файл не перечитываем.
    out.mapPath = mapPath.empty() ? resolveAsset(out.manifest, "map_default")
                                  : mapPath;
    if (preparedMap) {
        out.map = *preparedMap;
    } else {
        err = loadMap(out.mapPath, out.map);
        if (!err.empty()) return "карта: " + err;
    }

    // Пределы миссии из секции LEVEL (может отсутствовать — тогда нули).
    {
        const std::string limErr = loadLevelLimits(out.map.levelJson, out.limits);
        if (!limErr.empty())
            out.warnings.push_back("лимиты миссии: " + limErr);
    }

    // Блоки зданий собираем один раз: дальше их использует и симуляция,
    // и отрисовка, а карта во время игры не меняется.
    out.buildings = collectBuildings(out.map, &out.buildingMask);

    // Тексты заданий (брифинги) — из tasks/tasks.json.
    err = loadTasks(resolveAsset(out.manifest, "tasks"), out.tasks);
    if (!err.empty()) return "задания: " + err;

    // Миссия: внешний файл data/missions/<id>.json, иначе — из секций карты.
    {
        const std::string stem = fileStemUtf8(out.mapPath);
        const std::string missionPath = findMissionPath(out.manifest, stem);
        out.mission.id = stem;
        if (fileExistsUtf8(missionPath)) {
            err = loadMission(missionPath, out.mission);
            if (!err.empty()) return "миссия: " + err;
        } else {
            out.mission.name = jsonString(out.map.missionJson, "name");
            out.mission.human = jsonInt(out.map.missionJson, "human", 0);
            out.mission.zones = out.map.zones;
            out.mission.triggers = out.map.triggers;
        }
        // Файл миссии замещает зоны и триггеры карты.
        if (!out.mission.zones.empty()) out.map.zones = out.mission.zones;
        if (!out.mission.triggers.empty()) out.map.triggers = out.mission.triggers;
        if (out.mission.name.empty()) out.mission.name = stem;
        // Строки брифинга по id из tasks.json.
        if (!out.mission.briefing.empty())
            if (const TaskText* t = out.tasks.find(out.mission.briefing))
                out.mission.briefingLines = t->lines;
    }

    // 7. Набор тайлов — номер берётся из раздела карты.
    out.tilesetId = jsonString(out.map.tilesetJson, "id");
    const char* asset = tilesetAsset(out.tilesetId);
    if (!asset) return "карта: неизвестный набор тайлов " + out.tilesetId;
    out.tilesetPath = resolveAsset(out.manifest, asset);
    err = loadTileset(out.tilesetPath, out.tiles);
    if (!err.empty()) return "тайлы: " + err;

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
        err = loadTileRects(out.tileRectsPath, out.tilesetId, out.tileRects);
        if (!err.empty()) return "координаты тайлов: " + err;
    }

    // Меню юнитов: тип -> список кнопок.
    const std::string menuPath = resolveAsset(out.manifest, "unit_menu");
    if (!menuPath.empty() && assetExists(menuPath)) {
        err = loadUnitMenu(menuPath, out.unitMenu);
        if (!err.empty()) return "меню юнитов: " + err;
    }

    // Меню зданий: ключ -> последовательность кнопок.
    const std::string bmenuPath = resolveAsset(out.manifest, "building_menu");
    if (!bmenuPath.empty() && assetExists(bmenuPath)) {
        err = loadBuildingMenus(bmenuPath, out.buildingMenus);
        if (!err.empty()) return "меню зданий: " + err;
    }

    // Рамки зданий: центр -> 3x3/2x2 цветных тайла. Если набора нет
    // (подземелья W3), список остаётся пустым — рисуем общими тайлами.
    if (const std::string framesPath = resolveAsset(out.manifest, "building_frames");
        !framesPath.empty() && assetExists(framesPath)) {
        err = loadBuildingFrames(framesPath, out.tilesetId, out.buildingFrames);
        if (!err.empty()) return "рамки зданий: " + err;
    }

    // 8. Остальные данные: исследования, звуки, эффекты, заклинания,
    //    трупы и каталог юнитов (цветные PNG; .dat-листы не читаем).
    err = loadTech(resolveAsset(out.manifest, "tech"), out.tech);
    if (!err.empty()) return "исследования: " + err;

    err = loadSounds(resolveAsset(out.manifest, "sounds"), out.sounds);
    if (!err.empty()) return "звуки: " + err;

    err = loadEffects(resolveAsset(out.manifest, "effects"), out.effects);
    if (!err.empty()) return "эффекты: " + err;

    err = loadSpells(resolveAsset(out.manifest, "spells"), out.spells);
    if (!err.empty()) return "заклинания: " + err;

    err = loadCorpses(resolveAsset(out.manifest, "corpses"), out.corpses);
    if (!err.empty()) return "трупы: " + err;

    err = loadUnitCatalog(resolveAsset(out.manifest, "units_sprites"), out.catalog);
    if (!err.empty()) return "каталог юнитов: " + err;
    // Цветные PNG юнитов обязательны; чёрно-белые .dat-листы не читаем.

    return {};
}

}  // namespace br
