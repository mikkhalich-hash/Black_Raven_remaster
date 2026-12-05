// game/input_tests — проверка выбора юнита и приказа движения.
#include "game/input_tests.h"

#include <cstdio>
#include <cstdlib>

#include <SDL3/SDL.h>

#include "core/sim.h"
#include "core/units.h"
#include "game/camera.h"
#include "game/selection.h"
#include "game/session.h"
#include "ui/hud.h"
#include "ui/settings.h"
#include "ui/ui_config.h"

namespace br {

int runInputTests(Content& content, std::uint32_t simSeed) {
    SimState sim = initSim(content, simSeed);
    const int side = content.mission.human;

    // Ищем рабочего игрока.
    int workerId = -1;
    for (const UnitState& u : sim.units) {
        if (!u.alive || u.owner != side) continue;
        const UnitSprite* sp = content.catalog.byId(u.type);
        if (sp && sp->role == "worker") {
            workerId = u.id;
            break;
        }
    }
    if (workerId < 0) {
        std::printf("ввод: нет рабочего\n");
        return 1;
    }

    Camera cam;
    cam.zoom = 4;
    centerCameraOnPlayer(cam, content.map, sim, side);
    const UnitState* worker = nullptr;
    for (const UnitState& u : sim.units)
        if (u.id == workerId) worker = &u;

    const float wx = float(worker->x) / float(kSubPixel);
    const float wy = float(worker->y) / float(kSubPixel);
    const float sx = cam.worldToScreenX(wx, content.map);
    const float sy = cam.worldToScreenY(wy, content.map);

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    const int hit = unitUnderCursor(sx, sy, cam, content.map, sim, side);
    check("рабочий находится под курсором", hit == workerId);

    // Приказ идти на 4 клетки вправо и проверка сдвига.
    const int sx0 = worker->x / kCellUnits;
    const int sy0 = worker->y / kCellUnits;
    int targetX = sx0 + 4;
    int targetY = sy0;
    check("приказ движения принят",
          orderMove(sim, workerId, targetX, targetY));
    for (int t = 0; t < 250; ++t) stepSim(sim, content);
    for (const UnitState& u : sim.units)
        if (u.id == workerId) {
            check("рабочий сдвинулся",
                  u.x / kCellUnits != sx0 || u.y / kCellUnits != sy0);
        }

    // 3. Двойной клик: выделяет всех рабочих на экране (включая с грузом),
    // но не трогает воинов и юнитов за пределами экрана.
    {
        SimState dsim = initSim(content, simSeed);
        dsim.units.clear();

        UnitState w1;
        w1.id = dsim.nextUnitId++;
        w1.type = 0;   // обычный рабочий
        w1.owner = side;
        w1.x = 10 * kCellUnits + kCellUnits / 2;
        w1.y = 10 * kCellUnits + kCellUnits / 2;
        w1.hp = 50;
        w1.alive = true;
        dsim.units.push_back(w1);

        UnitState w2 = w1;
        w2.id = dsim.nextUnitId++;
        w2.type = 1;   // рабочий с деревом (тоже role == "worker")
        w2.x = 12 * kCellUnits + kCellUnits / 2;
        dsim.units.push_back(w2);

        UnitState warrior = w1;
        warrior.id = dsim.nextUnitId++;
        warrior.type = 4;   // мечник (не должен попасть в выборку)
        warrior.x = 11 * kCellUnits + kCellUnits / 2;
        dsim.units.push_back(warrior);

        UnitState farWorker = w1;
        farWorker.id = dsim.nextUnitId++;
        farWorker.x = 55 * kCellUnits + kCellUnits / 2;   // за пределами экрана
        farWorker.y = 55 * kCellUnits + kCellUnits / 2;
        dsim.units.push_back(farWorker);

        Camera dcam;
        dcam.zoom = 4;
        centerCameraOnPlayer(dcam, content.map, dsim, side);
        clampCamera(dcam, content.map);

        std::vector<int> sel;
        const int picked = selectSameTypeOnScreen(
            dsim, content, dcam, content.map, side, w1.id, 1000.0f, 650.0f,
            sel);
        check("двойной клик: выбраны оба видимых рабочих (включая с грузом)",
              picked == 2 && sel.size() == 2 && sel[0] == w1.id &&
                  sel[1] == w2.id);
    }

    // 4. Сквозной тест двойного клика через очередь событий SDL (clicks = 1 -> clicks = 2).
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        SDL_Window* win =
            SDL_CreateWindow("input-test", kWidth, kHeight, SDL_WINDOW_HIDDEN);
        SDL_Renderer* ren = win ? SDL_CreateRenderer(win, nullptr) : nullptr;
        if (ren) {
            SimState esim = initSim(content, simSeed);
            esim.units.clear();

            UnitState w1;
            w1.id = esim.nextUnitId++;
            w1.type = 0;
            w1.owner = side;
            w1.x = 10 * kCellUnits + kCellUnits / 2;
            w1.y = 10 * kCellUnits + kCellUnits / 2;
            w1.hp = 50;
            w1.alive = true;
            esim.units.push_back(w1);

            UnitState w2 = w1;
            w2.id = esim.nextUnitId++;
            w2.type = 1;   // рабочий с деревом (тоже role == "worker")
            w2.x = 13 * kCellUnits + kCellUnits / 2;
            esim.units.push_back(w2);

            UnitState warrior = w1;
            warrior.id = esim.nextUnitId++;
            warrior.type = 4;   // мечник (не должен попасть в выделение)
            warrior.x = 11 * kCellUnits + kCellUnits / 2;
            esim.units.push_back(warrior);

            Camera ecam;
            ecam.zoom = 4;
            centerCameraOnPlayer(ecam, content.map, esim, side);
            clampCamera(ecam, content.map);

            FogState efog;
            initFog(efog, content.map.width, content.map.height);
            updateFog(efog, esim, content.rules, side);

            br::TileAtlas tileAtlas;
            br::UnitAtlas unitAtlas;
            br::CorpseAtlas corpseAtlas;
            br::EffectAtlas effectAtlas;
            br::FontAtlas fontAtlas;
            BuildPreview preview;
            br::MusicPlayer music;
            std::vector<std::string> tracks;
            std::vector<br::MusicTrackInfo> catalogTracks;
            int trackIdx = -1;
            br::GameSettings settings;
            LaunchOptions opts;
            opts.noFog = true;

            GameSession session(ren, tileAtlas, unitAtlas, corpseAtlas, false,
                                effectAtlas, fontAtlas, false, esim, content,
                                content.map, content.rules, content.catalog,
                                ecam, efog, preview, music, tracks, trackIdx,
                                catalogTracks, side, side == 0 ? 1 : 0,
                                settings, opts);

            const float sx = ecam.worldToScreenX(
                float(w1.x) / float(kSubPixel), content.map);
            const float sy = ecam.worldToScreenY(
                float(w1.y) / float(kSubPixel), content.map);

            auto pushClick = [&](Uint8 clicks) {
                SDL_Event down{};
                down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                down.button.button = SDL_BUTTON_LEFT;
                down.button.clicks = clicks;
                down.button.x = sx;
                down.button.y = sy;
                SDL_PushEvent(&down);

                SDL_Event up{};
                up.type = SDL_EVENT_MOUSE_BUTTON_UP;
                up.button.button = SDL_BUTTON_LEFT;
                up.button.clicks = clicks;
                up.button.x = sx;
                up.button.y = sy;
                SDL_PushEvent(&up);
            };

            gApp = AppState{};
            bool running = true;

            // Первый клик (clicks = 1): выделяется только w1.
            pushClick(1);
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
            check("SDL-событие: одиночный клик выделил 1 юнита",
                  gApp.selection.size() == 1 && gApp.selection[0] == w1.id);

            // Второй клик (clicks = 2): выделяются w1 и w2, рамка не залипла.
            pushClick(2);
            while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
            check("SDL-событие: двойной клик выделил обоих рабочих",
                  gApp.selection.size() == 2 && gApp.selection[0] == w1.id &&
                      gApp.selection[1] == w2.id && !gApp.boxActive);

            // 5. Двойное нажатие клавиши группы '1': первое выбирает отряд,
            // второе переносит камеру в центр отряда.
            {
                // Перемещаем w1 и w2 в (45, 45) и записываем их в группу 1 (индекс 0).
                for (UnitState& u : esim.units) {
                    if (u.id == w1.id) {
                        u.x = 44 * kCellUnits + kCellUnits / 2;
                        u.y = 45 * kCellUnits + kCellUnits / 2;
                    } else if (u.id == w2.id) {
                        u.x = 46 * kCellUnits + kCellUnits / 2;
                        u.y = 45 * kCellUnits + kCellUnits / 2;
                    }
                }
                assignGroup(0, esim, {w1.id, w2.id});
                gApp.selection.clear();

                // Уводим камеру в левый верхний угол (0, 0), далеко от отряда.
                ecam.x = 0.0f;
                ecam.y = 0.0f;

                auto pushKey1 = [&]() {
                    SDL_Event kd{};
                    kd.type = SDL_EVENT_KEY_DOWN;
                    kd.key.scancode = SDL_SCANCODE_1;
                    kd.key.key = SDLK_1;
                    kd.key.mod = SDL_KMOD_NONE;
                    SDL_PushEvent(&kd);
                };

                // Первое нажатие: отряд выделен, камера ещё на месте.
                pushKey1();
                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                check("SDL-клавиша '1' (1-е нажатие): отряд выбран",
                      gApp.selection.size() == 2 && ecam.x == 0.0f &&
                          ecam.y == 0.0f);

                // Второе нажатие сразу следом (< 350 мс): камера центрируется на (45, 45).
                pushKey1();
                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);

                const int camCenterX = int(
                    ecam.screenToWorldX(float(kWidth) * 0.4f, content.map) /
                    float(Tileset::kTileSide));
                const int camCenterY = int(
                    ecam.screenToWorldY(float(kHeight) * 0.45f, content.map) /
                    float(Tileset::kTileSide));

                check("SDL-клавиша '1' (2-е нажатие): камера перенесена к отряду",
                      std::abs(camCenterX - 45) <= 3 &&
                          std::abs(camCenterY - 45) <= 3);

                // 6. HiDPI / масштабирование рендерера: логические координаты
                // предпросмотра стройки совпадают с конвертацией событий мыши.
                if (SDL_SetRenderLogicalPresentation(
                        ren, kWidth, kHeight,
                        SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
                    int hutId = -1;
                    for (const BuildingInfo& bi : content.rules.buildings)
                        if (bi.key == "hut") hutId = bi.id;
                    if (hutId >= 0) {
                        preview.type = hutId;
                        preview.size = 2;
                        // Клик ЛКМ в точку (400, 300) окна.
                        SDL_Event click{};
                        click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                        click.button.button = SDL_BUTTON_LEFT;
                        click.button.x = 400.0f;
                        click.button.y = 300.0f;

                        SDL_Event converted = click;
                        SDL_ConvertEventToRenderCoordinates(ren, &converted);
                        int evCx = 0;
                        int evCy = 0;
                        screenToCell(converted.button.x, converted.button.y,
                                     ecam, content.map, evCx, evCy);

                        float rx = 0.0f;
                        float ry = 0.0f;
                        SDL_RenderCoordinatesFromWindow(
                            ren, click.button.x, click.button.y, &rx, &ry);
                        int renCx = 0;
                        int renCy = 0;
                        screenToCell(rx, ry, ecam, content.map, renCx, renCy);

                        check("HiDPI: координаты рендера и события совпали",
                              evCx == renCx && evCy == renCy);
                        preview = BuildPreview{};
                    }
                    SDL_SetRenderLogicalPresentation(
                        ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
                }

                // 7. Клик по кнопке «?» (helpButtonRect): открывает справку,
                // а повторный клик закрывает её без потери выделения.
                {
                    gApp.selection = {w1.id};
                    gApp.boxActive = false;
                    gApp.boxDragging = false;

                    const SDL_FRect hr = helpButtonRect();
                    SDL_Event openHelp{};
                    openHelp.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    openHelp.button.button = SDL_BUTTON_LEFT;
                    openHelp.button.x = hr.x + hr.w * 0.5f;
                    openHelp.button.y = hr.y + hr.h * 0.5f;
                    SDL_PushEvent(&openHelp);

                    SDL_Event openHelpUp{};
                    openHelpUp.type = SDL_EVENT_MOUSE_BUTTON_UP;
                    openHelpUp.button.button = SDL_BUTTON_LEFT;
                    openHelpUp.button.x = openHelp.button.x;
                    openHelpUp.button.y = openHelp.button.y;
                    SDL_PushEvent(&openHelpUp);

                    while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                    const bool openedCleanly =
                        session.helpVisible() && !gApp.boxActive &&
                        gApp.selection.size() == 1 &&
                        gApp.selection[0] == w1.id;

                    // Второй клик в пустую точку экрана закрывает оверлей справки,
                    // не сбрасывая выделение юнита на карте.
                    SDL_Event closeHelp{};
                    closeHelp.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    closeHelp.button.button = SDL_BUTTON_LEFT;
                    closeHelp.button.x = 200.0f;
                    closeHelp.button.y = 200.0f;
                    SDL_PushEvent(&closeHelp);

                    while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                    check("кнопка «?»: открывает и закрывает справку без сброса выбора",
                          openedCleanly && !session.helpVisible() &&
                              gApp.selection.size() == 1 &&
                              gApp.selection[0] == w1.id);
                }

                // 8. Клик ЛКМ по индикатору wbarLedRect(0) (тревога):
                // переносит камеру в (sim.ledX[0], sim.ledY[0]) и не
                // сбрасывает текущее выделение отряда.
                esim.led[0] = 60;
                esim.ledX[0] = 48;
                esim.ledY[0] = 42;
                ecam.x = 0.0f;
                ecam.y = 0.0f;
                gApp.selection = {w1.id, w2.id};
                gApp.boxActive = false;
                gApp.boxDragging = false;

                const SDL_FRect led0 = wbarLedRect(0);
                SDL_Event clickLedDown{};
                clickLedDown.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickLedDown.button.button = SDL_BUTTON_LEFT;
                clickLedDown.button.clicks = 1;
                clickLedDown.button.x = led0.x + led0.w * 0.5f;
                clickLedDown.button.y = led0.y + led0.h * 0.5f;
                SDL_PushEvent(&clickLedDown);

                SDL_Event clickLedUp{};
                clickLedUp.type = SDL_EVENT_MOUSE_BUTTON_UP;
                clickLedUp.button.button = SDL_BUTTON_LEFT;
                clickLedUp.button.clicks = 1;
                clickLedUp.button.x = clickLedDown.button.x;
                clickLedUp.button.y = clickLedDown.button.y;
                SDL_PushEvent(&clickLedUp);

                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);

                const float panelS =
                    float(kHeight) / float(gUi.panel.spriteHeight);
                const float viewW =
                    float(kWidth) - float(gUi.panel.spriteWidth) * panelS;
                const float viewH = float(kHeight - gUi.bottom.height);
                const int ledCamCellX = int(
                    ecam.screenToWorldX(viewW * 0.5f, content.map) /
                    float(Tileset::kTileSide));
                const int ledCamCellY = int(
                    ecam.screenToWorldY(viewH * 0.5f, content.map) /
                    float(Tileset::kTileSide));

                check("индикатор WBAR[0]: клик ЛКМ переносит камеру и сохраняет отряд",
                      std::abs(ledCamCellX - 48) <= 1 &&
                          std::abs(ledCamCellY - 42) <= 1 &&
                          !gApp.boxActive &&
                          gApp.selection.size() == 2 &&
                          gApp.selection[0] == w1.id &&
                          gApp.selection[1] == w2.id);
            }

            // 9. Повторный клик ЛКМ по заблокированной кнопке найма
            // (при нехватке золота) не снимает выделение со здания.
            int mainBldId = -1;
            for (const BuildingInfo& bi : content.rules.buildings) {
                if ((side == 0 && bi.key == "main") ||
                    (side == 1 && bi.key == "main_kungi")) {
                    BuildingState bld;
                    bld.id = esim.nextBuildingId++;
                    bld.type = bi.id;
                    bld.owner = side;
                    bld.cx = 16;
                    bld.cy = 16;
                    bld.size = bi.size;
                    bld.hp = bi.health;
                    bld.buildProgress = 0;
                    bld.alive = true;
                    esim.buildings.push_back(bld);
                    mainBldId = bld.id;
                    break;
                }
            }
            if (mainBldId >= 0) {
                const int moneyIdx = content.resources.moneyIndex;
                const int workerType = (side == 0) ? 0 : 9;
                const UnitStats* wst = content.rules.unit(workerType);
                const int wCost =
                    (wst && wst->hireCost > 0) ? wst->hireCost : 400;

                const int curMoney =
                    esim.pools[std::size_t(side)].amount(side, moneyIdx);
                if (curMoney > 0) {
                    const std::pair<int, int> s[1] = {{moneyIdx, curMoney}};
                    esim.pools[std::size_t(side)].spend(side, s);
                }
                // Ровно на 1 рабочего: второй клик будет заблокирован.
                esim.pools[std::size_t(side)].add(side, moneyIdx, wCost);

                gApp.selection.clear();
                gApp.selectedBuilding = mainBldId;
                gApp.cmdPage = 0;
                gApp.boxActive = false;
                gApp.boxDragging = false;

                drawUi(ren, fontAtlas, esim, gApp.selection,
                       content.catalog, content.rules, unitAtlas,
                       gApp.selectedBuilding, &content, &tileAtlas, side,
                       &efog);

                int hireIdx = -1;
                for (std::size_t ci = 0; ci < gCommands.size(); ++ci) {
                    if (gCommands[ci].kind == CmdKind::Hire &&
                        gCommands[ci].arg == workerType) {
                        hireIdx = int(ci);
                        break;
                    }
                }

                bool keptBuilding = false;
                if (hireIdx >= 0 &&
                    std::size_t(hireIdx) < gCommandRects.size()) {
                    const SDL_FRect hr =
                        gCommandRects[std::size_t(hireIdx)];
                    auto clickBtn = [&]() {
                        SDL_Event bd{};
                        bd.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                        bd.button.button = SDL_BUTTON_LEFT;
                        bd.button.clicks = 1;
                        bd.button.x = hr.x + hr.w * 0.5f;
                        bd.button.y = hr.y + hr.h * 0.5f;
                        SDL_PushEvent(&bd);

                        SDL_Event bu{};
                        bu.type = SDL_EVENT_MOUSE_BUTTON_UP;
                        bu.button.button = SDL_BUTTON_LEFT;
                        bu.button.clicks = 1;
                        bu.button.x = bd.button.x;
                        bu.button.y = bd.button.y;
                        SDL_PushEvent(&bu);

                        while (SDL_PollEvent(&ev))
                            session.handleEvent(ev, running);
                    };

                    // 1-й клик: нанимаем рабочего на все деньги.
                    clickBtn();
                    drawUi(ren, fontAtlas, esim, gApp.selection,
                           content.catalog, content.rules, unitAtlas,
                           gApp.selectedBuilding, &content, &tileAtlas, side,
                           &efog);
                    const bool becameDisabled =
                        !gCommands[std::size_t(hireIdx)].enabled;

                    // 2-й клик по заблокированной кнопке.
                    clickBtn();
                    keptBuilding =
                        becameDisabled &&
                        (gApp.selectedBuilding == mainBldId) &&
                        !gApp.boxActive;
                }
                check("заблокированная кнопка найма: повторный клик не снимает выбор здания",
                      keptBuilding);
            }
        }
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    std::printf("итог: %s\n", fails == 0 ? "ввод и движение работают"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
