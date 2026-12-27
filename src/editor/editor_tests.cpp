#include "editor/editor_tests.h"

#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/path.h"
#include "core/file_io.h"
#include "core/mission.h"
#include "data/game_content.h"
#include "data/level_json.h"
#include "editor/autosave.h"
#include "editor/document.h"
#include "editor/operations.h"
#include "editor/persistence.h"
#include "editor/layout.h"
#include "editor/ui_shell.h"

namespace ed {

namespace {

struct TestReport {
    int passed = 0;
    int failed = 0;

    void check(const char* name, bool ok) {
        if (ok) {
            ++passed;
            std::printf("ok: %s\n", name);
        } else {
            ++failed;
            std::printf("FAIL: %s\n", name);
        }
    }
};

bool findFreeCell(const br::Content& content, const br::MapData& map,
                  int& outX, int& outY) {
    const br::PathGrid grid = br::makePathGrid(map, content.terrain);
    std::vector<char> mask;
    br::collectBuildings(map, &mask);
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            if (!grid.free(x, y)) continue;
            if (!mask.empty() &&
                mask[std::size_t(y) * map.width + std::size_t(x)] != 0)
                continue;
            bool occupied = false;
            for (const br::UnitRecord& u : map.units)
                if (u.x == x && u.y == y) occupied = true;
            if (!occupied) {
                outX = x;
                outY = y;
                return true;
            }
        }
    }
    return false;
}

}  // namespace

int runEditorSelfTests(const char* manifestPath, const char* mapPath) {
    TestReport t;
    br::Content content;
    const std::string err =
        br::data::loadGameContent(manifestPath, mapPath, content, {});
    if (!err.empty()) {
        std::printf("FAIL: загрузка тестового контента: %s\n", err.c_str());
        return 1;
    }

    EditorDocument doc;
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    t.check("внешний файл миссии распознан",
            !doc.missionPath.empty() && !content.mission.sourcePath.empty());

    t.check("палитра местности скрывает здания и кадры анимации",
            isTerrainPaintableTile(1) && isTerrainPaintableTile(62) &&
                isTerrainPaintableTile(384) &&
                !isTerrainPaintableTile(78) &&
                !isTerrainPaintableTile(112) &&
                !isTerrainPaintableTile(113) &&
                !isTerrainPaintableTile(128) &&
                !isTerrainPaintableTile(382));
    {
        EditorDocument paletteDoc;
        paletteDoc.reset(content.map, content.mission,
                         content.mission.sourcePath);
        const int before = int(paletteDoc.map.tile(12, 4));
        const bool rejected = !paintCell(paletteDoc, 12, 4, 78) &&
                              !floodFill(paletteDoc, 12, 4, 113);
        t.check("служебные тайлы не рисуются кистью местности",
                rejected && int(paletteDoc.map.tile(12, 4)) == before);
    }
    {
        // Override палитры: разрешаем ранее скрытый тайл, но кадр анимации
        // остаётся скрытым даже при явном palette=true.
        br::TerrainRange visible;
        visible.from = 78;
        visible.to = 78;
        visible.kind = "mine";
        visible.name = "шахта";
        visible.passable = false;
        visible.hasPalette = true;
        visible.palette = true;
        br::TerrainRange frame;
        frame.from = 113;
        frame.to = 113;
        frame.kind = "water_anim";
        frame.name = "кадр воды";
        frame.passable = false;
        frame.hasPalette = true;
        frame.palette = true;
        content.terrain.overrides.push_back(visible);
        content.terrain.overrides.push_back(frame);
        setTerrainPaletteContext(&content);
        const bool included = isTerrainPaintableTile(78);
        const bool frameHidden = !isTerrainPaintableTile(113);
        content.terrain.overrides.pop_back();
        content.terrain.overrides.pop_back();
        setTerrainPaletteContext(nullptr);
        t.check("override палитры: тип 78 включён, кадр 113 скрыт",
                included && frameHidden);
    }

    // Геометрия верхней оболочки и правых вкладок не пересекается.
    {
        SDL_FRect tabs[ed::kModeTabCount];
        SDL_FRect actions[ed::kTopActionCount];
        SDL_FRect right[ed::kRightTabCount];
        ed::modeTabRects(tabs);
        ed::topActionRects(actions);
        ed::rightTabRects(right);
        const SDL_FRect bar = ed::topBarRect();
        bool ok = true;
        for (int i = 0; i < ed::kModeTabCount; ++i) {
            ok = ok && tabs[i].x >= 0 && tabs[i].y >= 0 &&
                 tabs[i].x + tabs[i].w <= bar.w &&
                 tabs[i].y + tabs[i].h <= bar.h;
            if (i > 0) ok = ok && tabs[i - 1].x + tabs[i - 1].w <= tabs[i].x;
            ok = ok && ed::hitModeTab(tabs[i].x + 1.0f, tabs[i].y + 1.0f) == i;
        }
        for (int i = 0; i < ed::kTopActionCount; ++i) {
            ok = ok && actions[i].x >= 0 &&
                 actions[i].x + actions[i].w <= bar.w &&
                 actions[i].y + actions[i].h <= bar.h;
            if (i > 0)
                ok = ok && actions[i - 1].x + actions[i - 1].w <= actions[i].x;
            ok = ok && ed::hitTopAction(actions[i].x + 1.0f,
                                        actions[i].y + 1.0f) == i;
        }
        ok = ok && tabs[ed::kModeTabCount - 1].x +
                           tabs[ed::kModeTabCount - 1].w <= actions[0].x;
        for (int i = 0; i < ed::kRightTabCount; ++i) {
            ok = ok && right[i].x >= ed::kCanvasWidth - ed::kPanelWidth &&
                 right[i].x + right[i].w <= ed::kCanvasWidth;
            if (i > 0)
                ok = ok && right[i - 1].x + right[i - 1].w <= right[i].x;
            ok = ok && ed::hitRightTab(right[i].x + 1.0f,
                                       right[i].y + 1.0f) == i;
        }
        t.check("вкладки/кнопки оболочки не пересекаются и попадают hit-test",
                ok);
    }

    const std::vector<ValidationIssue> issues = validateDocument(content, doc);
    bool noErrors = true;
    for (const ValidationIssue& i : issues)
        if (i.error) noErrors = false;
    t.check("штатная карта проходит проверку без ошибок", noErrors);

    int mapCount = 0;
    bool allMapsValid = true;
    for (const auto& entry :
         std::filesystem::directory_iterator("assets/data/maps")) {
        if (!entry.is_regular_file() ||
            entry.path().extension() != ".brmap")
            continue;
        ++mapCount;
        br::Content mapContent;
        const std::string mapErr = br::data::loadGameContent(
            manifestPath, entry.path().string(), mapContent, {});
        if (!mapErr.empty()) {
            allMapsValid = false;
            std::printf("FAIL: карта %s не загрузилась: %s\n",
                        entry.path().filename().string().c_str(),
                        mapErr.c_str());
            continue;
        }
        EditorDocument mapDoc;
        mapDoc.reset(mapContent.map, mapContent.mission,
                     mapContent.mission.sourcePath);
        for (const ValidationIssue& issue :
             validateDocument(mapContent, mapDoc)) {
            if (!issue.error) continue;
            allMapsValid = false;
            std::printf("FAIL: %s: %s\n",
                        entry.path().filename().string().c_str(),
                        issue.text.c_str());
        }
    }
    t.check("все штатные карты проходят проверку без ошибок",
            mapCount > 0 && allMapsValid);

    // Отмена первого юнита на пустой карте.
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    doc.map.units.clear();
    int fx = 0, fy = 0;
    t.check("на карте найдена свободная клетка",
            findFreeCell(content, doc.map, fx, fy));
    int sx = -1, sy = -1;
    {
        std::vector<char> bmask;
        br::collectBuildings(doc.map, &bmask);
        const br::PathGrid g = br::makePathGrid(doc.map, content.terrain);
        for (int y = 0; y < doc.map.height && sx < 0; ++y)
            for (int x = 0; x < doc.map.width; ++x) {
                if ((x == fx && y == fy) || !g.free(x, y) ||
                    (!bmask.empty() && bmask[std::size_t(y) * doc.map.width + x]))
                    continue;
                sx = x;
                sy = y;
                break;
            }
    }
    t.check("первый юнит ставится", placeUnit(doc, content, fx, fy, 0, 0));
    t.check("после первого юнита доступна отмена", doc.canUndo());
    t.check("отмена удаляет первого юнита",
            doc.undo() && doc.map.units.empty() && !doc.dirty);
    t.check("повтор возвращает первого юнита",
            doc.redo() && doc.map.units.size() == 1);

    doc.reset(content.map, content.mission, content.mission.sourcePath);
    doc.map.units.clear();
    doc.beginBatch();
    t.check("пакет: первый юнит", placeUnit(doc, content, fx, fy, 0, 0));
    t.check("пакет: второй юнит", sx >= 0 && placeUnit(doc, content, sx, sy, 0, 0));
    doc.endBatch();
    t.check("пакет из двух юнитов — одна отмена",
            doc.undoDepth() == 1 && doc.map.units.size() == 2);
    t.check("отмена пакета убирает оба юнита",
            doc.undo() && doc.map.units.empty());

    // Безопасная постановка: занятая клетка и непроходимый тайл отвергаются.
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    std::string perr;
    t.check("юнит на занятую клетку отвергается",
            !placeUnit(doc, content, doc.map.units[0].x,
                       doc.map.units[0].y, 0, 0, &perr) &&
                !perr.empty());
    const br::PathGrid grid = br::makePathGrid(doc.map, content.terrain);
    int bx = -1, by = -1;
    for (int y = 0; y < doc.map.height && bx < 0; ++y)
        for (int x = 0; x < doc.map.width; ++x)
            if (!grid.free(x, y)) {
                bx = x;
                by = y;
                break;
            }
    t.check("на карте есть непроходимый тайл", bx >= 0);
    t.check("юнит на непроходимую клетку отвергается",
            bx >= 0 && !placeUnit(doc, content, bx, by, 0, 0, &perr));

    // Удаление здания по кайме удаляет только его площадку.
    std::vector<char> mask;
    const std::vector<br::BuildingBlock> blocks =
        br::collectBuildings(doc.map, &mask);
    t.check("на карте есть здание для проверки", !blocks.empty());
    if (!blocks.empty()) {
        const br::BuildingBlock b = blocks.front();
        const br::MapData before = doc.map;
        t.check("удаление по кайме возвращает true",
                eraseBuilding(doc, b.cx - 1, b.cy));
        int changed = 0;
        bool onlyFootprint = true;
        for (int y = 0; y < doc.map.height; ++y) {
            for (int x = 0; x < doc.map.width; ++x) {
                const bool inFoot =
                    x >= b.cx - 1 && x <= b.cx + (b.size >= 3 ? 1 : 0) &&
                    y >= b.cy - 1 && y <= b.cy + (b.size >= 3 ? 1 : 0);
                const auto oldT = before.tile(std::uint16_t(x), std::uint16_t(y));
                const auto newT = doc.map.tile(std::uint16_t(x), std::uint16_t(y));
                if (oldT == newT) continue;
                ++changed;
                if (!inFoot || newT != 1) onlyFootprint = false;
            }
        }
        t.check("удаление здания меняет только его клетки на траву",
                changed == b.size * b.size && onlyFootprint);
    }
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    findFreeCell(content, doc.map, fx, fy);
    const br::MapData before = doc.map;
    t.check("ПКМ по пустой клетке не удаляет рельеф",
            !eraseBuilding(doc, fx, fy) &&
                before.tiles == doc.map.tiles);

    // Перекрытие и выход за границу отвергаются до изменения карты.
    if (!blocks.empty()) {
        doc.reset(content.map, content.mission, content.mission.sourcePath);
        const br::BuildingBlock b = blocks.front();
        const int type = doc.map.tile(std::uint16_t(b.cx), std::uint16_t(b.cy));
        const std::size_t beforeCount = doc.map.tiles.size();
        t.check("здание поверх существующего отвергается",
                !placeBuilding(doc, content, b.cx + 1, b.cy + 1, type, b.size,
                               &perr));
        t.check("здание у границы отвергается",
                !placeBuilding(doc, content, 0, 0, type, b.size, &perr));
        t.check("отказ не меняет карту",
                doc.map.tiles.size() == beforeCount && !doc.canUndo());
    }

    // Свойства миссии входят в историю и не откатывают чужие поля.
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    const int oldHuman = doc.mission.human;
    doc.change();
    doc.setMissionHuman(oldHuman ? 0 : 1);
    t.check("смена стороны помечает миссию изменённой",
            doc.missionDirty && doc.mission.human != oldHuman);
    t.check("отмена возвращает сторону игрока",
            doc.undo() && doc.mission.human == oldHuman);
    t.check("отмена сбрасывает missionDirty", !doc.missionDirty);

    t.check("формат расширения .brmap", ensureMapExtension("карта") == "карта.brmap");

    // Зоны и триггеры — часть истории и проверяются до изменения.
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    br::Zone z;
    z.id = -1;
    z.name = "тестовая зона";
    z.x = 2;
    z.y = 2;
    z.w = 3;
    z.h = 2;
    const std::size_t zonesBefore = doc.mission.zones.size();
    const int zi = addZone(doc, z, &perr);
    t.check("зона добавляется с уникальным id",
            zi >= 0 &&
                doc.mission.zones.size() == zonesBefore + 1 &&
                doc.mission.zones[std::size_t(zi)].id > 0 &&
                doc.missionDirty);
    t.check("отмена удаляет добавленную зону",
            doc.undo() && doc.mission.zones.size() == zonesBefore);
    t.check("повтор возвращает зону",
            doc.redo() && doc.mission.zones.size() == zonesBefore + 1);
    z.x = 500;
    t.check("зона вне карты отвергается",
            addZone(doc, z, &perr) < 0 && !perr.empty());
    doc.reset(content.map, content.mission, content.mission.sourcePath);
    int usedZone = -1;
    for (const br::Trigger& tr : doc.mission.triggers)
        if (tr.zone >= 0) usedZone = tr.zone;
    if (usedZone >= 0) {
        int zoneIdx = -1;
        for (int i = 0; i < int(doc.mission.zones.size()); ++i)
            if (doc.mission.zones[std::size_t(i)].id == usedZone) zoneIdx = i;
        t.check("используемую триггером зону нельзя удалить",
                zoneIdx >= 0 && !removeZone(doc, zoneIdx, &perr));
    }
    br::Trigger tr;
    tr.id = -1;
    tr.name = "самопроверка";
    tr.when = br::TriggerWhen::Time;
    tr.ticks = 50;
    tr.then = br::TriggerThen::Message;
    tr.text = "проверка";
    const std::size_t trBefore = doc.mission.triggers.size();
    const int ti = addTrigger(doc, tr, &perr);
    t.check("триггер добавляется", ti >= 0 &&
            doc.mission.triggers.size() == trBefore + 1);
    tr.when = br::TriggerWhen::ZoneEntered;
    tr.zone = usedZone >= 0 ? usedZone : 1;
    t.check("триггер обновляется с проверкой зоны",
            updateTrigger(doc, ti, tr, &perr));
    t.check("отмена возвращает прежний триггер",
            doc.undo() && doc.mission.triggers[std::size_t(ti)].when ==
                              br::TriggerWhen::Time);
    t.check("удаление триггера", removeTrigger(doc, ti) &&
            doc.mission.triggers.size() == trBefore);
    br::Trigger badTrigger = tr;
    badTrigger.zone = 999999;
    t.check("триггер с неизвестной зоной отвергается",
            !updateTrigger(doc, 0, badTrigger, &perr));

    // Сохранение в том же файле обновляет внешнюю миссию, а не только карту.
    {
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() / "braeditor_selftest";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        const std::string tm = (dir / "map.brmap").string();
        const std::string ms = (dir / "mission.json").string();
        br::saveMap(content.map, tm);
        br::writeFileAtomicallyUtf8(ms, br::dumpMission(content.mission));
        EditorDocument saved;
        saved.reset(content.map, content.mission, ms);
        saved.mapPath = tm;
        saved.outPath = tm;
        const int old = saved.mission.human;
        saved.change();
        saved.setMissionHuman(old ? 0 : 1);
        const bool ok = saveDocument(saved, content, tm);
        const auto reloaded = br::loadMission(ms);
        t.check("сохранение в месте обновляет внешний файл миссии",
                ok && reloaded &&
                    reloaded->human == (old ? 0 : 1) &&
                    !saved.dirty && !saved.missionDirty);
        std::string exported;
        std::string exportErr;
        const bool exportOk =
            exportMission(saved, dir.string(), &exported, &exportErr);
        const auto exportedMission = br::loadMission(exported);
        t.check("экспорт миссии читается обратно",
                exportOk && exportedMission &&
                    exportedMission->human == saved.mission.human);
        std::filesystem::remove_all(dir, ec);
    }

    // Карта без внешней миссии хранит зоны/триггеры в секциях 7/8.
    {
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() / "braeditor_selftest_embed";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        const std::string tm = (dir / "map.brmap").string();
        EditorDocument embedded;
        embedded.reset(content.map, content.mission, std::string());
        embedded.mapPath = tm;
        embedded.outPath = tm;
        br::Zone zz;
        zz.id = -1;
        zz.name = "встроенная";
        zz.x = 1;
        zz.y = 1;
        zz.w = 2;
        zz.h = 2;
        const int iz = addZone(embedded, zz, &perr);
        std::string saveErr;
        const bool ok =
            iz >= 0 && saveDocument(embedded, content, tm, &saveErr);
        if (!ok) std::printf("FAIL: сохранение встроенной зоны: %s\n",
                             saveErr.c_str());
        const auto savedMap = br::loadMap(tm);
        if (!savedMap)
            std::printf("FAIL: чтение встроенной зоны: %s\n",
                        savedMap.error().message.c_str());
        bool found = false;
        if (savedMap) {
            for (const br::Zone& rz : savedMap->zones)
                if (rz.name == "встроенная") found = true;
        }
        if (savedMap && !found) {
            std::printf("FAIL: в сохранённой карте зон %zu (iz=%d)\n",
                        savedMap->zones.size(), iz);
            for (const br::Zone& rz : savedMap->zones)
                std::printf("  zone id=%d name=%s\n", rz.id, rz.name.c_str());
        }
        t.check("зона без внешней миссии сохраняется в карту",
                ok && savedMap && found);
        std::filesystem::remove_all(dir, ec);
    }

    // Черновик пишется отдельно и восстанавливается в новый документ.
    {
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() / "braeditor_selftest_draft";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        EditorDocument draft;
        draft.reset(content.map, content.mission,
                    content.mission.sourcePath);
        draft.mapPath = "assets/data/maps/w101_s4.brmap";
        draft.outPath = draft.mapPath;
        br::Zone zz;
        zz.id = -1;
        zz.name = "черновик";
        zz.x = 3;
        zz.y = 3;
        zz.w = 2;
        zz.h = 2;
        const int zi = addZone(draft, zz, &perr);
        std::string aerr;
        const bool written =
            zi >= 0 && writeAutosave(draft, dir.string(), &aerr);
        t.check("черновик записан", written && hasAutosave(dir.string()));
        EditorDocument recovered;
        recovered.reset(content.map, content.mission, std::string());
        const bool readOk = readAutosave(recovered, dir.string(), &aerr);
        bool zoneRecovered = false;
        for (const br::Zone& rz : recovered.mission.zones)
            if (rz.name == "черновик") zoneRecovered = true;
    t.check("черновик восстановлен в документ",
                readOk && recovered.dirty && zoneRecovered &&
                    recovered.outPath == draft.mapPath);
        clearAutosave(dir.string());
        t.check("очистка удаляет черновик",
                !hasAutosave(dir.string()));
        std::filesystem::remove_all(dir, ec);
    }

    // Заливка, буфер областей и свойства юнита.
    {
        doc.reset(content.map, content.mission, content.mission.sourcePath);
        const std::vector<std::uint16_t> before = doc.map.tiles;
        findFreeCell(content, doc.map, fx, fy);
        t.check("заливка выполняется",
                floodFill(doc, fx, fy, 61) && doc.canUndo());
        t.check("отмена возвращает результат заливки",
                doc.undo() && doc.map.tiles == before);
        std::vector<std::uint16_t> clip = {61, 62, 63, 384};
        findFreeCell(content, doc.map, fx, fy);
        t.check("вставка 2x2 выполняется",
                pasteTiles(doc, fx, fy, 2, 2, clip, &perr));
        t.check("вставка читается из карты",
                doc.map.tile(std::uint16_t(fx), std::uint16_t(fy)) == 61 &&
                    doc.map.tile(std::uint16_t(fx + 1),
                                 std::uint16_t(fy + 1)) == 384);
        t.check("вставка вне карты отвергается",
                !pasteTiles(doc, int(doc.map.width) - 1,
                            int(doc.map.height) - 1, 2, 2, clip, &perr));
        t.check("отмена вставки",
                doc.undo() && doc.map.tiles == before);
        doc.reset(content.map, content.mission, content.mission.sourcePath);
        const br::UnitRecord u0 = doc.map.units.front();
        t.check("свойства юнита меняются",
                setUnitProperties(doc, u0.x, u0.y, 2, 3, &perr) &&
                    doc.map.units.front().level == 2 &&
                    doc.map.units.front().direction == 3);
        t.check("направление вне 0..7 отвергается",
                !setUnitProperties(doc, u0.x, u0.y, 0, 8, &perr));
        t.check("отмена возвращает свойства юнита",
                doc.undo() && doc.map.units.front().level == u0.level &&
                    doc.map.units.front().direction == u0.direction);
    }

    // Изменение размера карты: безопасное увеличение и отказ опасного сжатия.
    {
        doc.reset(content.map, content.mission, content.mission.sourcePath);
        const auto oldTile = doc.map.tile(5, 5);
        const int oldW = doc.map.width;
        const int oldH = doc.map.height;
        t.check("увеличение карты выполняется",
                resizeMap(doc, oldW + 8, oldH + 4, 1, &perr) &&
                    doc.map.width == oldW + 8 &&
                    doc.map.height == oldH + 4);
        t.check("старые тайлы сохраняются при увеличении",
                doc.map.tile(5, 5) == oldTile &&
                    doc.map.tile(std::uint16_t(oldW + 2), 0) == 1);
        t.check("отмена возвращает размер карты",
                doc.undo() && doc.map.width == oldW &&
                    doc.map.height == oldH);
        t.check("опасное сжатие с юнитами/зданиями отвергается",
                !resizeMap(doc, 8, 8, 1, &perr) && !perr.empty());
    }

    // Полный комплект кампании: brmap + mission + JSON-уровень.
    {
        doc.reset(content.map, content.mission, content.mission.sourcePath);
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() / "braeditor_selftest_bundle";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::string bundleErr;
        const bool exported =
            exportCampaignBundle(doc, content, dir.string(), &bundleErr);
        if (!exported)
            std::printf("FAIL: экспорт комплекта: %s\n", bundleErr.c_str());
        std::filesystem::path levelFile;
        for (const auto& entry :
             std::filesystem::directory_iterator(dir / "levels")) {
            if (entry.is_regular_file() &&
                entry.path().extension() == ".json")
                levelFile = entry.path();
        }
        if (!levelFile.empty()) {
            const auto loadedLevel =
                br::data::loadLevelJson(levelFile.string());
            t.check("экспорт комплекта и обратное чтение JSON-уровня",
                    exported && loadedLevel &&
                        loadedLevel->map.width == doc.map.width &&
                        loadedLevel->map.height == doc.map.height &&
                        loadedLevel->map.tiles == doc.map.tiles &&
                        loadedLevel->map.units.size() ==
                            doc.map.units.size());
            t.check("экспорт комплекта сохраняет end_condition и patterns",
                    loadedLevel &&
                        loadedLevel->meta.endCondition ==
                            content.levelFile.endCondition &&
                        loadedLevel->meta.end == content.levelFile.end &&
                        loadedLevel->meta.patterns ==
                            content.levelFile.patterns);
        } else {
            t.check("экспорт комплекта и обратное чтение JSON-уровня",
                    false);
        }
        t.check("в комплекте есть карта и внешняя миссия",
                br::fileExistsUtf8(
                    (dir / "maps" / (doc.mission.id + ".brmap")).string()) &&
                    br::fileExistsUtf8(
                        (dir / "missions" / (doc.mission.id + ".json"))
                            .string()));
        std::filesystem::remove_all(dir, ec);
    }
    // Специальное условие миссии 113 не должно теряться при экспорте.
    {
        br::Content special;
        const std::string loadErr = br::data::loadGameContent(
            manifestPath, "assets/levels/level_human_13.json", special, {});
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() /
            "braeditor_selftest_special_condition";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::string outPath;
        std::string exportErr;
        EditorDocument specialDoc;
        specialDoc.reset(special.map, special.mission,
                         special.mission.sourcePath);
        const bool exported = loadErr.empty() &&
            exportLevelJson(specialDoc, special, dir.string(), &outPath,
                            &exportErr);
        if (exported) {
            const auto loaded = br::data::loadLevelJson(outPath);
            t.check("экспорт уровня 113 сохраняет wave_activation и patterns",
                    loaded &&
                        loaded->meta.end ==
                            br::EndCondition::WaveActivation &&
                        loaded->meta.endCondition ==
                            special.levelFile.endCondition &&
                        loaded->meta.patterns == special.levelFile.patterns);
        } else {
            t.check("экспорт уровня 113 сохраняет wave_activation и patterns",
                    false);
        }
        std::filesystem::remove_all(dir, ec);
    }
    std::printf("editor self-test: %d passed, %d failed\n", t.passed, t.failed);
    return t.failed == 0 ? 0 : 1;
}

}  // namespace ed
