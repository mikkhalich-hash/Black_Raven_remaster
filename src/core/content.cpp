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

// Имя файла без пути и расширения — только строковые операции, без
// std::filesystem::path(std::string), который на Windows читает ANSI.
std::string fileStem(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string base =
        (slash == std::string::npos) ? path : path.substr(slash + 1);
    const std::size_t dot = base.rfind('.');
    if (dot != std::string::npos && dot > 0) base.erase(dot);
    return base;
}

// Ищет data/missions/<stem>.json по приоритету модов, затем в корне
// манифеста. Это не зависит от того, подменил ли мод весь каталог data.
std::string findMissionPath(const AssetManifest& manifest,
                            const std::string& stem) {
    const std::string rel = "data/missions/" + stem + ".json";
    for (auto it = manifest.mods.rbegin(); it != manifest.mods.rend(); ++it) {
        // modsOverride приходит из командной строки и не проходит проверку
        // loadManifest — не позволяем выйти за modsDir.
        if (it->empty() || *it == "." || *it == ".." ||
            it->find_first_of("/\\:") != std::string::npos)
            continue;
        const std::string candidate = manifest.modsDir + "/" + *it + "/" + rel;
        if (fileExistsUtf8(candidate)) return candidate;
    }
    return manifest.root + "/" + rel;
}

// Обязательные ассеты: без них игра не запустится.
const char* const kRequired[] = {
    "terrain", "units_sprites", "units_rules", "buildings", "tech",
    "resources", "map_default", "spells",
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

// Читает roles из tiles_semantics.json (лес, центр шахты).
std::string loadTileRoles(const std::string& path, TileRoles& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    if (const json::Value* roles = root.find("roles")) {
        if (const json::Value* f = roles->find("forest"))
            for (const json::Value& v : f->items())
                out.forest.push_back(v.asInt(-1));
        if (const json::Value* m = roles->find("mine_center"))
            for (const json::Value& v : m->items())
                out.mineCenter.push_back(v.asInt(-1));
    }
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
        const std::string stem = fileStem(out.mapPath);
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

    // 8. Каталог юнитов и листы спрайтов.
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
    err = loadUnitSheets(out.manifest, out.sheets);
    if (!err.empty()) return "спрайты: " + err;

    return {};
}

}  // namespace br
