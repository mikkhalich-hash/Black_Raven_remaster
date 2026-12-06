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
#include <string>

#include "core/json.h"
#include "core/assets.h"
#include "core/file_io.h"
#include "core/map.h"
#include "core/sprites.h"
#include "core/content.h"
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
#include "core/tileset.h"
#include "render/atlas.h"
#include "render/corpses.h"
#include "render/font.h"
#include "render/scene.h"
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
#include "game/session.h"
#include "render/audio.h"
#include "render/sound.h"
#include "render/units.h"

namespace {

// Ищет id здания по ключу в правилах (например, "hut").
//
// Вход: rules; key. Выход: id здания или -1.
int findBuildingId(const br::Rules& rules, const char* key) {
    for (const br::BuildingInfo& bi : rules.buildings)
        if (bi.key == key) return bi.id;
    return -1;
}

// Снимает текущий кадр в BMP.
//
// Вход: ren — рендерер с отрисованным кадром; path — путь к файлу.
// Выход: true при успехе.
// Побочные эффекты: создаёт файл.
bool saveShot(SDL_Renderer* ren, const char* path) {
    SDL_Surface* surf = SDL_RenderReadPixels(ren, nullptr);
    if (!surf) {
        std::printf("не снять кадр: %s\n", SDL_GetError());
        return false;
    }
    const bool ok = SDL_SaveBMP(surf, path);
    SDL_DestroySurface(surf);
    if (!ok) std::printf("не сохранить кадр: %s\n", SDL_GetError());
    return ok;
}


// Применяет отладочные флаги к живому состоянию игры.
//
// Вход: o — параметры запуска; sim — состояние (меняется); content — данные;
//   cam — камера (может быть сдвинута); playerSide/enemySide.
void applyDebugOptions(LaunchOptions& o, br::SimState& sim,
                       br::Content& content, Camera& cam, int playerSide,
                       int enemySide) {
    // Проверка без мыши: выделить юнита, отдать приказ, прокрутить тики.
    if (o.raiseDemo) {
        // Сцена для показа: свой юнит становится некромантом, рядом
        // кладётся труп врага, отдаётся приказ оживления.
        // Дальше обычная отрисовка (можно снять кадр через --shot).
        int mageId = -1;
        int foeId = -1;
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == playerSide && mageId < 0) mageId = u.id;
            if (u.owner == enemySide && foeId < 0) foeId = u.id;
        }
        if (mageId >= 0 && foeId >= 0) {
            int mageX = 0;
            int mageY = 0;
            for (br::UnitState& u : sim.units) {
                if (u.id == mageId) {
                    u.type = 14;
                    u.mana = 64;
                    mageX = u.x;
                    mageY = u.y;
                }
                if (u.id == foeId) {
                    u.x = mageX + br::kCellUnits * 2;
                    u.y = mageY;
                    u.hp = 0;
                    u.alive = false;
                    u.action = br::UnitAction::Dead;
                    u.corpseView = 7;
                    u.corpseTicks = 40;
                }
            }
            br::orderRaise(sim, mageId, foeId);
            std::printf("демо: некромант %d, труп %d\n", mageId, foeId);
        }
    }


    if (o.dirTest >= 0) {
        // Восемь юнитов типа o.dirTest лицом в восемь направлений.
        sim.units.clear();
        for (int d = 0; d < 8; ++d) {
            br::UnitState u{};
            u.id = d;
            u.type = o.dirTest;
            u.owner = 0;
            u.direction = d;
            u.alive = true;
            u.action = br::UnitAction::Idle;
            u.x = (6 + d) * br::kCellUnits + br::kCellUnits / 2;
            u.y = 6 * br::kCellUnits + br::kCellUnits / 2;
            if (const br::UnitStats* st = content.rules.unit(o.dirTest)) {
                u.hp = st->health;
                u.mana = st->mana;
                u.defense = st->defense;
            }
            sim.units.push_back(u);
        }
        cam.x = 6 * float(br::Tileset::kTileSide) * float(cam.zoom) - 40.0f;
        cam.y = 5 * float(br::Tileset::kTileSide) * float(cam.zoom) - 40.0f;
        o.cameraGiven = true;
        std::printf("направления: 0..7 слева направо, тип %d\n", o.dirTest);
    }

    if (o.selectId >= 0) {
        gApp.selection.clear();
        gApp.selection.push_back(o.selectId);
    }
    // Отладка: --cmd-page N — открыть страницу кнопок (1 — стройка, 2 — добыча).
    if (o.cmdPage > 0) gApp.cmdPage = o.cmdPage;
    // Отладка: --select-building N — выбрать здание по id.
    if (o.debugPlace > 0) {
        gApp.debugPlace = o.debugPlace;
        gApp.debugPlaceType = o.debugPlace == 1 ? 4 : 8;
    }
    if (o.buildingId >= 0) {
        for (const br::BuildingState& b : sim.buildings)
            std::printf("здание id %d тип %d\n", b.id, b.type);
        gApp.selectedBuilding = o.buildingId;
    }

    // Отладка: --group-num N записывает выделение в группу N, чтобы номер
    // группы попал в кадр (--shot).
    if (o.groupNum > 0 && !gApp.selection.empty())
        assignGroup(o.groupNum - 1, sim, gApp.selection);

    // Отладка: --give M,W — выдать игроку деньги и лес (для проверок).
    if (o.giveMoney > 0 || o.giveWood > 0) {
        const int side = playerSide;
        if (side >= 0 && side < int(sim.pools.size())) {
            if (o.giveMoney > 0) sim.pools[std::size_t(side)].add(side, content.resources.moneyIndex, o.giveMoney);
            if (o.giveWood > 0) sim.pools[std::size_t(side)].add(side, content.resources.woodIndex, o.giveWood);
            std::printf("выдано: деньги +%d, лес +%d\n", o.giveMoney, o.giveWood);
        }
    }

    // Отладка: --build-demo X,Y — рабочий строит избу с центром в клетке.
    if (o.buildX >= 0 && o.buildY >= 0) {
        const int hutId = findBuildingId(content.rules, "hut");
        int n = 0;
        for (int id : gApp.selection)
            if (hutId >= 0 && br::orderBuild(sim, content, id, hutId, o.buildX, o.buildY))
                ++n;
        std::printf("демо: строить избу получили %d юнит(ов), площадка (%d,%d)\n", n,
                    o.buildX, o.buildY);
    }

    // Отладка: --harvest-demo X,Y — рабочий из выделения добывает клетку.
    if (o.harvestX >= 0 && o.harvestY >= 0) {
        for (int id : gApp.selection) {
            if (br::orderHarvestAt(sim, content, id, o.harvestX, o.harvestY, true) ||
                br::orderHarvestAt(sim, content, id, o.harvestX, o.harvestY, false)) {
                std::printf("демо: юнит %d добывает (%d,%d)\n", id, o.harvestX, o.harvestY);
                break;
            }
        }
    }

    // Отладка: --fx-demo кладёт в состояние летящий снаряд для показа.
    if (o.fxDemo) {
        br::ShotEffect e;
        e.sprite = content.effects.spriteIndex("arrow_hum");
        if (e.sprite < 0) e.sprite = 0;
        e.x0 = 10 * br::kCellUnits;
        e.y0 = 10 * br::kCellUnits;
        e.x1 = 14 * br::kCellUnits;
        e.y1 = 13 * br::kCellUnits;
        e.ticks = 3;
        e.duration = 8;
        sim.effects.push_back(e);
        std::printf("демо: снаряд %d\n", e.sprite);
    }

    // Отладка: --fx-grid — сетка снарядов по направлениям и взрывов.
    if (o.fxGrid) {
        cam.zoom = 4;
        cam.x = -20.0f;
        cam.y = -20.0f;
        auto add = [&](const char* id, int cx, int cy, int frame, bool dir) {
            const int si = content.effects.spriteIndex(id);
            if (si < 0) return;
            br::ShotEffect e;
            e.sprite = si;
            e.frame = frame;
            e.directional = dir;
            e.x0 = e.x1 = cx * br::kCellUnits + br::kCellUnits / 2;
            e.y0 = e.y1 = cy * br::kCellUnits + br::kCellUnits / 2;
            e.duration = 100000;
            sim.effects.push_back(e);
        };
        for (int d = 0; d < 4; ++d)
            add("arrow_hum", 1 + d * 2, 2, d, true);
        for (int d = 0; d < 8; ++d)
            add("stone_catapult", 1 + d * 2, 6, d, true);
        add("cat_boom", 1, 8, 0, false);
        add("cat_boom", 4, 8, 1, false);
        add("cat_boom", 7, 8, 2, false);
        std::printf("демо: сетка эффектов\n");
    }

    // Отладка: --corpse-demo T — убить юнита типа T и показать его труп.
    if (o.corpseDemo >= 0) {
        for (br::UnitState& u : sim.units) {
            if (u.type != o.corpseDemo) continue;
            u.hp = 0;
            u.alive = false;
            u.action = br::UnitAction::Dead;
            u.corpseView = br::corpseViewForType(sim.corpses, u.type);
            u.corpseTicks = br::corpsePhaseTicks(sim.corpses, u.corpseView);
            cam.zoom = 4;
            cam.x = (float(u.x) / float(br::kSubPixel)) * cam.zoom - 640.0f;
            cam.y = (float(u.y) / float(br::kSubPixel)) * cam.zoom - 360.0f;
            o.cameraGiven = true;
            std::printf("демо: труп типа %d, вид %d\n", u.type, u.corpseView);
            break;
        }
    }

    // Отладка: --order-all X,Y отправляет всех своих юнитов в клетку.
    if (o.orderAllX >= 0 && o.orderAllY >= 0) {
        int n = 0;
        for (const br::UnitState& u : sim.units)
            if (u.alive && u.owner == playerSide && br::orderMove(sim, u.id, o.orderAllX, o.orderAllY))
                ++n;
        std::printf("приказ всем: %d юнитов идут в (%d,%d)\n", n, o.orderAllX, o.orderAllY);
    }
    if (o.attackId >= 0 && !gApp.selection.empty()) {
        if (br::orderAttack(sim, gApp.selection.front(), o.attackId))
            std::printf("приказ: юнит %d атакует %d\n", gApp.selection.front(), o.attackId);
        else
            std::printf("приказ: атака %d невозможна\n", o.attackId);
    }
    if (o.orderX >= 0 && o.orderY >= 0 && !gApp.selection.empty()) {
        const int mover = gApp.selection.front();
        if (br::orderMove(sim, mover, o.orderX, o.orderY)) {
            int tx = o.orderX;
            int ty = o.orderY;
            for (const br::UnitState& u : sim.units)
                if (u.id == mover) { tx = u.targetX; ty = u.targetY; }
            if (tx == o.orderX && ty == o.orderY)
                std::printf("приказ: юнит %d идёт в (%d,%d)\n", mover, o.orderX, o.orderY);
            else
                std::printf("приказ: юнит %d идёт в (%d,%d) — рядом с (%d,%d)\n",
                            mover, tx, ty, o.orderX, o.orderY);
        }
        else
            std::printf("приказ: пути в (%d,%d) нет\n", o.orderX, o.orderY);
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
    br::loadManifest(kManifestPath, bootManifest);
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
        const std::string uiErr = loadUi(uiPath, gUi);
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
        for (const std::string& w : content.warnings)
            std::printf("внимание: %s\n", w.c_str());
    }
    br::MapData& map = content.map;
    br::TerrainData& terrain = content.terrain;
    br::Rules& rules = content.rules;
    br::Tileset& tiles = content.tiles;
    br::UnitCatalog& catalog = content.catalog;
    br::UnitSheets& sheets = content.sheets;
    o.mapPath = content.mapPath;


    // Экспорт миссии текущей карты в missions/<id>.json (разовый инструмент).
    if (!o.exportMission.empty()) {
        const std::string path =
            o.exportMission + "/" + content.mission.id + ".json";
        std::FILE* f = br::openFileUtf8(path, "wb");
        if (!f) {
            std::printf("не записать %s\n", path.c_str());
            return 1;
        }
        const std::string text = br::dumpMission(content.mission);
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
        std::printf("миссия: %s\n", path.c_str());
        return 0;
    }

    // Автономные проверки без окна (sim/headless/move).
    const int headlessCode = runHeadlessMode(o, content);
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
        const std::string lerr =
            br::data::loadGame(sim, content, o.loadPath, &fog,
                               gApp.groups);
        if (!lerr.empty()) {
            std::printf("загрузка: %s\n", lerr.c_str());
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
        br::initFog(fog, map.width, map.height);
        br::updateFog(fog, sim, content.rules, playerSide);
    }

    // События загрузки (переносы юнитов) печатаем сразу: первый тик
    // очищает список.
    for (const std::string& ev : sim.events) std::printf("%s\n", ev.c_str());
    sim.events.clear();


    // Отладочные демо-флаги (--raise-demo, --dir-test, --give и др.).
    applyDebugOptions(o, sim, content, cam, playerSide, enemySide);
    for (int t = 0; t < o.warmupTicks; ++t) {
        br::stepSim(sim, content);
        applyNewBuildings(sim, content);
        applyDestroyedBuildings(sim, content);
        applyFelledTrees(sim, content);
        applyBuiltTiles(sim, content);
        applyRazedWalls(sim, content);
    }
    // Туман пересчитываем после прогрева: иначе на кадре (--shot) он
    // остаётся с нулевого тика, а юниты уже сдвинулись.
    if (o.warmupTicks > 0) br::updateFog(fog, sim, content.rules, playerSide);

    // Сохранение после прогрева (--save FILE).
    if (!o.savePath.empty()) {
        const std::string serr =
            br::data::saveGame(sim, content, o.savePath, &fog, gApp.groups);
        if (!serr.empty()) {
            std::printf("сохранение: %s\n", serr.c_str());
            return 1;
        }
        std::printf("сохранено: %s (тик %d)\n", o.savePath.c_str(), sim.tick);
    }
    if (o.warmupTicks > 0) {
        const br::UnitState* u = nullptr;
        for (const br::UnitState& x : sim.units)
            if (x.id == (gApp.selection.empty() ? -1 : gApp.selection.front())) u = &x;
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
                                     std::uint16_t(o.buildY)) & 0x7F));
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
    br::initCursors();
    struct CursorGuard {
        ~CursorGuard() { br::shutdownCursors(); }
    } cursorGuard;

    // Атлас трупов: спрайты из wmisc.dat.
    br::CorpseAtlas corpses;
    const bool corpseOk = corpses.build(ren, content.corpses);
    if (!corpseOk) std::printf("трупы: атлас не собран\n");

    // Атлас эффектов/снарядов: у каждого спрайта свой PNG или wmisc.dat.
    br::EffectAtlas effectAtlas;
    const bool effectOk = effectAtlas.build(ren, content.effects);
    if (!effectOk) std::printf("эффекты: атлас не собран\n");

    br::FontAtlas hudFont;
    bool hudFontOk = hudFont.load(ren, gUi.fontPath.c_str());
    if (!hudFontOk) std::printf("шрифт: не загружен\n");

    br::TileAtlas atlas;
    // Если для набора есть цветной атлас, берём его. Иначе — обычная
    // раскраска по местности (или монохром при --mono-tiles).
    const bool colorPng = o.colorTiles && !content.tilesetColorPath.empty();
    if (!(colorPng && atlas.buildColor(ren, content.tilesetColorPath,
                                       content.tileRects)) &&
        !atlas.build(ren, tiles, terrain, o.colorTiles)) {
        std::printf("атлас: %s\n", SDL_GetError());
        return 1;
    }

    br::UnitAtlas unitAtlas;
    if (!unitAtlas.build(ren, catalog, sheets, o.flipUnits, "assets/sprites/units")) {
        std::printf("атлас юнитов: %s\n", SDL_GetError());
        return 1;
    }

    clampCamera(cam, map);

    BuildPreview buildPreview;

    // Отладка: --place-demo X,Y сразу включает режим постройки на клетке.
    if (o.placeX >= 0 && o.placeY >= 0) {
        const int hutId = findBuildingId(content.rules, "hut");
        if (hutId >= 0) {
            buildPreview.type = hutId;
            buildPreview.size = 2;
            buildPreview.cx = o.placeX;
            buildPreview.cy = o.placeY;
            buildPreview.ok = br::canPlaceBuilding(sim, content, hutId, o.placeX, o.placeY,
                                                   playerSide);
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
        if (!saveShot(ren, path.c_str())) return 1;
        std::printf("кадр меню: сохранён\n");
        return 0;
    }

    if (!o.settingsShot.empty()) {
        br::GameSettings st;
        br::loadSettings("settings.json", st);
        br::drawSettings(ren, hudFont, st, 0);
        if (!saveShot(ren, o.settingsShot.c_str())) return 1;
        std::printf("кадр настроек: сохранён\n");
        return 0;
    }

    if (!o.missionsShot.empty()) {
        const std::vector<br::MissionEntry> list =
                    br::listMissions(&content.manifest);
        br::drawMissionSelect(ren, hudFont, list, 0);
        if (!saveShot(ren, o.missionsShot.c_str())) return 1;
        std::printf("кадр миссий: сохранён\n");
        return 0;
    }

    if (!o.endShot.empty()) {
        br::EndMenu endMenu;
        endMenu.open(true);
        endMenu.draw(ren, hudFont, content.mission.name);
        if (!saveShot(ren, o.endShot.c_str())) return 1;
        std::printf("кадр итога: сохранён\n");
        return 0;
    }

    if (!o.researchShot.empty()) {
        br::drawResearch(ren, hudFont, sim, content, playerSide, 0);
        if (!saveShot(ren, o.researchShot.c_str())) return 1;
        std::printf("кадр исследований: сохранён\n");
        return 0;
    }

    if (!o.shotPath.empty()) {

        o.noMusic = true;
        std::printf("  камера: %.0f, %.0f, зум %d\n", cam.x, cam.y, cam.zoom);
        const std::vector<int> groupBadges = unitGroupBadges(sim);
        drawScene(ren, atlas, unitAtlas, catalog, map, sim, gApp.selection, cam,
                  o.dbgWater < 0 ? 0 : o.dbgWater, o.dbgStep < 0 ? 0 : o.dbgStep,
                  rules, corpseOk ? &corpses : nullptr, content.corpses,
                  &fog, o.showFog && !o.noFog,
                  content.buildings, content.buildingMask, content.buildingFrames,
                  hudFontOk ? &hudFont : nullptr,
                  effectOk ? &effectAtlas : nullptr, &content.effects,
                  &groupBadges,
                  gApp.selectedBuilding);
        if (hudFontOk)
            drawHud(ren, hudFont, sim, gApp.selection, catalog, rules,
                    groupOfSelection(), playerSide);
        if (hudFontOk) {
            const br::KeyConfig shotKeys = br::defaultKeys();
            drawUi(ren, hudFont, sim, gApp.selection, catalog, rules, unitAtlas,
                   gApp.selectedBuilding, &content, &atlas, playerSide,
                   (o.showFog && !o.noFog) ? &fog : nullptr, &shotKeys);
        }
        // Миникарта — поверх панели, как в session::render(): иначе чёрная
        // колонка HUD закрывает её и кадр не совпадает с игрой.
        drawMinimap(ren, gUi.minimap, content, sim, fog, cam, playerSide, kWidth,
                    kHeight);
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
                             : std::string());
        }
        // Предпросмотр стройки: в режиме кадра рисуем его поверх сцены.
        drawBuildPreview(ren, buildPreview, cam, map);
        // Отладка: рамка установки юнита или здания под курсором.
        if (gApp.debugPlace != 0) {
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
            if (gApp.debugPlace == 2) {
                if (const br::BuildingInfo* bi =
                        content.rules.building(gApp.debugPlaceType))
                    size = bi->size;
            }
            drawPlacementFrame(ren, cam, map, dcx, dcy, size, true);
        }
        const bool ok = saveShot(ren, o.shotPath.c_str());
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
    auto resolveAutoTrackIndex = [&](int fsMus) -> int {
        const int n = int(trackFiles.size());
        if (n <= 0) return -1;
        for (int i = 0; i < n; ++i)
            if (std::size_t(i) < trackCatalog.size() &&
                trackCatalog[std::size_t(i)].id == fsMus)
                return i;
        return ((fsMus % n) + n) % n;
    };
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
                idx = resolveAutoTrackIndex(content.levelFile.music);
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
                            settings, o);
        session.run();
        return 0;
    }

    // Перезагрузка под другую карту: содержание и атласы.
    auto reloadForMap = [&](const std::string& mapPath) -> bool {
        // Всегда перечитываем с диска: content.map.tiles мог быть изменён
        // пнями, руинами, дорогами и постройками прошлой партии.
        const std::string err = br::data::loadGameContent(
            kManifestPath, mapPath, content, o.modsList);
        if (!err.empty()) {
            std::printf("%s\n", err.c_str());
            return false;
        }
        o.mapPath = content.mapPath;
        const bool colorPng =
            o.colorTiles && !content.tilesetColorPath.empty();
        if (!(colorPng && atlas.buildColor(ren, content.tilesetColorPath,
                                           content.tileRects)) &&
            !atlas.build(ren, content.tiles, content.terrain, o.colorTiles))
            return false;
        corpses.build(ren, content.corpses);
        effectAtlas.build(ren, content.effects);
        unitAtlas.build(ren, content.catalog, content.sheets, o.flipUnits,
                        "assets/sprites/units");
        // Авто-режим: тема следует за номером уровня (fsMUS).
        if (settings.musicMode == 0 && !trackFiles.empty() && music.init()) {
            const int idx = resolveAutoTrackIndex(content.levelFile.music);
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
    br::Content bgContent = content;
    br::TileAtlas bgAtlas;
    br::UnitAtlas bgUnitAtlas;
    br::SimState bgSim;
    br::FogState bgFog;
    Camera bgCam;
    bool hasBgBattle = false;
    {
        const std::string bgPath =
            br::data::levelPath(content.manifest, "human", 13);
        if (br::data::loadGameContent(kManifestPath, bgPath,
                                      bgContent, o.modsList).empty()) {
            const bool bgColor =
                o.colorTiles && !bgContent.tilesetColorPath.empty();
            const bool built =
                (bgColor && bgAtlas.buildColor(ren, bgContent.tilesetColorPath,
                                               bgContent.tileRects)) ||
                bgAtlas.build(ren, bgContent.tiles, bgContent.terrain,
                              o.colorTiles);
            if (built) {
                bgUnitAtlas.build(ren, bgContent.catalog, bgContent.sheets,
                                  o.flipUnits, "assets/sprites/units");
                bgSim = br::initSim(bgContent, 1997u);
                bgSim.aiEnabled = 1;
                bgSim.aiAlert = 1;
                bgSim.playerSide = -1;
                bgCam.zoom = 3;
                // Выравниваем базовые технологии сторон в демо-битве.
                bgSim.research[0] = bgSim.research[1];
                bgSim.research[0].horse = 0;
                bgSim.research[1].horse = 0;
                int keepHum = 0;
                int keepKung = 0;
                std::vector<br::UnitState> filteredUnits;
                for (const br::UnitState& u : bgSim.units) {
                    const br::UnitSprite* sp =
                        bgContent.catalog.byId(u.type);
                    if (!sp || sp->role == "worker" || sp->role == "siege")
                        continue;
                    if (u.type == 17 || u.type == 24 || u.type == 25) continue;
                    if (u.owner == 0 && keepHum++ >= 10) continue;
                    if (u.owner == 1 && keepKung++ >= 10) continue;
                    filteredUnits.push_back(u);
                }
                bgSim.units = std::move(filteredUnits);
                bgSim.rebuildOccupancy();

                float focusPxX =
                    float(bgContent.map.width) * 16.0f * 0.5f;
                float focusPxY =
                    float(bgContent.map.height) * 16.0f * 0.5f;
                bool foundCamp = false;
                for (const br::BuildingState& b : bgSim.buildings) {
                    if (!b.alive || b.owner != 0) continue;
                    const br::BuildingInfo* bi =
                        bgContent.rules.building(b.type);
                    if (bi && (bi->key == "fort" || bi->key == "main")) {
                        focusPxX = (float(b.cx) + 0.5f) * 16.0f;
                        focusPxY = (float(b.cy) + 0.5f) * 16.0f;
                        foundCamp = true;
                        if (bi->key == "fort") break;
                    }
                }
                if (!foundCamp) {
                    for (const br::UnitState& u : bgSim.units) {
                        if (u.alive && u.owner == 0) {
                            focusPxX = float(u.x) / float(br::kSubPixel);
                            focusPxY = float(u.y) / float(br::kSubPixel);
                            break;
                        }
                    }
                }
                bgCam.x = focusPxX * float(bgCam.zoom) -
                          float(kWidth) * 0.5f;
                bgCam.y = focusPxY * float(bgCam.zoom) -
                          float(kHeight) * 0.5f +
                          1.0f * 16.0f * float(bgCam.zoom);
                const float maxCamX = std::max(
                    0.0f, float(bgContent.map.width) * 16.0f *
                              float(bgCam.zoom) - float(kWidth));
                const float maxCamY = std::max(
                    0.0f, float(bgContent.map.height) * 16.0f *
                              float(bgCam.zoom) - float(kHeight));
                bgCam.x = SDL_clamp(bgCam.x, 0.0f, maxCamX);
                bgCam.y = SDL_clamp(bgCam.y, 0.0f, maxCamY);
                br::initFog(bgFog, bgContent.map.width, bgContent.map.height);
                hasBgBattle = bgSim.valid;
            }
        }
    }

    for (;;) {
        if (!skipMenu) {
            const bool hasProgress =
                (progress.humanUnlocked > 1 || progress.kungUnlocked > 1);
            const std::vector<br::data::SaveSlotInfo> allSlots =
                br::data::listSaveSlots();
            bool hasSaves = false;
            for (const auto& s : allSlots)
                if (s.exists) hasSaves = true;

            std::vector<br::MenuItem> items;
            if (hasProgress) items.push_back({"Продолжить"});
            items.push_back({"Новая игра"});
            items.push_back({"Загрузить", hasSaves});
            items.push_back({"Миссии"});
            items.push_back({"Интро"});
            items.push_back({"Музыка", !trackCatalog.empty()});
            items.push_back({"Настройки"});
            items.push_back({"Выход"});

            Uint64 lastBgStepMs = SDL_GetTicks();
            double bgAccumMs = 0.0;
            auto drawMenuBg = [&]() {
                if (!hasBgBattle) return;
                const Uint64 nowMs = SDL_GetTicks();
                const double dtMs = double(nowMs - lastBgStepMs);
                lastBgStepMs = nowMs;

                const double speed =
                    double(std::max(1, settings.gameSpeed)) / 100.0;
                bgAccumMs += std::min(dtMs, 500.0) * speed;

                constexpr double kBaseStepMs = 20.0;
                while (bgAccumMs >= kBaseStepMs) {
                    bgAccumMs -= kBaseStepMs;
                    for (br::BuildingState& b : bgSim.buildings)
                        if (b.alive && b.hp < 150) b.hp = 150;
                    br::stepSim(bgSim, bgContent);
                    applyNewBuildings(bgSim, bgContent);
                    applyDestroyedBuildings(bgSim, bgContent);
                    applyFelledTrees(bgSim, bgContent);
                    applyRazedWalls(bgSim, bgContent);
                    if (bgSim.outcome != br::MissionOutcome::None) {
                        bgSim = br::initSim(bgContent, bgSim.rng + 1u);
                        bgSim.aiEnabled = 1;
                        bgSim.aiAlert = 1;
                        bgSim.playerSide = -1;
                        bgSim.research[0] = bgSim.research[1];
                        bgSim.research[0].horse = 0;
                        bgSim.research[1].horse = 0;
                    }
                }
                const int waterPhase = (bgSim.tick / 12) % br::kWaterPhases;
                drawScene(ren, bgAtlas, bgUnitAtlas, bgContent.catalog,
                          bgContent.map, bgSim, {}, bgCam, waterPhase,
                          bgSim.tick, bgContent.rules,
                          corpseOk ? &corpses : nullptr,
                          bgContent.corpses, &bgFog, false,
                          bgContent.buildings, bgContent.buildingMask,
                          bgContent.buildingFrames, nullptr,
                          effectOk ? &effectAtlas : nullptr,
                          &bgContent.effects, nullptr, -1);
            };

            const int choice = br::runMenu(ren, hudFont, "ЧЕРНЫЙ ВОРОН",
                                           "", items, true,
                                           hasBgBattle
                                               ? std::function<void()>(drawMenuBg)
                                               : nullptr);
            if (choice < 0) return 0;
            const int idx = hasProgress ? 1 : 0;

            if (hasProgress && choice == 0) {
                const std::string resumePath = br::data::levelPath(
                    content.manifest, progress.lastCampaign,
                    progress.lastLevel);
                if (reloadForMap(resumePath)) {
                    skipMenu = true;
                    needReload = false;
                }
                continue;
            }
            if (choice == idx) {
                // Новая игра: выбор стороны.
                const std::vector<br::MenuItem> sideItems = {
                    {"Люди"}, {"Кунги"}, {"Назад"}};
                const int sideChoice = br::runMenu(
                    ren, hudFont, "НОВАЯ ИГРА", "Выберите сторону",
                    sideItems, true,
                    hasBgBattle ? std::function<void()>(drawMenuBg)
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
            if (choice == idx + 1) {
                // Загрузка сохранения из главного меню.
                std::vector<br::MenuItem> loadItems;
                std::vector<std::string> foundPaths;
                for (const auto& s : allSlots) {
                    if (!s.exists) continue;
                    loadItems.push_back({s.title, true});
                    foundPaths.push_back(s.path);
                }
                if (loadItems.empty()) continue;
                loadItems.push_back({"Назад", true});

                const int lChoice = br::runMenu(
                    ren, hudFont, "ЗАГРУЗИТЬ ИГРУ", "", loadItems, true,
                    hasBgBattle ? std::function<void()>(drawMenuBg)
                                : nullptr);
                if (lChoice < 0 ||
                    std::size_t(lChoice) >= foundPaths.size())
                    continue;

                gApp = AppState{};
                buildPreview = BuildPreview{};
                const std::string lerr = br::data::loadGame(
                    sim, content, foundPaths[std::size_t(lChoice)], &fog,
                    gApp.groups);
                if (!lerr.empty()) {
                    std::printf("загрузка: %s\n", lerr.c_str());
                    continue;
                }

                const bool colorPng =
                    o.colorTiles && !content.tilesetColorPath.empty();
                if (!(colorPng && atlas.buildColor(
                                      ren, content.tilesetColorPath,
                                      content.tileRects))) {
                    atlas.build(ren, content.tiles, content.terrain,
                                o.colorTiles);
                }
                applyNewBuildings(sim, content);
                applyDestroyedBuildings(sim, content);
                sim.rebuildOccupancy();

                playerSide = sim.playerSide;
                enemySide = (playerSide == 0) ? 1 : 0;
                if (!o.cameraGiven)
                    centerCameraOnPlayer(cam, map, sim, playerSide);

                if (settings.musicMode == 0 && !trackFiles.empty() &&
                    music.init()) {
                    const int idx =
                        resolveAutoTrackIndex(content.levelFile.music);
                    trackIndex = idx;
                    const bool loopSingle =
                        !settings.musicAutoNext && settings.musicLoop;
                    music.playWav(trackFiles[std::size_t(idx)], loopSingle);
                }

                GameSession session(
                    ren, atlas, unitAtlas, corpses, corpseOk, effectAtlas,
                    hudFont, hudFontOk, sim, content, map, rules, catalog,
                    cam, fog, buildPreview, music, trackFiles, trackIndex,
                    trackCatalog, playerSide, enemySide, settings, o);
                const int rc = session.run();
                if (rc == 0) return 0;
                if (rc == 2) {
                    skipMenu = true;
                    needReload = false;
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
                             settings.musicVolume > 0);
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
                const bool sc = br::runSettings(ren, hudFont, settings, &music,
                                                &menuSound, trackCatalog);
                br::applyDisplaySettings(sdl.win, ren, settings, true);
                br::applySettings(settings, &music, &menuSound);
                br::saveSettings("settings.json", settings);
                if (sc && settings.musicMode == 0 && !trackFiles.empty()) {
                    trackIndex =
                        resolveAutoTrackIndex(content.levelFile.music);
                    const bool loopSingle =
                        !settings.musicAutoNext && settings.musicLoop;
                    music.playWav(trackFiles[std::size_t(trackIndex)], loopSingle);
                }
                continue;
            }
            return 0;
        }
        skipMenu = false;

        if (needReload && !reloadForMap(o.mapPath)) return 1;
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
        gApp = AppState{};
        buildPreview = BuildPreview{};
        if (!o.cameraGiven) centerCameraOnPlayer(cam, map, sim, playerSide);
        br::initFog(fog, map.width, map.height);
        br::updateFog(fog, sim, content.rules, playerSide);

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
                            settings, o);
        const int rc = session.run();
        // Сессия сохраняет настройки сама (Alt+Enter, пауза → настройки),
        // поэтому меню должно перечитать файл, иначе «Экран» покажет старое
        // значение, а окно останется полноэкранным.
        br::loadSettings("settings.json", settings);
        if (sim.outcome == br::MissionOutcome::Lose)
            br::showSplashScreen(ren,
                                 gUi.screens.resolve(gUi.screens.defeat),
                                 6000);

        if (content.levelFile.fromJson &&
            content.levelFile.number == 16) {
            if (sim.outcome == br::MissionOutcome::Win) {
                br::runFinale(ren, hudFont, music,
                              settings.musicVolume > 0,
                              content.levelFile.campaign == "kung");
            }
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
        if (rc == 2) skipMenu = true;   // «Заново» — сразу миссия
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
