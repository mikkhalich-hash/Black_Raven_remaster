// editor/main — редактор карт breditor.
//
// Просмотр карты, свободная камера с зумом, палитра тайлов до 385,
// кисти местности/юнитов/зданий, отмена, сохранение .brmap v4.
// Спецификация по оригиналу — docs/editors/EDITOR.md (разбор WMAPPER2.CPP).
//
// Управление:
//   левая кнопка мыши  — рисовать выбранным тайлом;
//   правая кнопка      — взять тайл из-под курсора (пипетка);
//   колесо мыши        — листать палитру;
//   стрелки или WASD   — прокрутка, +/− — зум;
//   Ctrl+S             — сохранить карту;
//   Ctrl+Shift+S       — сохранить карту как…;
//   Ctrl+O             — открыть другую карту…;
//   Ctrl+N             — новая карта;
//   Ctrl+Z             — отменить последнюю правку;
//   Esc                — выход.
//
// Зависимости: SDL3, brcore (map, terrain, sprites, units, tile_rects),
// brrender (atlas, units).
// Ассеты ищутся относительно текущего каталога: запускать из папки port/.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif
#include <string>
#include <vector>

#include "data/game_content.h"
#include "core/json.h"
#include "core/content.h"
#include "core/map.h"
#include "core/sprites.h"
#include "core/terrain.h"
#include "core/rules.h"
#include "core/units.h"
#include "render/camera.h"
#include "render/atlas.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/screenshot.h"
#include "render/units.h"
#include "editor/autosave.h"
#include "editor/document.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/help_overlay.h"
#include "editor/imgui_shell.h"
#include "editor/imgui_dialogs.h"
#include "editor/input.h"
#include "editor/layout.h"
#include "editor/minimap.h"
#include "editor/ui_helpers.h"
#include "editor/editor_tests.h"
#include "editor/operations.h"
#include "editor/persistence.h"
#include "editor/view.h"

using namespace ed;

namespace {

constexpr int kWidth = ed::kCanvasWidth;
constexpr int kHeight = ed::kCanvasHeight;
constexpr int kPanel = ed::kPanelWidth;
constexpr int kPalCols = ed::kPaletteCols;
constexpr int kPalRows = ed::kPaletteRows;
constexpr int kPalCell = ed::kPaletteCell;

void rebuildValidTiles(const br::Content& content) {
    gValidTiles.clear();
    ed::setTerrainPaletteContext(&content);
    for (std::size_t i = 0; i < content.tileRects.byTile.size(); ++i)
        if (content.tileRects.byTile[i].valid() &&
            ed::isTerrainPaintableTile(int(i)))
            gValidTiles.push_back(int(i));
}

// Заполняет список зданий из правил.
//
// Вход: rules — загруженные правила.
// Побочные эффекты: заполняет gBuildings, сохраняя порядок из данных.
void buildBrushList(const br::Rules& rules) {
    gBuildings.clear();
    for (const br::BuildingInfo& b : rules.buildings) {
        if (b.tile <= 0) continue;   // здание без тайла на карте не поставить
        BuildingBrush brush;
        brush.center = b.tile;
        brush.size = b.size;
        brush.owner = b.owner;
        brush.name = b.name;
        gBuildings.push_back(brush);
    }
}

// Переключает набор тайлов (биом): перечитывает PNG-лист, таблицы
// координат, рамки зданий и пересобирает атлас.
bool applyTilesetSwitch(SDL_Renderer* ren, br::TileAtlas& atlas,
                        br::Content& content, const std::string& tilesetId) {
    if (tilesetId.size() < 2) return false;
    const std::string digit = tilesetId.substr(1, 1);
    const std::string png = "assets/sprites/tiles/w" + digit + "land.png";

    auto rectsR =
        br::loadTileRects("assets/data/tile_rects.json", tilesetId);
    if (!rectsR) {
        std::printf("набор: %s\n", rectsR.error().message.c_str());
        return false;
    }
    br::TileRects newRects = std::move(*rectsR);

    auto framesR =
        br::loadBuildingFrames("assets/data/building_frames.json", tilesetId);
    if (!framesR) {
        std::printf("набор: %s\n", framesR.error().message.c_str());
        return false;
    }
    br::BuildingFrames newFrames = std::move(*framesR);
    // В подземном наборе рамки могут отсутствовать; для редактора берём
    // базовую геометрию w1land, чтобы предпросмотр зданий не пропадал.
    if (newFrames.byTile.empty()) {
        if (auto base = br::loadBuildingFrames(
                "assets/data/building_frames.json", "w1land"))
            newFrames = std::move(*base);
    }

    br::TileAtlas nextAtlas;
    if (!nextAtlas.build(ren, png, newRects, &content.tileAnimations,
                         tilesetId)) {
        std::printf("набор: не удалось собрать атлас %s\n", png.c_str());
        return false;
    }

    atlas = std::move(nextAtlas);
    content.tileRects = std::move(newRects);
    content.buildingFrames = std::move(newFrames);
    content.tilesetId = tilesetId;
    content.tilesetPath = png;
    rebuildValidTiles(content);
    std::printf("набор тайлов: %s (%s)\n", tilesetId.c_str(), png.c_str());
    return true;
}

// Сохраняет карту и действующую миссию. Возвращает false при ошибке.
bool saveMapOrReport(const br::Content& content, const std::string& path) {
    std::string err;
    if (!ed::saveDocument(gEdit.doc, content, path, &err)) {
        gEdit.doc.status = "ошибка: " + err;
        std::printf("ошибка сохранения: %s\n", err.c_str());
        return false;
    }
    gEdit.doc.status = "сохранено: " + gEdit.doc.outPath;
    std::printf("сохранено: %s\n", gEdit.doc.outPath.c_str());
    return true;
}

}  // namespace

// Точка входа редактора.
//
// Аргументы:
//   --map <путь>   карта .brmap (по умолчанию w101_s4)
//   --shot <путь>  кадр в BMP и выход
//   --zoom <1|2|3|4|6|8>  начальный зум
//   --out <путь>   куда сохранять (по умолчанию — в тот же файл)
//   --new          новая пустая карта 64x64 вместо --map
//
// Выход: 0 успех, 1 ошибка загрузки или SDL, 2 не удался скриншот.
int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
#endif
    std::string mapPath = "assets/data/maps/w101_s4.brmap";
    std::string shotPath;
    std::string outPath;
    std::string exportMissionDir;
    std::string exportCampaignDir;
    bool outExplicit = false;    // --out задан явно
    bool runSave = false;        // --save: сохранить после --paint и выйти
    bool newMap = false;         // --new: создать новую карту
    bool cycleTileset = false;   // --cycle-tileset: сменить набор тайлов
    bool toggleSide = false;     // --toggle-side: сменить сторону игрока
    bool selfTest = false;       // --editor-test: доменные проверки без окна
    bool recoverAutosave = false; // --recover-autosave: открыть черновик
    int resizeW = 0;             // --resize W,H
    int resizeH = 0;
    int uiModeArg = 0;           // --ui-mode 1..5
    int uiTabArg = 0;            // --ui-tab 1..4
    bool uiScenarioArg = false;  // --ui-scenario: открыть панель сценария
    int selectZoneArg = -1;      // --select-zone N
    int selectUnitArg = -1;      // --select-unit N
    int selectBuildingXArg = -1; // --select-building X,Y
    int selectBuildingYArg = -1;
    std::string uiDialogArg;     // --ui-dialog help|resize|text
    std::vector<std::string> paintOps;   // --paint X,Y,TILE
    std::vector<std::string> unitOps;    // --unit X,Y,TYPE,SIDE
    std::vector<std::string> buildOps;   // --building X,Y,INDEX
    std::vector<std::string> modsList;   // --mods a,b: активные моды
    int cliErrors = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--map" && i + 1 < argc) mapPath = argv[++i];
        else if (a == "--mods" && i + 1 < argc) {
            const std::string list = argv[++i];
            std::size_t pos = 0;
            while (pos <= list.size()) {
                const std::size_t comma = list.find(',', pos);
                const std::string id = list.substr(pos, comma - pos);
                if (!id.empty()) modsList.push_back(id);
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
        }
        else if (a == "--shot" && i + 1 < argc) shotPath = argv[++i];
        else if (a == "--export-mission" && i + 1 < argc)
            exportMissionDir = argv[++i];
        else if (a == "--export-campaign" && i + 1 < argc)
            exportCampaignDir = argv[++i];
        else if (a == "--out" && i + 1 < argc) {
            outPath = argv[++i];
            outExplicit = true;
        }
        else if (a == "--save") runSave = true;
        else if (a == "--new") newMap = true;
        else if (a == "--cycle-tileset") cycleTileset = true;
        else if (a == "--toggle-side") toggleSide = true;
        else if (a == "--editor-test") selfTest = true;
        else if (a == "--recover-autosave") recoverAutosave = true;
        else if (a == "--resize" && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%d,%d", &w, &h) == 2) {
                resizeW = w;
                resizeH = h;
            } else {
                ++cliErrors;
                std::printf("ошибка: --resize ожидает W,H\n");
            }
        }
        else if (a == "--ui-mode" && i + 1 < argc) {
            uiModeArg = std::atoi(argv[++i]);
            if (uiModeArg < 1 || uiModeArg > kEditorModeCount) {
                ++cliErrors;
                std::printf("ошибка: --ui-mode ожидает 1..5\n");
                uiModeArg = 0;
            }
        }
        else if (a == "--ui-tab" && i + 1 < argc) {
            uiTabArg = std::atoi(argv[++i]);
            if (uiTabArg < 1 || uiTabArg > 4) {
                ++cliErrors;
                std::printf("ошибка: --ui-tab ожидает 1..4\n");
                uiTabArg = 0;
            }
        }
        else if (a == "--ui-scenario") uiScenarioArg = true;
        else if (a == "--select-zone" && i + 1 < argc)
            selectZoneArg = std::atoi(argv[++i]);
        else if (a == "--select-unit" && i + 1 < argc)
            selectUnitArg = std::atoi(argv[++i]);
        else if (a == "--select-building" && i + 1 < argc) {
            int bx = 0;
            int by = 0;
            if (std::sscanf(argv[++i], "%d,%d", &bx, &by) == 2) {
                selectBuildingXArg = bx;
                selectBuildingYArg = by;
            } else {
                ++cliErrors;
                std::printf("ошибка: --select-building ожидает X,Y\n");
            }
        }
        else if (a == "--ui-dialog" && i + 1 < argc)
            uiDialogArg = argv[++i];
        else if (a == "--paint" && i + 1 < argc) paintOps.push_back(argv[++i]);
        else if (a == "--unit" && i + 1 < argc) unitOps.push_back(argv[++i]);
        else if (a == "--building" && i + 1 < argc) buildOps.push_back(argv[++i]);
        else if (a == "--zoom" && i + 1 < argc) {
            // Принимаем множитель (1,2,3,4,6,8) и переводим в индекс шага.
            const int z = std::atoi(argv[++i]);
            gZoomIdx = 0;
            for (int k = 0; k < kZoomCount; ++k)
                if (abs(kZoomSteps[k] - z) < abs(kZoomSteps[gZoomIdx] - z))
                    gZoomIdx = k;
        }
    }
    if (selfTest)
        return ed::runEditorSelfTests("assets/manifest.json", mapPath.c_str());
    gCam.zoom = zoomValue(gZoomIdx);
    gCam.viewW = float(kWidth - kPanel);
    gCam.viewH = float(kHeight);
    const std::string autosaveDir = ed::defaultAutosaveDirectory();
    ed::AutosaveInfo draftInfo;
    const bool haveDraft = ed::hasAutosave(autosaveDir, &draftInfo);
    if (recoverAutosave && haveDraft && !draftInfo.mapPath.empty())
        mapPath = draftInfo.mapPath;
    // Содержание грузится одним вызовом — тем же, что в игре.
    br::Content content;
    {
        const std::string cErr =
            br::data::loadGameContent("assets/manifest.json", mapPath, content,
                                      modsList);
        if (!cErr.empty()) {
            std::printf("%s\n", cErr.c_str());
            return 1;
        }
        for (const br::LoadError& w : content.warnings)
            std::printf("внимание: %s\n",
                        br::formatError(w).c_str());
    }
    br::Rules& rules = content.rules;
    br::UnitCatalog& catalog = content.catalog;
    gEdit.doc.reset(content.map, content.mission, content.mission.sourcePath);
    gEdit.doc.mapPath = content.mapPath;
    gEdit.doc.outPath = outExplicit ? ed::ensureMapExtension(outPath)
                                    : gEdit.doc.mapPath;
    gEdit.doc.currentFile = gEdit.doc.mapPath;
    mapPath = content.mapPath;
    rebuildValidTiles(content);
    buildBrushList(content.rules);
    if (recoverAutosave && haveDraft) {
        std::string aerr;
        if (ed::readAutosave(gEdit.doc, autosaveDir, &aerr)) {
            mapPath = gEdit.doc.mapPath;
            std::printf("восстановлен черновик: %s\n", mapPath.c_str());
        } else {
            gEdit.doc.status = "ошибка восстановления: " + aerr;
            std::printf("черновик: %s\n", aerr.c_str());
        }
    } else if (haveDraft && !newMap) {
        gEdit.doc.status =
            "найден черновик: запустите с --recover-autosave";
    }
    if (newMap) {
        br::MapData nextMap = ed::makeNewMap(gEdit.doc.map);
        br::Mission nextMission;
        nextMission.name = "Новая миссия";
        nextMission.human = gEdit.doc.mission.human;
        gEdit.doc.reset(std::move(nextMap), std::move(nextMission),
                        std::string());
        gEdit.doc.mapPath.clear();
        mapPath.clear();
        if (!outExplicit) gEdit.doc.outPath.clear();
        gEdit.doc.currentFile.clear();
        gEdit.doc.dirty = true;
        std::printf("новая карта: %ux%u, юнитов %zu\n",
                    gEdit.doc.map.width, gEdit.doc.map.height,
                    gEdit.doc.map.units.size());
    }
    br::MapData& map = gEdit.doc.map;
    const int tileCount = int(content.tileRects.byTile.size());

    if (resizeW > 0 || resizeH > 0) {
        std::string resizeErr;
        if (!ed::resizeMap(gEdit.doc, resizeW, resizeH, 1, &resizeErr)) {
            ++cliErrors;
            std::printf("ошибка: --resize: %s\n", resizeErr.c_str());
        } else {
            std::printf("размер карты: %ux%u\n", map.width, map.height);
        }
    }
    if (uiModeArg > 0)
        gEdit.mode = static_cast<EditorMode>(uiModeArg - 1);
    if (uiTabArg > 0)
        gEdit.rightTab = static_cast<RightTab>(uiTabArg - 1);
    if (uiScenarioArg) {
        gEdit.scenarioOpen = true;
        gEdit.mode = ModeTriggers;
        gEdit.rightTab = RightTab::Inspector;
        gEdit.showZones = true;
        if (!gEdit.doc.mission.triggers.empty())
            gEdit.selectedTrigger = 0;
    }
    if (selectZoneArg >= 0 &&
        selectZoneArg < int(gEdit.doc.mission.zones.size()))
        gEdit.selectedZone = selectZoneArg;
    if (selectUnitArg >= 0 &&
        selectUnitArg < int(gEdit.doc.map.units.size())) {
        gEdit.selectedUnit = selectUnitArg;
        gEdit.mode = ModeUnits;
        gEdit.terrainTool = TerrainTool::Select;
    }
    if (selectBuildingXArg >= 0) {
        int bx = 0;
        int by = 0;
        if (br::buildingCenterAt(gEdit.doc.map, selectBuildingXArg,
                                 selectBuildingYArg, &bx, &by)) {
            gEdit.selectedBuildingX = bx;
            gEdit.selectedBuildingY = by;
            gEdit.mode = ModeBuildings;
            gEdit.terrainTool = TerrainTool::Select;
        }
    }
    if (uiDialogArg == "help") {
        gEdit.helpOpen = true;
    } else if (uiDialogArg == "resize") {
        gEdit.resizeOpen = true;
        gEdit.resizeW = int(map.width);
        gEdit.resizeH = int(map.height);
        gEdit.resizeMessage.clear();
    } else if (uiDialogArg == "text" && gEdit.selectedZone >= 0 &&
               gEdit.selectedZone < int(gEdit.doc.mission.zones.size())) {
        gEdit.textTarget = 0;
        gEdit.textTitle = "Имя зоны";
        gEdit.textBuffer =
            gEdit.doc.mission.zones[std::size_t(gEdit.selectedZone)].name;
        gEdit.textError.clear();
        gEdit.textOpen = true;
    }

    std::printf("редактор: %s, %ux%u, юнитов %zu, тайлов %d\n", mapPath.c_str(),
                map.width, map.height, map.units.size(), tileCount);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("Чёрный Ворон — breditor", kWidth,
                                       kHeight,
                                       SDL_WINDOW_RESIZABLE |
                                           SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win) {
        std::printf("окно: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_Renderer* ren = SDL_CreateRenderer(win, nullptr);
    if (!ren) {
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    // Новый рендерер — новое поколение кэшей текстур (render/scene.h).
    br::noteRendererCreated();
    // Весь UI рисуется в виртуальном холсте 1280x720, а SDL растягивает его
    // с letterbox. События SDL_ConvertEventToRenderCoordinates приходят уже
    // в этих координатах, поэтому hit-test не зависит от размера окна.
    if (!SDL_SetRenderLogicalPresentation(ren, kWidth, kHeight,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX))
        std::printf("логический холст: %s\n", SDL_GetError());

    br::TileAtlas atlas;
    // Тайлы — только PNG-лист набора; старые .dat больше не читаются.
    if (!atlas.build(ren, content.tilesetPath, content.tileRects,
                     &content.tileAnimations, content.tilesetId)) {
        std::printf("атлас: %s\n", SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    br::UnitAtlas unitAtlas;
    if (!unitAtlas.build(ren, catalog, "assets/sprites/units")) {
        std::printf("атлас юнитов: %s\n", SDL_GetError());
        gFont.destroy();
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    clampCamera(gCam, map);

    // Шрифт интерфейса и разбор секций свойств миссии.
    if (!gFont.load(ren, "assets/data/wfont.png"))
        std::printf("шрифт: не загружен assets/data/wfont.png\n");
    {
        std::string perr;
        gMetaOk = br::json::parse(map.missionJson, gMission, perr) &&
                  br::json::parse(map.musicJson, gMusic, perr) &&
                  br::json::parse(map.tilesetJson, gTileset, perr);
        if (!gMetaOk) std::printf("свойства миссии: %s\n", perr.c_str());
    }

    // Автоматическая правка для проверки сохранения: --paint X,Y,TILE.
    if (!paintOps.empty()) {
        std::size_t applied = 0;
        for (const std::string& op : paintOps) {
            int x = 0, y = 0, t = 0;
            if (std::sscanf(op.c_str(), "%d,%d,%d", &x, &y, &t) == 3 &&
                t >= 0 && t <= 65535) {
                gEdit.brush = std::clamp(t, 0, 65535);
                if (ed::paintCell(gEdit.doc, x, y, gEdit.brush))
                    ++applied;
                else {
                    ++cliErrors;
                    std::printf("ошибка: --paint %s вне карты\n", op.c_str());
                }
            } else {
                ++cliErrors;
                std::printf("ошибка: неверная операция --paint %s\n",
                            op.c_str());
            }
        }
        std::printf("правок разобрано: %zu из %zu\n", applied, paintOps.size());
    }
    // Автоматическая расстановка юнитов: --unit X,Y,TYPE,SIDE.
    std::size_t unitsPlaced = 0;
    for (const std::string& op : unitOps) {
        int x = 0, y = 0, t = 0, side = 0;
        if (std::sscanf(op.c_str(), "%d,%d,%d,%d", &x, &y, &t, &side) == 4) {
            gEdit.unitType = t;
            gEdit.unitSide = side;
            std::string err;
            if (ed::placeUnit(gEdit.doc, content, x, y, t, side, &err))
                ++unitsPlaced;
            else {
                ++cliErrors;
                std::printf("ошибка: --unit %s: %s\n", op.c_str(),
                            err.c_str());
            }
        } else {
            ++cliErrors;
            std::printf("ошибка: неверная операция --unit %s\n", op.c_str());
        }
    }
    if (!unitOps.empty()) {
        std::printf("юнитов поставлено: %zu из %zu\n", unitsPlaced,
                    unitOps.size());
        gEdit.mode = ModeUnits;   // показать палитру юнитов на скриншоте
    }

    // Автоматическая постановка зданий: --building X,Y,INDEX.
    std::size_t buildingsPlaced = 0;
    for (const std::string& op : buildOps) {
        int x = 0, y = 0, b = 0;
        if (std::sscanf(op.c_str(), "%d,%d,%d", &x, &y, &b) == 3 &&
            b >= 0 && b < buildingCount()) {
            const BuildingBrush& brush = gBuildings[std::size_t(b)];
            std::string err;
            if (ed::placeBuilding(gEdit.doc, content, x, y, brush.center,
                                  brush.size, &err)) {
                ++buildingsPlaced;
                std::printf("здание: %s (тайл %d) в (%d,%d)\n",
                            brush.name.c_str(), brush.center, x, y);
            } else {
                ++cliErrors;
                std::printf("ошибка: --building %s: %s\n", op.c_str(),
                            err.c_str());
            }
        } else {
            ++cliErrors;
            std::printf("ошибка: неверная операция --building %s\n",
                        op.c_str());
        }
    }
    if (!buildOps.empty()) gEdit.mode = ModeBuildings;
    (void)buildingsPlaced;

    // Смена свойств для автотестов: набор тайлов и сторона игрока.
    if (cycleTileset && gMetaOk) {
        const std::string cur = getString(gTileset, "id");
        int next = 0;
        for (int i = 0; i < kTilesetCount; ++i)
            if (cur == kTilesets[i].id) next = (i + 1) % kTilesetCount;
        if (!applyTilesetSwitch(ren, atlas, content, kTilesets[next].id)) {
            std::printf("ошибка: не удалось переключить биом на %s\n",
                        kTilesets[next].id);
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        setField(gTileset, "id", kTilesets[next].id);
        setField(gTileset, "name", kTilesets[next].name);
        setField(gTileset, "file",
                 std::string("tilesets/") + kTilesets[next].id + ".png");
        applySection(map, 5, gTileset);
        std::printf("биом сменён: %s -> %s (тайлов: %d)\n", cur.c_str(),
                    kTilesets[next].id, int(content.tileRects.byTile.size()));
    }
    if (toggleSide && gMetaOk) {
        const int h = gEdit.doc.mission.human;
        const int next = h > 0 ? 0 : 1;
        gEdit.doc.change();
        gEdit.doc.setMissionHuman(next);
        setNumber(gMission, "human", next);
        br::setMapSection(map, 3, br::json::dump(gMission));
        std::printf("сторона игрока: %d -> %d\n", h, next);
    }

    if (runSave) {
        if (gEdit.doc.outPath.empty()) {
            std::printf("ошибка: для --new нужен --out <путь>\n");
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        if (cliErrors > 0) {
            std::printf("ошибка: сохранение отменено из-за неверных операций\n");
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        if (!saveMapOrReport(content, gEdit.doc.outPath)) {
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        ed::clearAutosave(autosaveDir);
        // Без скриншота это разовый прогон: сохранили и вышли.
        if (shotPath.empty() && (paintOps.size() > 0 || unitOps.size() > 0 ||
                                 buildOps.size() > 0 ||
                                 cycleTileset || toggleSide || newMap ||
                                 resizeW > 0 || resizeH > 0)) {
            std::printf("готово, файл записан\n");
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 0;
        }
    }

    if (!exportMissionDir.empty()) {
        std::string exported;
        std::string exportErr;
        if (!ed::exportMission(gEdit.doc, exportMissionDir, &exported,
                               &exportErr)) {
            std::printf("ошибка экспорта миссии: %s\n", exportErr.c_str());
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        std::printf("миссия: %s\n", exported.c_str());
        if (shotPath.empty() && exportCampaignDir.empty()) {
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 0;
        }
    }

    if (!exportCampaignDir.empty()) {
        std::string exportErr;
        if (!ed::exportCampaignBundle(gEdit.doc, content, exportCampaignDir,
                                      &exportErr)) {
            std::printf("ошибка экспорта комплекта: %s\n",
                        exportErr.c_str());
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        std::printf("комплект кампании: %s\n", exportCampaignDir.c_str());
        if (shotPath.empty() && exportMissionDir.empty()) {
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 0;
        }
    }

    bool running = true;

    // Заново разбирает секции свойств миссии после загрузки/новой карты.
    auto reparseMeta = [&]() {
        std::string perr;
        gMetaOk = br::json::parse(map.missionJson, gMission, perr) &&
                  br::json::parse(map.musicJson, gMusic, perr) &&
                  br::json::parse(map.tilesetJson, gTileset, perr);
        if (!gMetaOk)
            std::printf("свойства миссии: %s\n", perr.c_str());
    };

    // Сбрасывает курсор, отмену, камеру и выбор кистей под новую карту.
    auto resetEditorState = [&]() {
        gEdit.doc.endBatch();
        gEdit.paletteFirst = 0;
        gEdit.mode = ModeTerrain;
        gEdit.rightTab = RightTab::Inspector;
        gEdit.terrainTool = TerrainTool::Brush;
        gEdit.lastCellX = -1;
        gEdit.lastCellY = -1;
        gEdit.buildType = 0;
        gEdit.unitType = 0;
        gEdit.selectedZone = -1;
        gEdit.selectedTrigger = -1;
        gEdit.selectedUnit = -1;
        gEdit.selectedBuildingX = -1;
        gEdit.selectedBuildingY = -1;
        gEdit.zoneDrag = false;
        gEdit.zoneDragX = -1;
        gEdit.zoneDragY = -1;
        gEdit.selecting = false;
        gEdit.hasSelection = false;
        gEdit.helpOpen = false;
        gEdit.problemsOpen = false;
        if (gEdit.textOpen) SDL_StopTextInput(win);
        gEdit.textOpen = false;
        ed::resetImguiModalState();
        gEdit.textError.clear();
        gEdit.resizeOpen = false;
        gEdit.resizeMessage.clear();
        gCursorX = -1;
        gCursorY = -1;
        gPendingTileset.clear();
        gZoomIdx = zoomToFit(map);
        gCam.zoom = zoomValue(gZoomIdx);
        gCam.viewW = gEdit.viewW;
        gCam.viewH = gEdit.viewH;
        gCam.x = 0.0f;
        gCam.y = 0.0f;
        clampCamera(gCam, map);
        if (!gValidTiles.empty()) {
            if (std::find(gValidTiles.begin(), gValidTiles.end(), gEdit.brush) ==
                gValidTiles.end())
                gEdit.brush = gValidTiles.front();
            gEdit.paletteFirst = SDL_clamp(
                gEdit.paletteFirst, 0,
                std::max(0, int(gValidTiles.size()) - kPalCols * kPalRows));
        }
    };

    // Связка файловых операций с состоянием редактора.
    ed::FileOpsHost host;
    host.ren = ren;
    host.window = win;
    host.content = &content;
    host.atlas = &atlas;
    host.doc = &gEdit.doc;
    host.running = &running;
    host.mods = &modsList;
    host.onMapReplaced = [&]() {
        ed::clearAutosave(autosaveDir);
        rebuildValidTiles(content);
        buildBrushList(content.rules);
        reparseMeta();
        resetEditorState();
    };
    ed::FileOps files(host);
    if (uiDialogArg == "confirm") {
        gEdit.doc.dirty = true;
        files.requestNew();
    }

    if (!ed::initImguiShell(win, ren)) gEdit.imguiShell = false;
    clampCamera(gCam, map);
    ed::ImGuiShellDeps imguiDeps;
    imguiDeps.window = win;
    imguiDeps.renderer = ren;
    imguiDeps.content = &content;
    imguiDeps.atlas = &atlas;
    imguiDeps.unitAtlas = &unitAtlas;
    imguiDeps.catalog = &catalog;
    imguiDeps.files = &files;

    if (!shotPath.empty()) {
        gCursorX = 12;
        gCursorY = 6;
        if (gEdit.imguiShell) {
            ed::beginImguiShellFrame();
            ed::drawImguiShell(imguiDeps);
        }
        ed::drawEditorScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map,
                  gCam, 0, 0, files);
        if (gEdit.imguiShell) ed::renderImguiShell(ren);
        const bool ok = br::saveScreenshot(ren, shotPath);
        ed::shutdownImguiShell();
        ed::clearMinimap();
        gFont.destroy();
        unitAtlas.destroy();
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        std::printf("кадр: %s\n", ok ? "сохранён" : "ошибка");
        return ok ? 0 : 2;
    }

    std::uint64_t frames = 0;
    std::uint64_t lastAutosaveMs = SDL_GetTicks();
    bool painting = false;   // левая кнопка удерживается

    ed::EditorRuntime runtime;
    runtime.ren = ren;
    runtime.window = win;
    runtime.content = &content;
    runtime.rules = &rules;
    runtime.catalog = &catalog;
    runtime.atlas = &atlas;
    runtime.unitAtlas = &unitAtlas;
    runtime.files = &files;
    runtime.painting = &painting;

    while (running) {
        ed::pollEditorEvents(runtime);

        // Результат системного диалога (приходит из callback).
        files.poll();

        if (!files.modalOpen() && !ed::dialogPending()) {
            const bool* keys = SDL_GetKeyboardState(nullptr);
            const float step = 6.0f * float(gCam.zoom);
            if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) gCam.x -= step;
            if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) gCam.x += step;
            if (keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_W]) gCam.y -= step;
            if (keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_S]) gCam.y += step;
            clampCamera(gCam, map);
        }

        // Смена набора тайлов: перечитываем файл и пересобираем атлас.
        if (!gPendingTileset.empty()) {
            const std::string nextId = gPendingTileset;
            gPendingTileset.clear();
            if (applyTilesetSwitch(ren, atlas, content, nextId)) {
                setField(gTileset, "id", nextId);
                int idx = 0;
                for (int i = 0; i < kTilesetCount; ++i)
                    if (kTilesets[i].id == nextId) idx = i;
                setField(gTileset, "name", kTilesets[idx].name);
                setField(gTileset, "file",
                         std::string("tilesets/") + nextId + ".png");
                applySection(map, 5, gTileset);
                if (!gValidTiles.empty() &&
                    std::find(gValidTiles.begin(), gValidTiles.end(),
                              gEdit.brush) == gValidTiles.end())
                    gEdit.brush = gValidTiles.front();
                gEdit.paletteFirst = SDL_clamp(
                    gEdit.paletteFirst, 0,
                    std::max(0, int(gValidTiles.size()) -
                                    kPalCols * kPalRows));
                gEdit.doc.status = "набор тайлов сменён";
            } else {
                gEdit.doc.status =
                    "ошибка: не удалось загрузить набор " + nextId;
            }
        }

        if (gEdit.imguiShell) {
            ed::beginImguiShellFrame();
            ed::drawImguiShell(imguiDeps);
        }
        ed::drawEditorScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map,
                  gCam, SDL_GetTicks(), int(frames), files);
        if (gEdit.imguiShell) ed::renderImguiShell(ren);
        SDL_RenderPresent(ren);
        ++frames;
        const std::uint64_t nowMs = SDL_GetTicks();
        if (gEdit.doc.dirty && nowMs - lastAutosaveMs >= 15000) {
            lastAutosaveMs = nowMs;
            std::string aerr;
            if (ed::writeAutosave(gEdit.doc, autosaveDir, &aerr)) {
                gEdit.doc.status = "черновик автосохранён";
            } else {
                gEdit.doc.status = "ошибка автосохранения: " + aerr;
            }
        }
        SDL_Delay(16);
    }

    ed::clearAutosave(autosaveDir);
    ed::shutdownImguiShell();
    ed::clearMinimap();
    gFont.destroy();
    unitAtlas.destroy();
    atlas.destroy();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
