// game/main — точка входа игры brgame.
//
// Собирает путь запуска: разбор аргументов (game/cli_options), загрузка
// данных (br::loadContent), автономные проверки (game/headless_runner,
// game/cli_tests), RAII для SDL (game/sdl_runtime), отладочные демо-флаги
// (applyDebugOptions) и интерактивная сессия (game/session).
//
// Зависимости: SDL3, brcore, brrender, game/*.
// Ассеты ищутся относительно текущего каталога: запускать из папки port/.
#include <SDL3/SDL.h>

#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif
#include <cstdlib>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/assets.h"
#include "core/file_io.h"
#include "core/map.h"
#include "core/mission.h"
#include "core/sprites.h"
#include "core/content.h"
#include "core/content_validate.h"
#include "data/game_content.h"
#include "data/level_json.h"
#include "data/savegame.h"
#include "game/keys.h"
#include "game/camera.h"
#include "game/selection.h"
#include "game/cli_tests.h"
#include "core/resources.h"
#include "core/fog.h"
#include "core/group.h"
#include "core/sim.h"
#include "core/rules.h"
#include "core/units.h"
#include "core/terrain.h"
#include "render/atlas.h"
#include "render/corpses.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/screenshot.h"
#include "render/world_view.h"
#include "ui/hud.h"
#include "ui/hud_minimap.h"
#include "ui/menu.h"
#include "ui/cursors.h"
#include "ui/intro.h"
#include "ui/missions.h"
#include "ui/research.h"
#include "ui/settings.h"
#include "ui/ui_config.h"
#include "game/sdl_runtime.h"
#include "game/cli_options.h"
#include "game/headless_runner.h"
#include "game/build_info.h"
#include "game/menu_demo.h"
#include "game/session.h"
#include "render/audio.h"
#include "render/sound.h"
#include "render/units.h"

namespace {

// Меню загрузки с крестиком удаления. Возвращает false, если игрок ушёл
// назад или сохранений не осталось.
bool chooseSaveSlot(SDL_Renderer* ren, br::FontAtlas& font,
                    const std::function<void()>& background,
                    std::string& selectedPath) {
    for (;;) {
        const std::vector<br::data::SaveSlotInfo> slots =
            br::data::listSaveSlots();
        std::vector<br::MenuItem> items;
        std::vector<br::data::SaveSlotInfo> found;
        for (const auto& s : slots) {
            if (!s.exists) continue;
            items.push_back({s.title, !s.broken, true});
            found.push_back(s);
        }
        if (items.empty()) return false;
        items.push_back({"Назад", true, false});

        int deleteIndex = -1;
        const int choice =
            br::runMenu(ren, font, "ЗАГРУЗИТЬ ИГРУ", "X — удалить", items,
                        true, background, &deleteIndex);
        if (choice == -2 && deleteIndex >= 0 &&
            std::size_t(deleteIndex) < found.size()) {
            const br::data::SaveSlotInfo& s =
                found[std::size_t(deleteIndex)];
            const std::vector<br::MenuItem> confirm = {{"Да", true, false},
                                                       {"Нет", true, false}};
            const int yes = br::runMenu(
                ren, font, "УДАЛИТЬ СОХРАНЕНИЕ?", s.title, confirm, true,
                background);
            if (yes == 0)
                br::data::deleteSaveSlot(s.path, s.screenshot);
            continue;
        }
        if (choice < 0 || std::size_t(choice) >= found.size())
            return false;
        selectedPath = found[std::size_t(choice)].path;
        return true;
    }
}

}  // namespace

// Точка входа игры.
//
// Аргументы:
//   --map <путь>    карта .brmap (по умолчанию w101_s4)
//   --shot <путь>   отрисовать кадр и сохранить в BMP
//   --zoom <1..4>   начальный зум
//   --camera X Y    начальная позиция камеры в пикселях мира
//
// Логика:
//   1. Разбор аргументов, загрузка карты.
//   2. Определение файла тайлов по набору карты, загрузка, сборка атласа.
//   3. Печать сводки.
//   4. Режим скриншота либо цикл с обработкой клавиш.
//
// Выход: 0 успех, 1 ошибка загрузки или SDL, 2 не удался скриншот.
int main(int argc, char** argv) {
#ifdef _WIN32
    // Консоль Windows по умолчанию в CP866, а текст у нас
    // в UTF-8 — переключаем вывод и ввод.
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
#endif
    LaunchOptions o = parseArgs(argc, argv);
    gDebugCells = o.debugCells;

    if (o.help) {
        std::printf(
            "Чёрный Ворон — ремастер RTS (C++20/SDL3)\n"
            "\n"
            "Запуск:\n"
            "  blackraven --level 1 [--campaign human|kung]\n"
            "  blackraven --level 5          подземелье\n"
            "  blackraven --map FILE.brmap   старая карта\n"
            "  blackraven --list-levels      каталог уровней\n"
            "\n"
            "Отладка и снимки:\n"
            "  --shot FILE.bmp   кадр и выход\n"
            "  --warmup N        прогнать N тиков перед кадром\n"
            "  --save FILE       сохранить состояние\n"
            "  --load FILE       загрузить состояние\n"
            "  --headless N      прогнать N тиков без окна\n"
            "  --*-test          автономные проверки (см. ctest)\n"
            "\n"
            "Управление: WASD/стрелки/край — камера, СКМ — панорама,\n"
            "колесо — зум, ЛКМ — выбор, ПКМ — приказ, Ctrl+1..9 — группы,\n"
            "Shift+ЛКМ по найму — +5, F5/F6 — сейв/загрузка, Esc — пауза.\n");
        return 0;
    }

    const std::string kManifestPath = "assets/manifest.json";
    br::AssetManifest bootManifest;
    if (auto m = br::loadManifest(kManifestPath)) {
        bootManifest = std::move(*m);
    } else {
        std::printf("манифест: %s\n", m.error().message.c_str());
    }
    if (!o.modsList.empty()) bootManifest.mods = o.modsList;

    // --list-levels: каталог кампании без запуска окна и звука.
    if (o.listLevels) {
        std::vector<br::LevelFile> levels;
        const std::string err = br::data::scanLevels(bootManifest, levels);
        if (!err.empty()) {
            std::printf("%s\n", err.c_str());
            return 1;
        }
        std::printf("Уровней: %zu\n", levels.size());
        for (const br::LevelFile& lf : levels) {
            std::printf("  %-5s %2d  %-10s  %s  %s\n", lf.campaign.c_str(),
                        lf.number, lf.name.c_str(),
                        lf.underground() ? "подземелье" : "поверхность",
                        lf.endCondition.c_str());
        }
        return 0;
    }

    // --level N: путь собирается из номера и кампании.
    std::string levelPath = o.levelPath;
    if (levelPath.empty() && o.levelNumber > 0) {
        levelPath = br::data::levelPath(bootManifest, o.campaign,
                                        o.levelNumber);
    }
    // Настройки интерфейса: окно, шрифт, геометрия панели (ui/ui_config).
    {
        std::string uiPath = br::resolveAsset(bootManifest, "ui");
        if (uiPath.empty())
            uiPath = br::resolveRelativeAsset(bootManifest, "data/ui.json");
        const std::string uiErr = loadUi(uiPath, gUi, &bootManifest);
        if (!uiErr.empty())
            std::printf("ui: %s (значения по умолчанию)\n", uiErr.c_str());
    }
    kWidth = gUi.windowWidth;
    kHeight = gUi.windowHeight;

    // Настройки игры (громкости, скорость).
    br::GameSettings settings;
    {
        const std::string sErr = br::loadSettings("settings.json", settings);
        if (!sErr.empty())
            std::printf("настройки: %s (по умолчанию)\n", sErr.c_str());
    }
    br::CampaignProgress progress;
    br::loadProgress("progress.json", progress);
    Camera cam;
    cam.zoom = o.zoom;
    syncGameCameraViewport(cam, kWidth, kHeight);
    if (o.cameraGiven) { cam.x = o.camX; cam.y = o.camY; }

    // Всё содержание грузится одним вызовом: манифест, проверка файлов,
    // местность, правила, ресурсы, карта, набор тайлов, юниты и спрайты.
    br::Content content;
    {
        const std::string cErr = br::data::loadGameContent(
            kManifestPath,
            levelPath.empty() ? o.mapPath : levelPath, content, o.modsList);
        if (!cErr.empty()) {
            std::printf("%s\n", cErr.c_str());
            return 1;
        }
        for (const br::LoadError& w : content.warnings)
            std::printf("внимание: %s\n",
                        br::formatError(w).c_str());
        if (!br::validateContent(content, /*strict=*/true, nullptr)) {
            std::fprintf(stderr, "контент повреждён, выход\n");
            return 1;
        }
    }
    br::MapData& map = content.map;
    br::Rules& rules = content.rules;
    br::UnitCatalog& catalog = content.catalog;
    o.mapPath = (content.levelFile.fromJson &&
                 !content.levelFile.path.empty())
                    ? content.levelFile.path
                    : content.mapPath;
    AppState app;


    // Экспорт миссии текущей карты в missions/<id>.json (разовый инструмент).
    if (!o.exportMission.empty()) {
        if (!br::isSafeMissionId(content.mission.id)) {
            std::printf("недопустимый id миссии для экспорта: %s\n",
                        content.mission.id.c_str());
            return 1;
        }
        const std::string path =
            o.exportMission + "/" + content.mission.id + ".json";
        const std::string text = br::dumpMission(content.mission);
        if (!br::writeFileAtomicallyUtf8(path, text)) {
            std::printf("не записать %s\n", path.c_str());
            return 1;
        }
        std::printf("миссия: %s\n", path.c_str());
        return 0;
    }

    // Автономные проверки без окна (sim/headless/move).
    const int headlessCode = runHeadlessMode(o, content, kManifestPath);
    if (headlessCode >= 0) return headlessCode;

    // Живое состояние игры: юниты, здания, маршруты.
    br::SimState sim = br::initSim(content);
    if (!sim.valid) {
        std::printf("симуляция: не удалось собрать состояние\n");
        return 1;
    }
    if (settings.difficult > 0) sim.aiDifficult = 1;

    // Сторона игрока и противника — один раз, чтобы не читать JSON
    // повторно и не привязываться к стороне 0 в отладочных режимах.
    int playerSide = content.mission.human;
    int enemySide = (playerSide == 0) ? 1 : 0;

    // В кампании (JSON-уровни) противник ведёт ИИ. Обычные карты .brmap
    // остаются «спокойными»: это нужно и тестам, и редактору.
    // В интерактивной игре ИИ ведёт все стороны, кроме игрока, — и для
    // JSON-кампании, и для старых .brmap. В тестах initSim оставляет
    // aiEnabled = 0, поэтому детерминизм сценарных проверок не меняется.
    sim.playerSide = playerSide;
    sim.aiEnabled = 1;

    // Загрузка сохранения (--load): состояние, карта и туман заменяются.
    br::FogState fog;
    bool fogLoadedFromSave = false;
    if (!o.loadPath.empty()) {
        auto loadR = br::data::loadGame(sim, content, o.loadPath, &fog,
                                        app.groups);
        if (!loadR) {
            std::printf("загрузка: %s\n",
                        br::formatError(loadR.error()).c_str());
            return 1;
        }
        fogLoadedFromSave = true;
        playerSide = sim.playerSide;
        enemySide = (playerSide == 0) ? 1 : 0;
        std::printf("загружено: тик %d, юнитов %zu\n", sim.tick, sim.units.size());
    }

    // Камера на своих — до тестов и прогрева.
    if (!o.cameraGiven) {
        centerCameraOnPlayer(cam, map, sim, playerSide);
    }

    // Слой видимости: для нового запуска считаем обзор заново.
    if (!fogLoadedFromSave) {
        if (!br::initFog(fog, map.width, map.height)) {
            std::printf("туман: размер карты %dx%d вне 0..%d\n",
                        int(map.width), int(map.height), br::kMaxMapDim);
            return 1;
        }
        br::updateFog(fog, sim, content, playerSide);
    }

    // События загрузки (переносы юнитов) печатаем сразу: первый тик
    // очищает список.
    for (const std::string& ev : sim.events) std::printf("%s\n", ev.c_str());
    sim.events.clear();


    // Отладочные демо-флаги (--raise-demo, --dir-test, --give и др.).
    applyDebugOptions(o, app, sim, content, cam, playerSide, enemySide);
    for (int t = 0; t < o.warmupTicks; ++t) {
        br::stepSim(sim, content);
        br::applyNewBuildings(sim, content);
        br::applyDestroyedBuildings(sim, content);
        br::applyFelledTrees(sim, content);
        br::applyBuiltTiles(sim, content);
        br::applyRazedWalls(sim, content);
    }
    // Туман пересчитываем после прогрева: иначе на кадре (--shot) он
    // остаётся с нулевого тика, а юниты уже сдвинулись.
    if (o.warmupTicks > 0) br::updateFog(fog, sim, content, playerSide);

    // Сохранение после прогрева (--save FILE).
    if (!o.savePath.empty()) {
        auto saveR =
            br::data::saveGame(sim, content, o.savePath, &fog, app.groups);
        if (!saveR) {
            std::printf("сохранение: %s\n",
                        br::formatError(saveR.error()).c_str());
            return 1;
        }
        std::printf("сохранено: %s (тик %d)\n", o.savePath.c_str(), sim.tick);
    }
    if (o.warmupTicks > 0) {
        const br::UnitState* u = nullptr;
        for (const br::UnitState& x : sim.units)
            if (x.id == (app.selection.empty() ? -1 : app.selection.front())) u = &x;
        if (u)
            std::printf("после %d тиков: юнит %d в (%d,%d), действие %d, HP %d, напр. %d\n",
                        o.warmupTicks, u->id, u->x / br::kCellUnits,
                        u->y / br::kCellUnits, int(u->action), u->hp, u->direction);
        for (const br::UnitState& x : sim.units)
            if (!x.alive)
                std::printf("  труп %d в (%d,%d), фаза %d, осталось %d\n", x.id,
                            x.x / br::kCellUnits, x.y / br::kCellUnits, x.corpseView,
                            x.corpseTicks);
        if (o.attackId >= 0) {
            for (const br::UnitState& x : sim.units)
                if (x.id == o.attackId)
                    std::printf("  цель %d: HP %d, %s\n", x.id, x.hp,
                                x.alive ? "жив" : "погиб");
        }

        // Триггеры миссии: сколько сработало и чем кончилось. Нужно и для
        // отладки миссий, и для проверки в --triggers-test.
        int firedTriggers = 0;
        for (const br::Trigger& tg : sim.triggers)
            if (tg.fired) ++firedTriggers;
        const char* outcome = sim.outcome == br::MissionOutcome::Win ? "победа"
                              : sim.outcome == br::MissionOutcome::Lose ? "поражение"
                                                                        : "идёт";
        std::printf("  триггеры: сработало %d из %zu, миссия: %s\n",
                    firedTriggers, sim.triggers.size(), outcome);

        // Здания: сколько всего и есть ли неприменённые записи (отладка).
        std::printf("  зданий: %zu, новых записей: %zu\n", sim.buildings.size(),
                    sim.newBuildings.size());
        if (o.buildX >= 0 && o.buildY >= 0)
            std::printf("  тайл в (%d,%d): %d\n", o.buildX, o.buildY,
                        int(map.tile(std::uint16_t(o.buildX),
                                     std::uint16_t(o.buildY))));
    }


    // Автономные проверки (group..resources) вынесены в game/cli_tests.
    if (!o.cliTest.empty()) {
        const int code = runCliTest(o.cliTest, content, o.simSeed);
        if (code >= 0) return code;
        std::printf("неизвестный тест: %s\n", o.cliTest.c_str());
        return 1;
    }
    // SDL, окно, рендерер и текстуры панели — под RAII (см. sdl_runtime.h).
    SdlRuntime sdl;
    if (!sdl.init(gUi.title.c_str(), kWidth, kHeight)) return 1;
    SDL_Renderer* ren = sdl.ren;
    br::applyDisplaySettings(sdl.win, ren, settings, true);
    br::initCursors(&content.manifest);
    struct CursorGuard {
        ~CursorGuard() { br::shutdownCursors(); }
    } cursorGuard;

    // Атлас трупов: спрайты из wmisc.dat.
    br::CorpseAtlas corpses;
    bool corpseOk = corpses.build(ren, content.corpses);
    if (!corpseOk) std::printf("трупы: атлас не собран\n");

    // Атлас эффектов/снарядов: у каждого спрайта свой PNG или wmisc.dat.
    br::EffectAtlas effectAtlas;
    bool effectOk = effectAtlas.build(ren, content.effects);
    if (!effectOk) std::printf("эффекты: атлас не собран\n");

    br::FontAtlas hudFont;
    bool hudFontOk = hudFont.load(ren, gUi.fontPath.c_str());
    if (!hudFontOk) std::printf("шрифт: не загружен\n");

    br::TileAtlas atlas;
    // Тайлы — только PNG-лист набора (sprites/tiles/w?land.png).
    if (!buildTileAtlas(ren, atlas, content)) {
        std::printf("атлас: %s\n", SDL_GetError());
        return 1;
    }

    br::UnitAtlas unitAtlas;
    if (!unitAtlas.build(ren, catalog, "assets/sprites/units")) {
        std::printf("атлас юнитов: %s\n", SDL_GetError());
        return 1;
    }

    clampCamera(cam, map);

    BuildPreview buildPreview;

    // Отладка: --place-demo X,Y сразу включает режим постройки на клетке.
    if (o.placeX >= 0 && o.placeY >= 0) {
        if (const br::BuildingInfo* hut =
                content.rules.buildingByKey("hut")) {
            buildPreview.type = hut->id;
            buildPreview.size = 2;
            buildPreview.cx = o.placeX;
            buildPreview.cy = o.placeY;
            buildPreview.ok =
                br::canPlaceBuilding(sim, content, hut->id, o.placeX,
                                     o.placeY, playerSide);
            std::printf("демо: предпросмотр избы в (%d,%d): %s\n", o.placeX, o.placeY,
                        buildPreview.ok ? "можно" : "нельзя");
        }
    }

    // Отладка: снимок экранов меню (без интерактива).
    if (!o.menuShot.empty() || !o.pauseShot.empty()) {
        const bool pause = o.pauseShot.empty() == false;
        std::vector<br::MenuItem> items;
        if (pause) {
            items = {{"Продолжить"}, {"В главное меню"}, {"Выход из игры"}};
        } else {
            items = {{"Новая игра"}, {"Миссии"}, {"Настройки"}, {"Выход"}};
        }
        br::drawMenu(ren, hudFont, pause ? "ПАУЗА" : "ЧЕРНЫЙ ВОРОН",
                     content.mission.name, items, 0, pause);
        const std::string path = pause ? o.pauseShot : o.menuShot;
        if (!br::saveScreenshot(ren, path)) return 1;
        std::printf("кадр меню: сохранён\n");
        return 0;
    }

    if (!o.settingsShot.empty()) {
        br::GameSettings st;
        br::loadSettings("settings.json", st);
        br::drawSettings(ren, hudFont, st, 0);
        if (!br::saveScreenshot(ren, o.settingsShot)) return 1;
        std::printf("кадр настроек: сохранён\n");
        return 0;
    }

    if (!o.missionsShot.empty()) {
        const std::vector<br::MissionEntry> list =
                    br::listMissions(&content.manifest);
        br::drawMissionSelect(ren, hudFont, list, 0);
        if (!br::saveScreenshot(ren, o.missionsShot)) return 1;
        std::printf("кадр миссий: сохранён\n");
        return 0;
    }

    if (!o.endShot.empty()) {
        br::EndMenu endMenu;
        endMenu.open(true);
        endMenu.draw(ren, hudFont, content.mission.name);
        if (!br::saveScreenshot(ren, o.endShot)) return 1;
        std::printf("кадр итога: сохранён\n");
        return 0;
    }

    if (!o.researchShot.empty()) {
        br::drawResearch(ren, hudFont, sim, content, playerSide, 0);
        if (!br::saveScreenshot(ren, o.researchShot)) return 1;
        std::printf("кадр исследований: сохранён\n");
        return 0;
    }

    if (!o.shotPath.empty()) {

        o.noMusic = true;
        std::printf("  камера: %.0f, %.0f, зум %d\n", cam.x, cam.y, cam.zoom);
        const std::vector<int> groupBadges =
            unitGroupBadges(app, sim);
        if (o.showFog && !o.noFog && !settings.fogOfWar)
            br::fogUseExploredAsVisible(fog);
        drawScene(ren, atlas, unitAtlas, catalog, map, sim, app.selection, cam,
                  o.dbgWater < 0
                      ? SDL_GetTicks()
                      : std::uint64_t(o.dbgWater) * 200u,
                  o.dbgStep < 0 ? 0 : o.dbgStep,
                  rules, corpseOk ? &corpses : nullptr, content.corpses,
                  &fog, o.showFog && !o.noFog,
                  content.buildings, content.buildingMask, content.buildingFrames,
                  hudFontOk ? &hudFont : nullptr,
                  effectOk ? &effectAtlas : nullptr, &content.effects,
                  &groupBadges,
                  app.selectedBuilding, true, true, true, -1, -1,
                  content.spells.maxMana, settings.unitSpriteOffsetY);
        if (hudFontOk)
            drawHud(ren, hudFont, sim, app.selection, catalog, rules,
                    groupOfSelection(app), playerSide, std::string(),
                    content.spells.maxMana);
        if (hudFontOk) {
            const br::KeyConfig shotKeys = br::defaultKeys();
            UiContext uiCtx;
            uiCtx.viewW = kWidth;
            uiCtx.viewH = kHeight;
            uiCtx.cmdPage = app.cmdPage;
            uiCtx.pendingOrder = app.pendingOrder;
            uiCtx.pendingPath = app.pendingPath;
            uiCtx.pendingWall = app.pendingWall;
            uiCtx.pendingSpell = app.pendingSpell;
            uiCtx.boxActive = app.boxActive;
            uiCtx.boxDragging = app.boxDragging;
            uiCtx.boxX0 = app.boxX0;
            uiCtx.boxY0 = app.boxY0;
            uiCtx.boxX1 = app.boxX1;
            uiCtx.boxY1 = app.boxY1;
            drawUi(ren, hudFont, sim, app.selection, catalog, rules, unitAtlas,
                   app.selectedBuilding, &content, &atlas, playerSide, sdl.hud,
                   (o.showFog && !o.noFog) ? &fog : nullptr, &shotKeys,
                   uiCtx);
        }
        // Миникарта — поверх панели, как в session::render(): иначе чёрная
        // колонка HUD закрывает её и кадр не совпадает с игрой.
        drawMinimap(ren, gUi.minimap, content, sim, fog, cam.zoom, cam.x,
                    cam.y, playerSide, kWidth, kHeight);
        if (std::getenv("BR_UNIT_DUMP")) {
            for (const br::UnitState& u : sim.units)
                std::printf("юнит %d тип %d клетка (%d,%d) напр %d действие %d кадр %d"
                            " внутри %d фаза %d\n",
                            u.id, u.type, u.x / br::kCellUnits, u.y / br::kCellUnits,
                            u.direction, int(u.action),
                            content.catalog.byId(u.type)
                                ? br::unitFrameIndex(*content.catalog.byId(u.type),
                                                     u.direction, 0, false)
                                : -1,
                            u.inside ? 1 : 0, u.harvestPhase);
            for (const br::UnitState& u : sim.units)
                if (u.type == 24 && content.catalog.byId(u.type)) {
                    const SDL_FRect r = unitAtlas.srcRect(
                        u.type, br::unitFrameIndex(*content.catalog.byId(u.type),
                                                   u.direction, 0, false));
                    std::printf("  атлас типа 24: x %.0f y %.0f\n", r.x, r.y);
                    break;
                }
        }
        // Брифинг миссии в кадре (как его увидит игрок на старте).
        if (hudFontOk && !o.noBriefing && !content.mission.briefingLines.empty()) {
            std::string lvlLabel = content.mission.name;
            if (content.levelFile.fromJson && content.levelFile.number > 0) {
                const std::string sideName =
                    (content.levelFile.campaign == "kung") ? "Кунги" : "Люди";
                lvlLabel = sideName + "-" + std::to_string(content.levelFile.number);
            }
            drawBriefing(ren, hudFont, content.mission.briefingLines,
                         content.mission.name, lvlLabel, sim.aiDifficult,
                         sim.tick / 50,
                         content.levelFile.fromJson
                             ? briefingScreenFor(content.levelFile.campaign,
                                                 content.levelFile.number)
                             : std::string(),
                         0.0f, nullptr, kWidth, kHeight);
        }
        // Предпросмотр стройки: в режиме кадра рисуем его поверх сцены.
        drawBuildPreview(ren, buildPreview, cam, map);
        // Отладка: рамка установки юнита или здания под курсором.
        if (app.debugPlace != 0) {
            float mx = 0.0f;
            float my = 0.0f;
            SDL_GetMouseState(&mx, &my);
            int dcx = 0;
            int dcy = 0;
            if (mx == 0.0f && my == 0.0f) {
                // В режиме кадра мыши нет — показываем центр экрана.
                screenToCell(float(kWidth) * 0.5f, float(kHeight) * 0.5f, cam,
                             map, dcx, dcy);
            } else {
                screenToCell(mx, my, cam, map, dcx, dcy);
            }
            int size = 1;
            if (app.debugPlace == 2) {
                if (const br::BuildingInfo* bi =
                        content.rules.building(app.debugPlaceType))
                    size = bi->size;
            }
            drawPlacementFrame(ren, cam, map, dcx, dcy, size, true);
        }
        const bool ok = br::saveScreenshot(ren, o.shotPath);
        std::printf("кадр: %s\n", ok ? "сохранён" : "ошибка");
        return ok ? 0 : 2;
    }

    // Музыка: список WAV из реестра, запуск первого трека.
    br::MusicPlayer music;
    br::SoundPlayer menuSound;
    if (menuSound.init(4)) {
        menuSound.load(content.sounds);
        menuSound.setVolume(settings.soundVolume);
    }
    std::vector<std::string> trackFiles;
    std::vector<br::MusicTrackInfo> trackCatalog;
    int trackIndex = -1;
    if (!o.noMusic) {
        br::json::Value tracks;
        std::string tracksErr;
        std::string tracksPath = br::resolveAsset(content.manifest, "tracks");
        if (tracksPath.empty())
            tracksPath =
                br::resolveRelativeAsset(content.manifest, "data/tracks.json");
        if (br::json::parseFile(tracksPath, tracks, tracksErr)) {
            if (const br::json::Value* list = tracks.find("tracks")) {
                for (const br::json::Value& t : list->items()) {
                    const br::json::Value* f = t.find("wav");
                    if (!f) continue;
                    br::MusicTrackInfo info;
                    info.path = "assets/music/" + f->asString();
                    const br::json::Value* title = t.find("title");
                    const br::json::Value* name = t.find("name");
                    info.title = title ? title->asString()
                                 : (name ? name->asString() : f->asString());
                    const br::json::Value* idVal = t.find("id");
                    info.id = idVal ? idVal->asInt(int(trackFiles.size()))
                                    : int(trackFiles.size());
                    trackFiles.push_back(info.path);
                    trackCatalog.push_back(std::move(info));
                }
            }
        }
        if (!trackFiles.empty() && settings.musicMode != 2 && music.init()) {
            const int n = int(trackFiles.size());
            int idx = 0;
            if (settings.musicShuffle && n > 1)
                idx = int(SDL_GetPerformanceCounter() % std::uint64_t(n));
            else if (settings.musicMode == 1)
                idx = ((settings.musicTrack % n) + n) % n;
            else
                idx = br::resolveAutoTrackIndex(trackCatalog, content.levelFile.music);
            trackIndex = idx;
            music.setVolume(settings.musicVolume);
            const bool loopSingle =
                !settings.musicAutoNext && settings.musicLoop;
            if (music.playWav(trackFiles[std::size_t(trackIndex)], loopSingle))
                std::printf("музыка: %s\n", music.currentTrack().c_str());
            else
                std::printf("музыка: не удалось запустить %s\n",
                            trackFiles[std::size_t(trackIndex)].c_str());
        } else if (settings.musicMode == 2) {
            std::printf("музыка: выключена в настройках\n");
        } else if (trackFiles.empty()) {
            std::printf("музыка: реестр пуст\n");
        } else {
            std::printf("музыка: звуковое устройство недоступно\n");
        }
    }

    // Аудио-проверки (fx/fx-unit/music-test) — выходят сразу.
    const int audioCode = runAudioTestMode(o, music, rules, trackFiles);
    if (audioCode >= 0) return audioCode;

    // Главное меню — только при обычном запуске (без отладочных ключей),
    // чтобы сценарии и проверки стартовали сразу в миссии.
    const bool plainStart =
        hudFontOk && !o.cameraGiven && o.warmupTicks == 0 &&
        o.selectId < 0 && o.attackId < 0 && o.groupNum == 0 &&
        o.dirTest < 0 && o.orderX < 0 && o.orderAllX < 0 &&
        o.harvestX < 0 && o.buildX < 0 && o.placeX < 0 &&
        o.giveMoney == 0 && o.giveWood == 0 && !o.raiseDemo && !o.fxDemo;

    if (!plainStart) {
        GameSession session(ren, atlas, unitAtlas, corpses, corpseOk,
                            effectAtlas, hudFont, hudFontOk, sim, content, map,
                            rules, catalog, cam, fog, buildPreview, music,
                            trackFiles, trackIndex, trackCatalog, playerSide, enemySide,
                            settings, o, sdl.hud, app);
        session.run();
        return 0;
    }

    // Перезагрузка под другую карту: содержание и атласы.
    auto reloadForMap = [&](const std::string& mapPath) -> bool {
        const std::string prevTilesetId = content.tilesetId;
        const std::string prevTilesetPath = content.tilesetPath;
        // Всегда перечитываем с диска: content.map.tiles мог быть изменён
        // пнями, руинами, дорогами и постройками прошлой партии.
        const std::string err = br::data::loadGameContent(
            kManifestPath, mapPath, content, o.modsList);
        if (!err.empty()) {
            std::printf("%s\n", err.c_str());
            return false;
        }
        o.mapPath = (content.levelFile.fromJson &&
                     !content.levelFile.path.empty())
                        ? content.levelFile.path
                        : content.mapPath;
        if (!atlas.texture() || content.tilesetId != prevTilesetId ||
            content.tilesetPath != prevTilesetPath) {
            if (!buildTileAtlas(ren, atlas, content))
                return false;
        }
        if (!corpseOk) corpseOk = corpses.build(ren, content.corpses);
        if (!effectOk) effectOk = effectAtlas.build(ren, content.effects);
        if (!unitAtlas.valid())
            unitAtlas.build(ren, content.catalog, "assets/sprites/units");
        // Авто-режим: тема следует за номером уровня (fsMUS).
        if (settings.musicMode == 0 && !trackFiles.empty() && music.init()) {
            const int idx = br::resolveAutoTrackIndex(trackCatalog, content.levelFile.music);
            trackIndex = idx;
            const bool loopSingle =
                !settings.musicAutoNext && settings.musicLoop;
            music.playWav(trackFiles[std::size_t(idx)], loopSingle);
        }
        return true;
    };

    // Главное меню: «Новая игра» пересобирает состояние и запускает миссию,
    // «Миссии» — выбор карты, «Настройки» — громкость/скорость, «Выход».
    bool skipMenu = false;
    bool needReload = false;

    br::showSplashScreen(ren, gUi.screens.resolve("CROW1.png"), 2500);

    // Живая демо-битва под главным меню (миссия 13 людей, обе стороны — ИИ).
    MenuDemoBattle bgBattle;
    bgBattle.init(ren, kManifestPath, content, o);

    for (;;) {
        if (!skipMenu) {
            const std::vector<br::data::SaveSlotInfo> allSlots =
                br::data::listSaveSlots();
            bool hasSaves = false;
            for (const auto& s : allSlots)
                if (s.exists) hasSaves = true;
            const br::data::SaveSlotInfo latestSave =
                br::data::latestSaveSlot();
            const bool canContinue =
                latestSave.exists && !latestSave.broken;

            std::vector<br::MenuItem> items;
            if (canContinue) items.push_back({"Продолжить"});
            items.push_back({"Новая игра"});
            items.push_back({"Загрузить", hasSaves});
            items.push_back({"Миссии"});
            items.push_back({"Интро"});
            items.push_back({"Музыка", !trackCatalog.empty()});
            items.push_back({"Настройки"});
            items.push_back({"Настройки поведения"});
            items.push_back({"Титры"});
            items.push_back({"Выход"});

            auto drawMenuBg = [&]() {
                bgBattle.updateAndDraw(ren, settings,
                                       corpseOk ? &corpses : nullptr,
                                       effectOk ? &effectAtlas : nullptr);
            };

            const int choice = br::runMenu(ren, hudFont, "ЧЕРНЫЙ ВОРОН",
                                           br::mainMenuBuildLabel(), items,
                                           false,
                                           bgBattle.valid()
                                               ? std::function<void()>(drawMenuBg)
                                               : nullptr);
            if (choice < 0) return 0;
            const int idx = canContinue ? 1 : 0;
            if (choice == idx) {
                // Новая игра: выбор стороны.
                const std::vector<br::MenuItem> sideItems = {
                    {"Люди"}, {"Кунги"}, {"Назад"}};
                const int sideChoice = br::runMenu(
                    ren, hudFont, "НОВАЯ ИГРА", "Выберите сторону",
                    sideItems, true,
                    bgBattle.valid() ? std::function<void()>(drawMenuBg)
                                : nullptr);
                if (sideChoice < 0 || sideChoice == 2) continue;

                const std::string chosenCampaign =
                    (sideChoice == 1) ? "kung" : "human";
                const std::string firstPath = br::data::levelPath(
                    content.manifest, chosenCampaign, 1);
                if (reloadForMap(firstPath)) {
                    progress.lastCampaign = chosenCampaign;
                    progress.lastLevel = 1;
                    br::saveProgress("progress.json", progress);
                    skipMenu = true;
                    needReload = false;
                }
                continue;
            }
            if (choice == idx + 1 || (canContinue && choice == 0)) {
                // «Продолжить» загружает самый свежий валидный сейв,
                // «Загрузить» даёт выбрать слот вручную.
                const bool continuing = canContinue && choice == 0;
                std::string loadPath;
                if (continuing) {
                    loadPath = latestSave.path;
                } else if (!chooseSaveSlot(
                               ren, hudFont,
                               bgBattle.valid()
                                   ? std::function<void()>(drawMenuBg)
                                   : nullptr,
                               loadPath)) {
                    continue;
                }

                app = AppState{};
                buildPreview = BuildPreview{};
                auto loadR = br::data::loadGame(
                    sim, content, loadPath, &fog, app.groups);
                if (!loadR) {
                    std::printf("загрузка: %s\n",
                                br::formatError(loadR.error()).c_str());
                    continue;
                }
                if (continuing)
                    std::printf("продолжение: загружен %s (тик %d)\n",
                                loadPath.c_str(), sim.tick);
                if (content.levelFile.fromJson &&
                    content.levelFile.number > 0) {
                    o.mapPath = br::data::levelPath(
                        content.manifest, content.levelFile.campaign,
                        content.levelFile.number);
                    content.mapPath = o.mapPath;
                } else if (!content.mapPath.empty()) {
                    // Произвольная .brmap: путь сохранён в meta нового сейва,
                    // иначе остаётся от текущей загрузки.
                    o.mapPath = content.mapPath;
                } else if (!content.levelFile.path.empty()) {
                    o.mapPath = content.levelFile.path;
                    content.mapPath = o.mapPath;
                }

                if (!buildTileAtlas(ren, atlas, content)) {
                    std::printf("атлас: не удалось собрать для сохранения\n");
                    continue;
                }
                br::applyNewBuildings(sim, content);
                br::applyDestroyedBuildings(sim, content);
                sim.rebuildOccupancy();

                playerSide = sim.playerSide;
                enemySide = (playerSide == 0) ? 1 : 0;
                if (!o.cameraGiven) {
                    // Зум карты из настроек (1x..4x).
                    cam.zoom = std::clamp(settings.mapZoom, 1, 4);
                    centerCameraOnPlayer(cam, map, sim, playerSide);
                }

                if (settings.musicMode == 0 && !trackFiles.empty() &&
                    music.init()) {
                    const int idx =
                        br::resolveAutoTrackIndex(trackCatalog, content.levelFile.music);
                    trackIndex = idx;
                    const bool loopSingle =
                        !settings.musicAutoNext && settings.musicLoop;
                    music.playWav(trackFiles[std::size_t(idx)], loopSingle);
                }

                GameSession session(
                    ren, atlas, unitAtlas, corpses, corpseOk, effectAtlas,
                    hudFont, hudFontOk, sim, content, map, rules, catalog,
                    cam, fog, buildPreview, music, trackFiles, trackIndex,
                    trackCatalog, playerSide, enemySide, settings, o, sdl.hud, app);
                const int rc = session.run();
                if (rc == 0) return 0;
                if (rc == 2) {
                    skipMenu = true;
                    // «Начать с начала»: content мог быть изменён пнями,
                    // дорогами, постройками и руинами — перезагружаем его
                    // с диска, а не только SimState.
                    needReload = true;
                } else if (rc == 3) {
                    const std::string nextPath = br::data::levelPath(
                        content.manifest, content.levelFile.campaign,
                        content.levelFile.number + 1);
                    if (reloadForMap(nextPath)) {
                        skipMenu = true;
                        needReload = false;
                    }
                }
                continue;
            }
            if (choice == idx + 2) {
                std::printf("меню: ветка «Миссии»\n");
                const std::vector<br::MissionEntry> list =
                    br::listMissions(&content.manifest);
                const int midx = br::runMissionSelect(ren, hudFont, list, -1);
                if (midx >= 0 &&
                    reloadForMap(list[std::size_t(midx)].mapPath)) {
                    skipMenu = true;
                    needReload = false;
                }
                continue;
            }
            if (choice == idx + 3) {
                br::runIntro(ren, hudFont, music,
                             settings.musicVolume > 0, &content.manifest);
                continue;
            }
            if (choice == idx + 4) {
                if (br::runTrackSelect(ren, hudFont, settings, &music,
                                       trackCatalog)) {
                    br::saveSettings("settings.json", settings);
                    if (!trackFiles.empty()) {
                        const int n = int(trackFiles.size());
                        trackIndex =
                            ((settings.musicTrack % n) + n) % n;
                    }
                }
                continue;
            }
            if (choice == idx + 5) {
                br::runSettings(ren, hudFont, settings, &music,
                                &menuSound, trackCatalog,
                                content.levelFile.music);
                br::applyDisplaySettings(sdl.win, ren, settings, true);
                br::applySettings(settings, &music, &menuSound);
                br::saveSettings("settings.json", settings);
                // Запуск трека при смене режима делает сам экран настроек
                // (ui/settings.cpp); здесь синхронизируем индекс.
                if (!trackFiles.empty()) {
                    const int n = int(trackFiles.size());
                    trackIndex = ((settings.musicTrack % n) + n) % n;
                }
                continue;
            }
            if (choice == idx + 6) {
                // Отдельный пункт меню: только поведение крестьян, без
                // общих настроек звука/экрана.
                if (br::runPeasantSettings(ren, hudFont, settings))
                    br::saveSettings("settings.json", settings);
                continue;
            }
            if (choice == idx + 7) {
                const std::string creditsPath = br::resolveRelativeAsset(
                    content.manifest, "data/credits.txt");
                br::runCredits(ren, hudFont, creditsPath);
                continue;
            }
            return 0;
        }
        skipMenu = false;

        if (needReload) {
            // Текущая карта важнее «уровня по номеру»: после загрузки сейва
            // другой миссии content.levelFile.path мог остаться от прежней
            // карты, а content.mapPath обновлён loadGame.
            const std::string restartPath =
                !o.restartMapPath.empty()
                    ? o.restartMapPath
                    : (!content.mapPath.empty()
                           ? content.mapPath
                           : (!content.levelFile.path.empty()
                                  ? content.levelFile.path
                                  : o.mapPath));
            if (!reloadForMap(restartPath)) return 1;
            o.restartMapPath.clear();
            invalidateMinimapCache();
        }
        needReload = true;

        // Стороны берём из выбранной миссии.
        playerSide = content.mission.human;
        enemySide = (playerSide == 0) ? 1 : 0;

        sim = br::initSim(content);
        if (!sim.valid) {
            std::printf("симуляция: не удалось собрать состояние\n");
            return 1;
        }
        sim.playerSide = playerSide;
        sim.aiEnabled = 1;
        if (settings.difficult > 0) sim.aiDifficult = 1;
        app = AppState{};
        buildPreview = BuildPreview{};
        if (!o.cameraGiven) {
            // Зум карты из настроек (1x..4x).
            cam.zoom = std::clamp(settings.mapZoom, 1, 4);
            centerCameraOnPlayer(cam, map, sim, playerSide);
        }
        if (!br::initFog(fog, map.width, map.height)) {
            std::printf("туман: размер карты %dx%d вне 0..%d\n",
                        int(map.width), int(map.height), br::kMaxMapDim);
            return 1;
        }
        br::updateFog(fog, sim, content, playerSide);

        if (content.levelFile.fromJson && content.levelFile.number > 0) {
            const std::string artPath = briefingScreenFor(
                content.levelFile.campaign, content.levelFile.number);
            if (!artPath.empty())
                br::showSplashScreen(ren, artPath, 5000);
        }

        GameSession session(ren, atlas, unitAtlas, corpses, corpseOk,
                            effectAtlas, hudFont, hudFontOk, sim, content, map,
                            rules, catalog, cam, fog, buildPreview, music,
                            trackFiles, trackIndex, trackCatalog, playerSide, enemySide,
                            settings, o, sdl.hud, app);
        const int rc = session.run();
        // Сессия сохраняет настройки сама (Alt+Enter, пауза → настройки),
        // поэтому меню должно перечитать файл, иначе «Экран» покажет старое
        // значение, а окно останется полноэкранным.
        br::loadSettings("settings.json", settings);
        if (sim.outcome == br::MissionOutcome::Lose)
            br::showSplashScreen(ren,
                                 gUi.screens.resolve(gUi.screens.defeat),
                                 6000);

        if (br::finalCampaignVictory(content, sim.outcome)) {
            br::runFinale(ren, hudFont, music,
                          settings.musicVolume > 0,
                          content.levelFile.campaign == "kung",
                          &content.manifest);
        }
        if (sim.outcome == br::MissionOutcome::Win &&
            content.levelFile.fromJson) {
            const int nextNum =
                std::min(99, std::max(1, content.levelFile.number + 1));
            if (content.levelFile.campaign == "kung")
                progress.kungUnlocked =
                    std::max(progress.kungUnlocked, nextNum);
            else
                progress.humanUnlocked =
                    std::max(progress.humanUnlocked, nextNum);
            progress.lastCampaign = content.levelFile.campaign;
            progress.lastLevel = nextNum;
            br::saveProgress("progress.json", progress);
        }
        if (rc == 0) return 0;          // выход из игры
        if (rc == 2) {
            skipMenu = true;            // «Заново» — сразу миссия
            needReload = true;          // content перезагрузить с диска
        }
        if (rc == 3) {
            const std::string nextPath = br::data::levelPath(
                content.manifest, content.levelFile.campaign,
                content.levelFile.number + 1);
            if (reloadForMap(nextPath)) {
                skipMenu = true;
                needReload = false;
            }
        }
        // rc == 1 — «В главное меню»: цикл начнётся с меню.
    }
    return 0;
}
