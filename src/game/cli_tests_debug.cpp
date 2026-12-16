// game/cli_tests — автономные проверки: реализация.
//
// Подробное описание — в game/cli_tests.h.
//
// Зависимости: core, game/keys, game/selection.
#include "game/cli_tests.h"
#include "game/test_temp.h"

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/group.h"
#include "core/fog.h"
#include "core/resources.h"
#include "core/sim.h"
#include "data/game_content.h"
#include "render/sound.h"
#include "ui/menu.h"
#include "ui/settings.h"
#include "ui/research.h"
#include "ui/missions.h"
#include "ui/debug_menu.h"
#include "ui/hud.h"
#include "render/world_view.h"
#include "core/tech.h"
#include "core/map.h"
#include "game/keys.h"
#include "game/selection.h"
#include "game/cli_tests_internal.h"

// Отладка: ресурсы, технологии, юнит, убийство, здание.
int run_debug(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) {
        std::printf("отладка: состояние не собрано\n");
        return 1;
    }
    const int side = content.mission.human;
    int ok = 0;
    int total = 0;

    // 1. Ресурсы.
    {
        const br::ResourcePool& p = sim.pools[std::size_t(side)];
        const int kind = p.kindOfRole("money");
        const int before = kind >= 0 ? p.amount(side, kind) : 0;
        br::debugAddResources(sim, side, content, 500, 300);
        const int after = p.amount(side, kind);
        ++total;
        if (after == before + 500) ++ok;
    }
    // 2. Технологии.
    {
        br::debugSetTech(sim, content, side, "blade", 2);
        ++total;
        if (sim.research[side].blade == 2) ++ok;
    }
    // 3. Создание юнита.
    int unitId = -1;
    {
        const std::size_t before = sim.units.size();
        unitId = br::debugSpawnUnit(sim, content, side, 4, 10, 10);
        ++total;
        if (sim.units.size() == before + 1 && unitId >= 0) ++ok;
    }
    // 4. Убийство.
    {
        br::debugKillSelected(sim, {unitId});
        bool dead = false;
        for (const br::UnitState& u : sim.units)
            if (u.id == unitId) dead = !u.alive;
        ++total;
        if (dead) ++ok;
    }
    // 5. Постройка.
    {
        const std::size_t before = sim.buildings.size();
        const int id = br::debugBuildBuilding(sim, content, side, 8, 12, 12);
        ++total;
        if (id >= 0 && sim.buildings.size() == before + 1) ++ok;
    }

    // 5b. На уровне 2 hmaxB2=0: «Развитие» не должно тратить золото.
    {
        int mainId = -1;
        for (const br::BuildingState& b : sim.buildings) {
            const br::BuildingInfo* bi = content.rules.building(b.type);
            if (b.alive && b.owner == side && bi && bi->key == "main") {
                mainId = b.id;
                break;
            }
        }
        ++total;
        bool disabled = false;
        if (mainId >= 0) {
            const std::vector<CmdButton> cmds = buildCommands(
                sim, content, {}, mainId, side, nullptr, UiContext{});
            for (const CmdButton& cb : cmds) {
                if (cb.kind == CmdKind::Research &&
                    cb.name == "Развитие") {
                    disabled = !cb.enabled &&
                               cb.disabledReason.find("развитие") !=
                                   std::string::npos;
                    break;
                }
            }
        }
        if (disabled) ++ok;
    }

    // 6. Мышь на экране отладки: «+» и «−» у золота, «Построить здание»
    //    возвращает запрос установки, «Закрыть» закрывает экран.
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("отладка: нет видео — пропуск мыши\n");
        std::printf("отладка: %d из %d\n", ok, total);
        return ok == total ? 0 : 1;
    }
    SDL_Window* w = SDL_CreateWindow("debug-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (ren) {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const float x0 = float(kWidth) * 0.16f;
            const float totalW = float(kWidth) * 0.68f;
            const float colGap = 20.0f;
            const float rowW = (totalW - colGap) * 0.5f;
            const float y0 = float(kHeight) * 0.07f;
            const float step = 24.0f + 2.0f;
            const float headerH = 20.0f;
            // Те же заголовки и две колонки, что и в экране: 0..13 слева,
            // 14..20 справа.
            auto xFor = [&](int row) {
                return x0 + (row >= 14 ? rowW + colGap : 0.0f);
            };
            auto yFor = [&](int row) {
                const int colStart = row >= 14 ? 14 : 0;
                float y = y0;
                for (int i = colStart; i < row; ++i) {
                    if (i == 0 || i == 2 || i == 9 || i == 12 || i == 14 ||
                        i == 18)
                        y += headerH;
                    y += step;
                }
                if (row == 0 || row == 2 || row == 9 || row == 12 ||
                    row == 14 || row == 18)
                    y += headerH;
                return y;
            };
            auto pushClick = [&](float x, float y) {
                SDL_Event e{};
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x;
                e.button.y = y;
                SDL_PushEvent(&e);
            };
            const float plusX = x0 + rowW - 20.0f - 6.0f + 5.0f;
            const float minusX = x0 + rowW - 2.0f * 20.0f - 10.0f + 5.0f;
            const float rowY = yFor(0) + 12.0f;
            const float rightX = xFor(15) + 30.0f;
            // Дадим денег, чтобы «−» было что списывать.
            br::debugAddResources(sim, side, content, 500, 0);
            const int moneyBefore = sim.pools[std::size_t(side)].amount(
                side, sim.pools[std::size_t(side)].kindOfRole("money"));
            pushClick(plusX, rowY);      // «+» золото
            pushClick(minusX, rowY);     // «−» золото
            pushClick(minusX, rowY);     // «−» ещё раз
            pushClick(rightX, yFor(15) + 12.0f);   // «Бессмертие: ВКЛ»
            // Закрываем экран, иначе цикл не завершится.
            pushClick(xFor(20) + 30.0f, yFor(20) + 12.0f);
            Camera cam;
            br::DebugRequest req;
            bool fogOn = true;
            bool ran = br::runDebugMenu(ren, font, sim, content, {}, side, fogOn, req);
            (void)ran;
            const int moneyAfter = sim.pools[std::size_t(side)].amount(
                side, sim.pools[std::size_t(side)].kindOfRole("money"));
            ++total;
            if (moneyAfter == moneyBefore - 100 && sim.godMode) ++ok;
            std::printf("мышь: золото %d -> %d (ждали %d)\n", moneyBefore,
                        moneyAfter, moneyBefore - 100);

            // «Построить здание» → запрос, а не постройка сразу.
            br::DebugRequest req2;
            pushClick(xFor(13) + 30.0f, yFor(13) + 12.0f);
            const std::size_t bldBefore = sim.buildings.size();
            bool fogOn2 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn2, req2);
            ++total;
            if (req2.buildType >= 0 && sim.buildings.size() == bldBefore) ++ok;
            std::printf("мышь: запрос здания %d, зданий %zu\n", req2.buildType,
                        sim.buildings.size());

            // «Закрыть» закрывает экран (без запроса).
            br::DebugRequest req3;
            pushClick(xFor(20) + 30.0f, yFor(20) + 12.0f);
            bool fogOn3 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn3, req3);
            ++total;
            if (req3.spawnType < 0 && req3.buildType < 0) ++ok;
            std::printf("мышь: закрытие %d/%d\n", req3.spawnType,
                        req3.buildType);

            // «Выиграть миссию» видна и срабатывает.
            ++total;
            const bool winVisible =
                yFor(17) >= 0.0f && yFor(17) + 24.0f <= float(kHeight) &&
                xFor(17) >= 0.0f && xFor(17) + rowW <= float(kWidth);
            br::DebugRequest req4;
            pushClick(xFor(17) + 30.0f, yFor(17) + 12.0f);
            bool fogOn4 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn4, req4);
            if (winVisible && req4.winMission) ++ok;
            std::printf("мышь: выиграть видно=%d запрос=%d\n",
                        int(winVisible), int(req4.winMission));
        }
    }
    if (ren) SDL_DestroyRenderer(ren);
    if (w) SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);

    // 7. Постройка блокирует клетки для пути.
    {
        const std::size_t before = sim.buildings.size();
        br::debugBuildBuilding(sim, content, side, 8, 14, 14);
        ++total;
        bool blocked = false;
        if (sim.grid.width > 0)
            blocked = sim.grid.blocked[std::size_t(14) * std::size_t(sim.grid.width) +
                                       std::size_t(14)] != 0;
        if (sim.buildings.size() == before + 1 && blocked) ++ok;
    }
    std::printf("отладка: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Лимиты миссии и условия найма.
// Лимиты миссии (стартовые уровни) и условия найма.
int run_limits(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    int ok = 0;
    int total = 0;

    // 1. Секция LEVEL разобрана.
    ++total;
    if (content.limits.valid) ++ok;

    // 2. Стартовые уровни переносятся в состояние симуляции.
    const int side = content.mission.human;
    content.limits.sides[side].archer = 2;
    content.limits.sides[side].blade = 1;
    // Тест проверяет именно требование лесопилки, а не лимит крепости.
    content.limits.sides[side].tower = 4;
    br::SimState sim = br::initSim(content);
    ++total;
    if (sim.valid && sim.research[side].archer == 2 &&
        sim.research[side].blade == 1)
        ++ok;

    // 3. Форт без лесопилки не предлагает лучника.
    const int fortId = br::debugBuildBuilding(sim, content, side, 1, 20, 20);
    std::vector<int> sel;
    std::vector<CmdButton> btns =
        buildCommands(sim, content, sel, fortId, side);
    auto hasType = [&](const std::vector<CmdButton>& v, int type) {
        for (const CmdButton& b : v)
            if (b.unitType == type && b.enabled) return true;
        return false;
    };
    ++total;
    if (!hasType(btns, 3)) ++ok;

    // 4. С лесопилкой лучник появляется.
    br::debugBuildBuilding(sim, content, side, 2, 24, 24);
    btns = buildCommands(sim, content, sel, fortId, side);
    ++total;
    if (hasType(btns, 3)) ++ok;

    std::printf("лимиты: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Лес конечен: после ходки дерево становится пнём (тайл 6).
int run_stump(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) return 1;
    const int side = content.mission.human;
    int worker = -1;
    for (const br::UnitState& u : sim.units)
        if (u.owner == side && u.alive && u.type < 3) {
            worker = u.id;
            break;
        }
    if (worker < 0) {
        std::printf("пни: нет рабочего\n");
        return 1;
    }
    if (!br::orderHarvest(sim, content, worker, false)) {
        std::printf("пни: нет леса\n");
        return 1;
    }
    int treeX = -1;
    int treeY = -1;
    for (const br::UnitState& u : sim.units)
        if (u.id == worker) {
            treeX = u.harvestX;
            treeY = u.harvestY;
        }
    // Прокручиваем до срубки (рубка 240 тиков + дорога).
    for (int i = 0; i < 4000 && sim.felledTrees.empty(); ++i)
        br::stepSim(sim, content);
    int ok = 1;
    if (sim.felledTrees.empty()) {
        std::printf("пни: дерево не срублено\n");
        return 1;
    }
    br::applyFelledTrees(sim, content);
    const int tile =
        content.map.tile(std::uint16_t(treeX), std::uint16_t(treeY));
    std::printf("пни: клетка (%d,%d) тайл %d\n", treeX, treeY, tile);
    if (tile != 6) ok = 0;

    // Кромки леса: срубаем нижнее дерево из полосы 61/62/63.
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    if (w > 10 && h > 10) {
        content.map.tiles[std::size_t(4) * w + 5] = 61;
        content.map.tiles[std::size_t(5) * w + 5] = 62;
        content.map.tiles[std::size_t(6) * w + 5] = 63;
        sim.felledTrees.push_back(br::FelledTree{5, 6});
        br::applyFelledTrees(sim, content);
        const int above = content.map.tile(5, 5);
        std::printf("пни: кромка над срубленным деревом -> тайл %d "
                    "(ожидалось 63)\n",
                    above);
        if (above != 63) ok = 0;
    }

    return ok ? 0 : 1;
}

// Проверка автопоиска рудника после выработки: профили радиуса/пути,
// разведанность и реальный 3×3-footprint (путь в центр не работает).
int testMineDepletedRadius() {
    br::Content content;
    const std::string err = br::data::loadGameContent(
        "assets/manifest.json", "assets/levels/level_human_02.json", content);
    if (!err.empty()) {
        std::fprintf(stderr, "testMineDepletedRadius: %s\n", err.c_str());
        return 1;
    }

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto addBuilding = [&](br::SimState& sim, const br::BuildingInfo& info,
                           int owner, int cx, int cy, int stock) {
        br::BuildingState b;
        b.id = sim.nextBuildingId++;
        b.type = info.id;
        b.owner = owner;
        b.size = info.size;
        b.hp = info.health;
        b.stock = stock;
        b.alive = true;
        b.cx = cx;
        b.cy = cy;
        sim.buildings.push_back(b);
    };

    auto runCase = [&](int mineX, int mineY, bool revealCorner, bool maze,
                       int& outX, int& outY, int& outAction,
                       int policy = 1) -> bool {
        br::Content tc = content;
        tc.map.width = 64;
        tc.map.height = 64;
        tc.map.tiles.assign(64 * 64, 1);
        tc.map.tiles[std::size_t(20) * 64 + 18] = 78;   // старый рудник
        tc.map.tiles[std::size_t(mineY) * 64 + mineX] = 78;
        // Реальный 3×3-footprint: центр и восемь соседних клеток
        // непроходимы. Старый автопоиск искал путь в центр и всегда
        // получал пустой маршрут; helper должен найти кольцо 2.
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = mineX + dx;
                const int y = mineY + dy;
                if (x < 0 || y < 0 || x >= 64 || y >= 64) continue;
                if (dx != 0 || dy != 0)
                    tc.map.tiles[std::size_t(y) * 64 + x] = 112;
            }
        if (maze) {
            // Близкий по прямой рудник за длинной стеной: путь > 40 клеток.
            // Стена закрывает и верхний край, иначе обход сверху даёт ровно
            // 40 клеток и политика «не длиннее 40» справедливо его пропускает.
            for (int y = 0; y <= 62; ++y)
                tc.map.tiles[std::size_t(y) * 64 + 23] = 66;
        }

        br::SimState sim = br::initSim(tc, 42);
        sim.aiEnabled = 0;
        sim.peasantMineSearch = policy;
        sim.units.clear();
        sim.buildings.clear();

        const br::BuildingInfo* mainInfo = content.rules.buildingByKey("main");
        if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
        const br::BuildingInfo* mineInfo = content.rules.buildingByKey("mine");
        if (!mainInfo || !mineInfo) return false;
        const int side = sim.playerSide;
        addBuilding(sim, *mainInfo, side, 20, 20, 0);
        addBuilding(sim, *mineInfo, 2, 18, 20, 0);       // выработан
        addBuilding(sim, *mineInfo, 2, mineX, mineY, 50);

        br::UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = side;
        w.hp = 50;
        w.alive = true;
        w.action = br::UnitAction::Idle;
        w.x = 22 * br::kCellUnits + br::kCellUnits / 2;
        w.y = 20 * br::kCellUnits + br::kCellUnits / 2;
        w.harvestMine = true;
        w.harvestPhase = 2;
        w.harvestX = 18;
        w.harvestY = 20;
        w.carryKind = content.resources.moneyIndex;
        w.carryAmount = content.resources.moneyPerTrip;
        const int wid = w.id;
        sim.units.push_back(w);
        sim.rebuildOccupancy();

        br::FogState fog;
        if (!br::initFog(fog, int(tc.map.width), int(tc.map.height)))
            return false;
        if (revealCorner) br::fogReveal(fog, mineX - 1, mineY - 1, 0);

        br::stepSim(sim, tc, &fog);
        const br::UnitState* after = sim.findUnit(wid);
        if (!after) return false;
        outX = after->harvestX;
        outY = after->harvestY;
        outAction = int(after->action);
        return true;
    };

    int x = 0;
    int y = 0;
    int action = 0;
    check("рудник: ближний неразведанный игнорируется",
          runCase(25, 20, false, false, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: дальний (> 20) игнорируется",
          runCase(55, 55, true, false, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: ближний разведанный выбран",
          runCase(25, 20, true, false, x, y, action) && x == 25 && y == 20 &&
              action == int(br::UnitAction::Move));
    check("рудник: близкий, но путь > 40 игнорируется",
          runCase(25, 20, true, true, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: широкий профиль (40/60) выбирает дальний",
          runCase(55, 55, true, false, x, y, action, 2) && x == 55 &&
              y == 55 && action == int(br::UnitAction::Move));
    check("рудник: профиль «выкл» не ищет даже ближний",
          runCase(25, 20, true, false, x, y, action, 0) && x == -1 &&
              action == int(br::UnitAction::Idle));

    std::printf("итог: %s\n", fails == 0 ? "автопоиск рудника ограничен"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}
