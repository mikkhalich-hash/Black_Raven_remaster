// game/input_tests — проверка выбора юнита и приказа движения.
#include "game/input_tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <SDL3/SDL.h>

#include "core/group.h"
#include "core/path.h"
#include "core/sim.h"
#include "core/units.h"
#include "game/camera.h"
#include "game/selection.h"
#include "game/session.h"
#include "render/world_view.h"
#include "ui/hud.h"
#include "ui/hud_minimap.h"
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
    syncGameCameraViewport(cam, kWidth, kHeight);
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
        syncGameCameraViewport(dcam, kWidth, kHeight);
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

    // 3.1. Лимит выделения: не больше kMaxSquadSize (48) юнитов.
    {
        SimState lsim = initSim(content, simSeed);
        lsim.units.clear();
        const int total = br::kMaxSquadSize + 4;
        for (int i = 0; i < total; ++i) {
            UnitState u;
            u.id = lsim.nextUnitId++;
            u.type = 0;
            u.owner = side;
            u.x = (1 + (i % 10)) * kCellUnits + kCellUnits / 2;
            u.y = (1 + (i / 10)) * kCellUnits + kCellUnits / 2;
            u.hp = 50;
            u.alive = true;
            lsim.units.push_back(u);
        }

        Camera lcam;
        lcam.zoom = 2;
        syncGameCameraViewport(lcam, kWidth, kHeight);
        lcam.x = 0.0f;
        lcam.y = 0.0f;

        AppState boxApp;
        boxApp.boxX0 = 0.0f;
        boxApp.boxY0 = 0.0f;
        boxApp.boxX1 = float(kWidth);
        boxApp.boxY1 = float(kHeight);
        const int boxPicked = selectInBox(boxApp, lsim, lcam, content.map, side,
                                          false, boxApp.selection);
        check("рамка останавливается на kMaxSquadSize",
              boxPicked == br::kMaxSquadSize &&
                  boxApp.selection.size() == std::size_t(br::kMaxSquadSize));

        std::vector<int> sameSel;
        const int samePicked = selectSameTypeOnScreen(
            lsim, content, lcam, content.map, side, lsim.units[0].id,
            float(kWidth), float(kHeight), sameSel);
        check("двойной клик останавливается на kMaxSquadSize",
              samePicked == br::kMaxSquadSize &&
                  sameSel.size() == std::size_t(br::kMaxSquadSize) &&
                  sameSel.front() == lsim.units[0].id);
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
            UnitState thirdSide = w1;
            thirdSide.id = esim.nextUnitId++;
            thirdSide.type = 13;
            thirdSide.owner = 3;
            thirdSide.x = 15 * kCellUnits + kCellUnits / 2;
            thirdSide.stance = UnitStance::MoveOnly;
            const int thirdSideId = thirdSide.id;
            esim.units.push_back(thirdSide);

            Camera ecam;
            ecam.zoom = 4;
            syncGameCameraViewport(ecam, kWidth, kHeight);
            centerCameraOnPlayer(ecam, content.map, esim, side);
            clampCamera(ecam, content.map);

            FogState efog;
            (void)initFog(efog, content.map.width, content.map.height);
            updateFog(efog, esim, content, side);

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
            HudState ehud;

            GameSession session(ren, tileAtlas, unitAtlas, corpseAtlas, false,
                                effectAtlas, fontAtlas, false, esim, content,
                                content.map, content.rules, content.catalog,
                                ecam, efog, preview, music, tracks, trackIdx,
                                catalogTracks, side, side == 0 ? 1 : 0,
                                settings, opts, ehud);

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

            session.appState() = AppState{};
            bool running = true;

            // ПКМ по юниту третьей стороны должен отдавать атаку, как и
            // курсор/ядро, а не уходить в обычное движение.
            {
                session.appState().selection = {warrior.id};
                const float tx = ecam.worldToScreenX(
                    float(thirdSide.x) / float(kSubPixel), content.map);
                const float ty = ecam.worldToScreenY(
                    float(thirdSide.y) / float(kSubPixel), content.map);
                SDL_Event rmb{};
                rmb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                rmb.button.button = SDL_BUTTON_RIGHT;
                rmb.button.clicks = 1;
                rmb.button.x = tx;
                rmb.button.y = ty;
                session.handleEvent(rmb, running);
                const UnitState* attacker = esim.findUnit(warrior.id);
                check("ПКМ: юнит третьей стороны получает приказ атаки",
                      attacker && attacker->targetId == thirdSideId);
                session.appState() = AppState{};
            }

            // Мёртвый первый id в выделении не должен блокировать ПКМ:
            // живой воин из того же выделения обязан получить приказ.
            {
                UnitState dead = w1;
                dead.id = esim.nextUnitId++;
                dead.x = 8 * kCellUnits + kCellUnits / 2;
                dead.y = 10 * kCellUnits + kCellUnits / 2;
                dead.alive = false;
                const int deadId = dead.id;
                esim.units.push_back(dead);

                AppState deadSelection;
                deadSelection.selection = {deadId, warrior.id};
                const int pruned =
                    pruneDeadSelection(deadSelection, esim);
                check("выделение: погибший id удалён, живой остался",
                      pruned == 1 && deadSelection.selection.size() == 1 &&
                          deadSelection.selection[0] == warrior.id);

                session.appState() = AppState{};
                session.appState().selection = {deadId, warrior.id};
                const int tx = w1.x / kCellUnits + 2;
                const int ty = w1.y / kCellUnits;
                const float px = ecam.worldToScreenX(
                    float(tx * br::kTileSide + br::kTileSide / 2),
                    content.map);
                const float py = ecam.worldToScreenY(
                    float(ty * br::kTileSide + br::kTileSide / 2),
                    content.map);
                SDL_Event rmb{};
                rmb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                rmb.button.button = SDL_BUTTON_RIGHT;
                rmb.button.clicks = 1;
                rmb.button.x = px;
                rmb.button.y = py;
                session.handleEvent(rmb, running);
                const UnitState* moved = esim.findUnit(warrior.id);
                check("ПКМ: мёртвый первый id не блокирует приказ живому",
                      moved && moved->action == UnitAction::Move &&
                          moved->targetX >= 0 && moved->targetY >= 0 &&
                          session.appState().selection.size() == 1 &&
                          session.appState().selection[0] == warrior.id);

                esim.units.pop_back();
                session.appState() = AppState{};
            }

            // Первый клик (clicks = 1): выделяется только w1.
            pushClick(1);
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
            check("SDL-событие: одиночный клик выделил 1 юнита",
                  session.appState().selection.size() == 1 && session.appState().selection[0] == w1.id);

            // Второй клик (clicks = 2): выделяются w1 и w2, рамка не залипла.
            pushClick(2);
            while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
            check("SDL-событие: двойной клик выделил обоих рабочих",
                  session.appState().selection.size() == 2 && session.appState().selection[0] == w1.id &&
                      session.appState().selection[1] == w2.id && !session.appState().boxActive);

            // Приказ строить не должен снимать выделение с рабочего.
            {
                const br::BuildingInfo* hut =
                    content.rules.buildingByKey("hut");
                if (!hut) hut = content.rules.buildingByKey("shack");
                check("есть hut для проверки выделения", hut != nullptr);
                if (hut) {
                    session.appState().selection = {w1.id};
                    session.appState().boxActive = false;
                    session.appState().boxDragging = false;
                    preview.type = hut->id;
                    preview.size = hut->size;
                    const int bx = std::min(
                        w1.x / kCellUnits + 3, int(content.map.width) - 2);
                    const int by = w1.y / kCellUnits;
                    const float bxS = ecam.worldToScreenX(
                        float(bx * br::kTileSide +
                              br::kTileSide / 2),
                        content.map);
                    const float byS = ecam.worldToScreenY(
                        float(by * br::kTileSide +
                              br::kTileSide / 2),
                        content.map);
                    SDL_Event down{};
                    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    down.button.button = SDL_BUTTON_LEFT;
                    down.button.clicks = 1;
                    down.button.x = bxS;
                    down.button.y = byS;
                    SDL_PushEvent(&down);
                    SDL_Event up{};
                    up.type = SDL_EVENT_MOUSE_BUTTON_UP;
                    up.button.button = SDL_BUTTON_LEFT;
                    up.button.clicks = 1;
                    up.button.x = bxS;
                    up.button.y = byS;
                    SDL_PushEvent(&up);
                    while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                    check("стройка: выделение рабочего сохраняется",
                          session.appState().selection.size() == 1 &&
                              session.appState().selection[0] == w1.id);
                    preview = BuildPreview{};
                }
            }

            // Зум: колесо над картой меняет масштаб, над правой панелью —
            // нет. Идём через GameSession, чтобы проверить и уведомление.
            {
                const int z0 = ecam.zoom;
                SDL_Event wheel{};
                wheel.type = SDL_EVENT_MOUSE_WHEEL;
                wheel.wheel.y = -1.0f;
                wheel.wheel.mouse_x = 32.0f;
                wheel.wheel.mouse_y = 32.0f;
                SDL_PushEvent(&wheel);
                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                check("колесо над картой уменьшает зум",
                      ecam.zoom == std::max(gUi.camera.zoomMin, z0 - 1));

                const int z1 = ecam.zoom;
                SDL_Event overPanel{};
                overPanel.type = SDL_EVENT_MOUSE_WHEEL;
                overPanel.wheel.y = -1.0f;
                overPanel.wheel.mouse_x = float(kWidth) - 4.0f;
                overPanel.wheel.mouse_y = 32.0f;
                SDL_PushEvent(&overPanel);
                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                check("колесо над правой панелью не меняет зум",
                      ecam.zoom == z1);
            }

            // Зум 3x: дробная камера не должна давать щели между тайлами.
            {
                Camera zc;
                zc.zoom = 3;
                zc.viewW = float(kWidth);
                zc.viewH = float(kHeight);
                zc.x = 10.4f;
                zc.y = 20.6f;
                clampCamera(zc, content.map);
                const bool integerCam =
                    std::round(zc.x) == zc.x && std::round(zc.y) == zc.y;
                const float x0 = zc.worldToScreenX(
                    float(10 * br::kTileSide), content.map);
                const float x1 = zc.worldToScreenX(
                    float(11 * br::kTileSide), content.map);
                check("зум 3x: камера и границы тайлов целые",
                      integerCam && std::round(x0) == x0 &&
                          std::round(x1) == x1 && x1 - x0 == 48.0f);
            }

            // Рамка, край которой уходит на нижнюю панель, всё равно
            // выделяет юнитов (раньше отпускание над панелью её отменяло).
            {
                session.appState().selection.clear();
                const float ux = ecam.worldToScreenX(
                    float(w1.x) / float(kSubPixel), content.map);
                const float uy = ecam.worldToScreenY(
                    float(w1.y) / float(kSubPixel), content.map);
                const float startX = std::max(2.0f, ux - 60.0f);
                const float startY = std::max(2.0f, uy - 60.0f);
                const float endX = std::min(
                    ux + 60.0f, panelFrame(kWidth, kHeight).x - 1.0f);

                SDL_Event down{};
                down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                down.button.button = SDL_BUTTON_LEFT;
                down.button.clicks = 1;
                down.button.x = startX;
                down.button.y = startY;
                SDL_PushEvent(&down);

                SDL_Event motion{};
                motion.type = SDL_EVENT_MOUSE_MOTION;
                motion.motion.x = endX;
                motion.motion.y = float(kHeight) - 2.0f;  // уже панель
                SDL_PushEvent(&motion);

                SDL_Event upEv{};
                upEv.type = SDL_EVENT_MOUSE_BUTTON_UP;
                upEv.button.button = SDL_BUTTON_LEFT;
                upEv.button.clicks = 1;
                upEv.button.x = endX;
                upEv.button.y = float(kHeight) - 2.0f;
                SDL_PushEvent(&upEv);

                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);
                bool picked = false;
                for (int id : session.appState().selection)
                    if (id == w1.id) picked = true;
                check("рамка до нижней панели выделяет юнитов", picked);
            }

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
                assignGroup(session.appState(), 0, esim, {w1.id, w2.id});
                session.appState().selection.clear();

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
                      session.appState().selection.size() == 2 && ecam.x == 0.0f &&
                          ecam.y == 0.0f);

                // Второе нажатие сразу следом (< 350 мс): камера центрируется на (45, 45).
                pushKey1();
                while (SDL_PollEvent(&ev)) session.handleEvent(ev, running);

                const int camCenterX = int(
                    ecam.screenToWorldX(float(kWidth) * 0.4f, content.map) /
                    float(br::kTileSide));
                const int camCenterY = int(
                    ecam.screenToWorldY(float(kHeight) * 0.45f, content.map) /
                    float(br::kTileSide));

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

                // 6b. Нецелый масштаб и вложенный viewport (как у карты
                // редактора): FontAtlas::draw временно рисует в физических
                // пикселях, но обязан вернуть viewport, scale, clip и
                // logical presentation, а текст поставить с учётом origin
                // viewport. Иначе рамка под курсором уезжает вверх-влево.
                {
                    br::FontAtlas testFont;
                    const bool loaded =
                        testFont.load(ren, "assets/data/wfont.png");
                    check("шрифт для FontAtlas-регрессии загружен", loaded);
                    if (loaded &&
                        SDL_SetRenderLogicalPresentation(
                            ren, 1024, 576,
                            SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
                        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
                        SDL_RenderClear(ren);
                        SDL_Rect viewport{148, 64, 832, 632};
                        SDL_Rect clip{3, 4, 100, 40};
                        SDL_SetRenderViewport(ren, &viewport);
                        SDL_SetRenderClipRect(ren, &clip);
                        testFont.draw(ren, 10.0f, 10.0f, 1, "Z",
                                      SDL_Color{255, 255, 255, 255});

                        SDL_Rect gotVp{};
                        check("FontAtlas: вложенный viewport восстановлен",
                              SDL_RenderViewportSet(ren) &&
                                  SDL_GetRenderViewport(ren, &gotVp) &&
                                  gotVp.x == viewport.x &&
                                  gotVp.y == viewport.y &&
                                  gotVp.w == viewport.w &&
                                  gotVp.h == viewport.h);

                        SDL_Rect gotClip{};
                        check("FontAtlas: clip восстановлен",
                              SDL_RenderClipEnabled(ren) &&
                                  SDL_GetRenderClipRect(ren, &gotClip) &&
                                  gotClip.x == clip.x && gotClip.y == clip.y &&
                                  gotClip.w == clip.w && gotClip.h == clip.h);

                        float scx = 0.0f;
                        float scy = 0.0f;
                        SDL_GetRenderScale(ren, &scx, &scy);
                        int lw = 0;
                        int lh = 0;
                        SDL_RendererLogicalPresentation lm =
                            SDL_LOGICAL_PRESENTATION_DISABLED;
                        SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &lm);
                        check("FontAtlas: scale и logical presentation восстановлены",
                              std::fabs(scx - 1.0f) < 1e-4f &&
                                  std::fabs(scy - 1.0f) < 1e-4f &&
                                  lw == 1024 && lh == 576 &&
                                  lm == SDL_LOGICAL_PRESENTATION_LETTERBOX);

                        // Текст обязан попасть в ожидаемую область viewport
                        // (10,10 логических px от его начала), а не к
                        // абсолютному (0,0) окна. ReadPixels при активном
                        // viewport возвращает поверхность его области.
                        bool positionOk = true;
                        if (SDL_Surface* shot =
                                SDL_RenderReadPixels(ren, nullptr)) {
                            bool bright = false;
                            const int x1 = std::min(shot->w, 30);
                            const int y1 = std::min(shot->h, 30);
                            for (int y = 10; y < y1 && !bright; ++y)
                                for (int x = 10; x < x1; ++x) {
                                    Uint8 cr = 0, cg = 0, cb = 0, ca = 0;
                                    if (SDL_ReadSurfacePixel(shot, x, y, &cr,
                                                             &cg, &cb, &ca) &&
                                        cr > 60 && ca > 60) {
                                        bright = true;
                                        break;
                                    }
                                }
                            SDL_DestroySurface(shot);
                            positionOk = bright;
                        }
                        check("FontAtlas: текст учёл начало viewport",
                              positionOk);

                        SDL_SetRenderClipRect(ren, nullptr);
                        SDL_SetRenderViewport(ren, nullptr);
                        SDL_SetRenderLogicalPresentation(
                            ren, 0, 0,
                            SDL_LOGICAL_PRESENTATION_DISABLED);
                    }
                    testFont.destroy();
                }

                // 7. Клик по кнопке «?» (helpButtonRect): открывает справку,
                // а повторный клик закрывает её без потери выделения.
                {
                    session.appState().selection = {w1.id};
                    session.appState().boxActive = false;
                    session.appState().boxDragging = false;

                    const SDL_FRect hr = helpButtonRect(kWidth, kHeight);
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
                        session.helpVisible() && !session.appState().boxActive &&
                        session.appState().selection.size() == 1 &&
                        session.appState().selection[0] == w1.id;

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
                              session.appState().selection.size() == 1 &&
                              session.appState().selection[0] == w1.id);
                }

                // 8. Клик ЛКМ по индикатору wbarLedRect(0, kWidth, kHeight) (тревога):
                // переносит камеру в (sim.ledX[0], sim.ledY[0]) и не
                // сбрасывает текущее выделение отряда.
                esim.led[0] = 60;
                esim.ledX[0] = 48;
                esim.ledY[0] = 42;
                ecam.x = 0.0f;
                ecam.y = 0.0f;
                session.appState().selection = {w1.id, w2.id};
                session.appState().boxActive = false;
                session.appState().boxDragging = false;

                const SDL_FRect led0 = wbarLedRect(0, kWidth, kHeight);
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

                const float viewW = panelFrame(kWidth, kHeight).x;
                const float viewH = float(kHeight - gUi.bottom.height);
                const int ledCamCellX = int(
                    ecam.screenToWorldX(viewW * 0.5f, content.map) /
                    float(br::kTileSide));
                const int ledCamCellY = int(
                    ecam.screenToWorldY(viewH * 0.5f, content.map) /
                    float(br::kTileSide));

                check("индикатор WBAR[0]: клик ЛКМ переносит камеру и сохраняет отряд",
                      std::abs(ledCamCellX - 48) <= 1 &&
                          std::abs(ledCamCellY - 42) <= 1 &&
                          !session.appState().boxActive &&
                          session.appState().selection.size() == 2 &&
                          session.appState().selection[0] == w1.id &&
                          session.appState().selection[1] == w2.id);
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

                session.appState().selection.clear();
                session.appState().selectedBuilding = mainBldId;
                session.appState().cmdPage = 0;
                session.appState().boxActive = false;
                session.appState().boxDragging = false;

                drawUi(ren, fontAtlas, esim, session.appState().selection,
                       content.catalog, content.rules, unitAtlas,
                       session.appState().selectedBuilding, &content, &tileAtlas, side, ehud,
                       &efog);

                int hireIdx = -1;
                for (std::size_t ci = 0; ci < ehud.commands.size(); ++ci) {
                    if (ehud.commands[ci].kind == CmdKind::Hire &&
                        ehud.commands[ci].arg == workerType) {
                        hireIdx = int(ci);
                        break;
                    }
                }

                bool keptBuilding = false;
                if (hireIdx >= 0 &&
                    std::size_t(hireIdx) < ehud.commandRects.size()) {
                    const SDL_FRect hr =
                        ehud.commandRects[std::size_t(hireIdx)];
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
                    drawUi(ren, fontAtlas, esim, session.appState().selection,
                           content.catalog, content.rules, unitAtlas,
                           session.appState().selectedBuilding, &content, &tileAtlas, side,
                           ehud, &efog);
                    const bool becameDisabled =
                        !ehud.commands[std::size_t(hireIdx)].enabled;

                    // 2-й клик по заблокированной кнопке.
                    clickBtn();
                    keptBuilding =
                        becameDisabled &&
                        (session.appState().selectedBuilding == mainBldId) &&
                        !session.appState().boxActive;
                }
                check("заблокированная кнопка найма: повторный клик не снимает выбор здания",
                      keptBuilding);

                // 9.1. Очередь выбранного здания: иконки ожидающих заказов
                // и клики по кнопкам ←/→/× (активный заказ остаётся первым).
                if (BuildingState* fb = esim.findBuilding(mainBldId)) {
                    for (const BuildingInfo& bi : content.rules.buildings) {
                        if (bi.key == "fort") {
                            fb->type = bi.id;
                            fb->size = bi.size;
                            break;
                        }
                    }
                    fb->produceType = 4;
                    fb->produceTicksLeft = 70;
                    fb->queue = {3, 8, 3};
                    session.appState().selection.clear();
                    session.appState().selectedBuilding = mainBldId;
                    drawUi(ren, fontAtlas, esim,
                           session.appState().selection, content.catalog,
                           content.rules, unitAtlas,
                           session.appState().selectedBuilding, &content,
                           &tileAtlas, side, ehud, &efog);
                    const bool stripOk =
                        ehud.queueRects.size() == 3 &&
                        ehud.queueRectIndexes ==
                            std::vector<int>({0, 1, 2}) &&
                        ehud.queueStripRect.w > 0.0f;
                    auto clickQueueAction = [&](int waitIndex, int action) {
                        if (waitIndex < 0 ||
                            std::size_t(waitIndex) >= ehud.queueRects.size())
                            return;
                        ehud.queueActionRects = {
                            QueueActionRect{
                                ehud.queueRects[std::size_t(waitIndex)],
                                waitIndex, action}};
                        const SDL_FRect r = ehud.queueRects[std::size_t(waitIndex)];
                        SDL_Event md{};
                        md.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                        md.button.button = SDL_BUTTON_LEFT;
                        md.button.clicks = 1;
                        md.button.x = r.x + r.w * 0.5f;
                        md.button.y = r.y + r.h * 0.5f;
                        session.handleEvent(md, running);
                    };
                    clickQueueAction(1, 0);   // 8 -> в начало очереди
                    const BuildingState* afterFront =
                        esim.findBuilding(mainBldId);
                    const bool frontOk =
                        afterFront && afterFront->produceType == 4 &&
                        afterFront->queue ==
                            std::vector<int>({8, 3, 3});
                    clickQueueAction(0, 1);   // 8 -> в конец очереди
                    const BuildingState* afterBack =
                        esim.findBuilding(mainBldId);
                    const bool backOk =
                        afterBack && afterBack->produceType == 4 &&
                        afterBack->queue ==
                            std::vector<int>({3, 3, 8});
                    clickQueueAction(1, 2);   // удалить ожидающий заказ
                    const BuildingState* afterRemove =
                        esim.findBuilding(mainBldId);
                    const bool removeOk =
                        afterRemove && afterRemove->produceType == 4 &&
                        afterRemove->queue ==
                            std::vector<int>({3, 8});
                    check("очередь HUD: иконки ожидающих заказов видны",
                          stripOk);
                    check("очередь HUD: ←/→/× меняют очередь, активный заказ не тронут",
                          frontOk && backOk && removeOk);
                    if (BuildingState* cleanup =
                            esim.findBuilding(mainBldId)) {
                        cleanup->produceType = -1;
                        cleanup->produceTicksLeft = 0;
                        cleanup->queue.clear();
                    }

                    // 9.2. Выбор ожидающего заказа ЛКМ: кнопки постоянно видны
                    // и не зависят от наведения на иконку или промежутков
                    // между кнопками.
                    if (BuildingState* qb = esim.findBuilding(mainBldId)) {
                        qb->produceType = 4;
                        qb->produceTicksLeft = 70;
                        qb->queue = {3, 8, 3};
                        ehud.queueSelectedIndex = -1;
                        ehud.queueSelectedType = -1;
                        ehud.queueSelectionSnapshot.clear();
                        session.appState().selectedBuilding = mainBldId;

                        auto drawQueue = [&]() {
                            drawUi(ren, fontAtlas, esim,
                                   session.appState().selection,
                                   content.catalog, content.rules, unitAtlas,
                                   session.appState().selectedBuilding,
                                   &content, &tileAtlas, side, ehud, &efog);
                        };
                        auto findQueueRect = [&](int waitIndex) {
                            for (std::size_t i = 0;
                                 i < ehud.queueRectIndexes.size() &&
                                 i < ehud.queueRects.size();
                                 ++i)
                                if (ehud.queueRectIndexes[i] == waitIndex)
                                    return ehud.queueRects[i];
                            return SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
                        };
                        auto clickPoint = [&](float x, float y) {
                            SDL_Event md{};
                            md.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                            md.button.button = SDL_BUTTON_LEFT;
                            md.button.clicks = 1;
                            md.button.x = x;
                            md.button.y = y;
                            session.handleEvent(md, running);
                        };
                        auto clickQueueIcon = [&](int waitIndex) {
                            const SDL_FRect r = findQueueRect(waitIndex);
                            if (r.w > 0.0f && r.h > 0.0f)
                                clickPoint(r.x + r.w * 0.5f,
                                           r.y + r.h * 0.5f);
                        };
                        auto actionRect = [&](int action) {
                            for (const QueueActionRect& qa :
                                 ehud.queueActionRects)
                                if (qa.action == action) return qa.rect;
                            return SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
                        };
                        auto actionEnabled = [&](int action) {
                            for (const QueueActionRect& qa :
                                 ehud.queueActionRects)
                                if (qa.action == action) return qa.enabled;
                            return false;
                        };
                        auto clickAction = [&](int action) {
                            const SDL_FRect r = actionRect(action);
                            if (r.w > 0.0f && r.h > 0.0f)
                                clickPoint(r.x + r.w * 0.5f,
                                           r.y + r.h * 0.5f);
                        };

                        drawQueue();
                        clickQueueIcon(1);
                        drawQueue();
                        const bool selectedOk =
                            ehud.queueSelectedIndex == 1 &&
                            ehud.queueSelectedType == 8 &&
                            ehud.queueActionRects.size() == 3;
                        // Курсор вне иконок: выбор и кнопки обязаны остаться.
                        ehud.queueHoverIndex = -1;
                        drawQueue();
                        const bool persistentOk =
                            ehud.queueSelectedIndex == 1 &&
                            ehud.queueActionRects.size() == 3;

                        clickAction(0);
                        const BuildingState* afterFrontSel =
                            esim.findBuilding(mainBldId);
                        drawQueue();
                        const bool frontSelOk =
                            afterFrontSel &&
                            afterFrontSel->queue ==
                                std::vector<int>({8, 3, 3}) &&
                            ehud.queueSelectedIndex == 0 &&
                            !actionEnabled(0) && actionEnabled(1);

                        clickAction(1);
                        const BuildingState* afterEndSel =
                            esim.findBuilding(mainBldId);
                        drawQueue();
                        const bool endSelOk =
                            afterEndSel &&
                            afterEndSel->queue ==
                                std::vector<int>({3, 3, 8}) &&
                            ehud.queueSelectedIndex == 2 &&
                            actionEnabled(0) && !actionEnabled(1);

                        clickAction(2);
                        const BuildingState* afterDelSel =
                            esim.findBuilding(mainBldId);
                        drawQueue();
                        const bool deleteSelOk =
                            afterDelSel &&
                            afterDelSel->queue == std::vector<int>({3, 3}) &&
                            ehud.queueSelectedIndex == -1 &&
                            ehud.queueActionRects.empty();

                        // Клик по первому слоту (текущий produceType) не
                        // выбирает активный заказ.
                        const SDL_FRect strip = ehud.queueStripRect;
                        clickPoint(strip.x + float(gUi.bottom.queueSize) * 0.5f,
                                   strip.y + float(gUi.bottom.queueSize) * 0.5f);
                        drawQueue();
                        const bool activeNotSelectable =
                            ehud.queueSelectedIndex == -1 &&
                            ehud.queueActionRects.empty() &&
                            qb->produceType == 4;

                        clickQueueIcon(0);
                        drawQueue();
                        const bool reselected =
                            ehud.queueSelectedIndex == 0;
                        qb->queue.push_back(8);
                        drawQueue();
                        const bool externalChangeOk =
                            ehud.queueSelectedIndex == -1 &&
                            ehud.queueActionRects.empty();

                        check("очередь HUD: ЛКМ выбирает ожидающий заказ и кнопки остаются без наведения",
                              selectedOk && persistentOk);
                        check("очередь HUD: выбранный заказ двигается ←/→ и удаляется ×",
                              frontSelOk && endSelOk && deleteSelOk);
                        check("очередь HUD: активный заказ не выбирается, внешнее изменение сбрасывает выбор",
                              activeNotSelectable && reselected &&
                                  externalChangeOk);
                    }
                }
            }

        // Тест миникарты: попадание, клики и туман на кнопках HUD.
        {
            MinimapLayoutConfig mmCfg = gUi.minimap;
            mmCfg.enabled = true;
            const SDL_FRect mmRect =
                minimapRectOnScreen(mmCfg, kWidth, kHeight);
            check("миникарта: прямоугольник на экране валиден",
                  mmRect.w > 16.0f && mmRect.h > 16.0f);

            const float midX = mmRect.x + mmRect.w * 0.5f;
            const float midY = mmRect.y + mmRect.h * 0.5f;
            check("миникарта: центр и углы попадают в minimapContains",
                  minimapContains(mmCfg, kWidth, kHeight, midX, midY) &&
                      minimapContains(mmCfg, kWidth, kHeight,
                                      mmRect.x + 1.0f, mmRect.y + 1.0f) &&
                      !minimapContains(mmCfg, kWidth, kHeight,
                                       mmRect.x - 5.0f, midY));

            int cx = -1, cy = -1;
            minimapCellAt(mmCfg, kWidth, kHeight, mmRect.x, mmRect.y, 64, 64,
                          cx, cy);
            check("миникарта: левый верхний угол -> (0, 0)",
                  cx == 0 && cy == 0);

            minimapCellAt(mmCfg, kWidth, kHeight, mmRect.x + mmRect.w + 50.0f,
                          mmRect.y + mmRect.h + 50.0f, 64, 64, cx, cy);
            check("миникарта: выход за правый нижний край зажат в (63, 63)",
                  cx == 63 && cy == 63);

            ecam.x = 0.0f;
            ecam.y = 0.0f;
            session.appState().selection = {w1.id};
            session.appState().selectedBuilding = -1;

            SDL_Event mmLmb{};
            mmLmb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            mmLmb.button.button = SDL_BUTTON_LEFT;
            mmLmb.button.x = mmRect.x + mmRect.w * 0.75f;
            mmLmb.button.y = mmRect.y + mmRect.h * 0.75f;
            session.handleEvent(mmLmb, running);

            SDL_Event mmLmbUp{};
            mmLmbUp.type = SDL_EVENT_MOUSE_BUTTON_UP;
            mmLmbUp.button.button = SDL_BUTTON_LEFT;
            mmLmbUp.button.x = mmLmb.button.x;
            mmLmbUp.button.y = mmLmb.button.y;
            session.handleEvent(mmLmbUp, running);
            check("миникарта: ЛКМ переносит камеру в целевой сектор",
                  ecam.x > 0.0f || ecam.y > 0.0f);

            SDL_Event mmRmb{};
            mmRmb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            mmRmb.button.button = SDL_BUTTON_RIGHT;
            mmRmb.button.x = mmRect.x + mmRect.w * 0.25f;
            mmRmb.button.y = mmRect.y + mmRect.h * 0.25f;
            session.handleEvent(mmRmb, running);
            const UnitState* movedU = esim.findUnit(w1.id);
            check("миникарта: ПКМ выдаёт orderMove выделенному юниту",
                  movedU && movedU->action == UnitAction::Move);

            session.appState().selection.clear();
            session.appState().selectedBuilding = mainBldId;
            session.handleEvent(mmRmb, running);
            const BuildingState* rallyB = esim.findBuilding(mainBldId);
            check("миникарта: ПКМ при выбранном здании ставит rallyPoint",
                  rallyB && rallyB->rallyX >= 0 && rallyB->rallyY >= 0);

            Content fogTestContent = content;
            fogTestContent.map.width = 16;
            fogTestContent.map.height = 16;
            fogTestContent.map.tiles.assign(16 * 16, 1);
            FogState emptyFog;
            (void)initFog(emptyFog, 16, 16);
            UiContext hCtx;
            hCtx.cmdPage = 2;
            const std::vector<CmdButton> hBtns = buildCommands(
                esim, fogTestContent, {w1.id}, -1, side, &emptyFog, hCtx);
            bool harvestLocked = false;
            for (const CmdButton& cb : hBtns) {
                if (cb.kind == CmdKind::Harvest && !cb.enabled &&
                    cb.disabledReason == "не разведано")
                    harvestLocked = true;
            }
            check("hud: кнопки добычи блокируются при неразведанных ресурсах",
                  harvestLocked);
        }

        // 10. Клик ПКМ по плашке ресурсов не должен проваливаться на карту
        // и отдавать приказ движения выделенному юниту.
        {
            orderStop(esim, w1.id);
            session.appState().selection = {w1.id};
            session.appState().selectedBuilding = -1;
            drawUi(ren, fontAtlas, esim, session.appState().selection,
                   content.catalog, content.rules, unitAtlas, -1, &content,
                   &tileAtlas, side, ehud, &efog);

            const SDL_FRect resBox = resourcesBarRect(ehud);
            bool rmbBlocked = false;
            if (resBox.w > 0.0f && resBox.h > 0.0f) {
                SDL_Event rmbRes{};
                rmbRes.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                rmbRes.button.button = SDL_BUTTON_RIGHT;
                rmbRes.button.clicks = 1;
                rmbRes.button.x = resBox.x + resBox.w * 0.5f;
                rmbRes.button.y = resBox.y + resBox.h * 0.5f;
                session.handleEvent(rmbRes, running);

                const UnitState* uAfter = esim.findUnit(w1.id);
                rmbBlocked = uAfter && uAfter->action == UnitAction::Idle;
            }
            check("плашка ресурсов: клик ПКМ не отдаёт приказ на карту",
                  rmbBlocked);
        }

        // 11. Смена масштаба интерфейса пересчитывает логический размер
        // экрана и вьюпорт камеры без расхождения границ.
        {
            const int prevScale = settings.uiScale;
            const int prevW = kWidth;
            const int prevH = kHeight;
            settings.uiScale = 150;
            applyDisplaySettings(win, ren, settings, false);
            syncGameCameraViewport(ecam, kWidth, kHeight);
            const bool scaledOk =
                (kWidth != prevW || kHeight != prevH) &&
                std::abs(ecam.viewW - gameViewportRect(kWidth, kHeight).w) < 0.5f &&
                std::abs(ecam.viewH - gameViewportRect(kWidth, kHeight).h) < 0.5f;
            settings.uiScale = prevScale;
            applyDisplaySettings(win, ren, settings, false);
            syncGameCameraViewport(ecam, kWidth, kHeight);
            check("экран: смена uiScale синхронизирует вьюпорт камеры",
                  scaledOk);
        }

        // 12. Экран настроек (runSettings): взаимодействие со строками 11 и 12
        // (разрешение окна и масштаб интерфейса) через очередь событий SDL.
        {
            GameSettings uiSet;
            uiSet.fullscreen = false;
            uiSet.resolution = 2;  // 1280x720
            uiSet.uiScale = 100;

            const std::vector<SettingsRowRect> rows = settingsLayout();
            const SDL_FRect doneBtn = settingsDoneRect();
            bool settingsOk = false;
            if (rows.size() >= 13) {
                auto pushClick = [&](float x, float y) {
                    SDL_Event down{};
                    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    down.button.button = SDL_BUTTON_LEFT;
                    down.button.clicks = 1;
                    down.button.x = x;
                    down.button.y = y;
                    SDL_PushEvent(&down);

                    SDL_Event up{};
                    up.type = SDL_EVENT_MOUSE_BUTTON_UP;
                    up.button.button = SDL_BUTTON_LEFT;
                    up.button.clicks = 1;
                    up.button.x = x;
                    up.button.y = y;
                    SDL_PushEvent(&up);
                };

                // Клик по кнопке "+" строки 12 (разрешение: 2 -> 3)
                pushClick(rows[12].plus.x + rows[12].plus.w * 0.5f,
                          rows[12].plus.y + rows[12].plus.h * 0.5f);
                // Клик по кнопке "+" строки 13 (масштаб: 100 -> 125)
                pushClick(rows[13].plus.x + rows[13].plus.w * 0.5f,
                          rows[13].plus.y + rows[13].plus.h * 0.5f);
                // Клик по кнопке "Готово" для выхода из цикла runSettings
                pushClick(doneBtn.x + doneBtn.w * 0.5f,
                          doneBtn.y + doneBtn.h * 0.5f);

                const bool changed = runSettings(ren, fontAtlas, uiSet, nullptr, nullptr);
                settingsOk = changed && uiSet.resolution == 3 && uiSet.uiScale == 125;
            }
            // Возвращаем глобальный kWidth/kHeight в исходное состояние
            applyDisplaySettings(win, ren, settings, false);
            syncGameCameraViewport(ecam, kWidth, kHeight);
            check("настройки: переключение разрешения (строка 12) и масштаба (строка 13)",
                  settingsOk);
        }

        // 12.1. Кнопка «По умолчанию»: все пункты возвращаются к базовым.
        {
            GameSettings defSet;
            defSet.musicVolume = 10;
            defSet.soundVolume = 15;
            defSet.gameSpeed = 250;
            defSet.difficult = 1;
            defSet.mapZoom = 1;
            defSet.showUnitStanceBadges = false;
            defSet.unitSpriteOffsetY = 15;

            const SDL_FRect defBtn = settingsDefaultsRect();
            SDL_Event click{};
            click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            click.button.button = SDL_BUTTON_LEFT;
            click.button.clicks = 1;
            click.button.x = defBtn.x + defBtn.w * 0.5f;
            click.button.y = defBtn.y + defBtn.h * 0.5f;
            SDL_PushEvent(&click);

            // Выходим Esc: после сброса раскладка меняется, и клик по
            // «Готово» пришёлся бы по старым координатам.
            SDL_Event esc{};
            esc.type = SDL_EVENT_KEY_DOWN;
            esc.key.scancode = SDL_SCANCODE_ESCAPE;
            SDL_PushEvent(&esc);

            const bool defChanged =
                runSettings(ren, fontAtlas, defSet, nullptr, nullptr);
            const GameSettings base;
            check("настройки: кнопка «По умолчанию» сбрасывает значения",
                  defChanged && defSet.musicVolume == base.musicVolume &&
                      defSet.soundVolume == base.soundVolume &&
                      defSet.gameSpeed == base.gameSpeed &&
                      defSet.difficult == base.difficult &&
                      defSet.mapZoom == base.mapZoom &&
                      defSet.showUnitStanceBadges ==
                          base.showUnitStanceBadges &&
                      defSet.unitSpriteOffsetY == base.unitSpriteOffsetY);
            check("настройки: зум карты по умолчанию 3x",
                  GameSettings{}.mapZoom == 3);
            check("скорость: 100 % = прежние 50 % темпа",
                  std::abs(gameSpeedFactor(100) - 0.5) < 1e-9 &&
                      std::abs(gameSpeedFactor(300) - 1.5) < 1e-9);

            applyDisplaySettings(win, ren, settings, false);
            syncGameCameraViewport(ecam, kWidth, kHeight);
        }

        // 12.2. Геометрия спрайтов: катапульта центрируется по клетке,
        // обычный юнит остаётся на нижней привязке; настройка сдвигает
        // оба варианта на заданный процент клетки.
        {
            const auto near = [](float a, float b) {
                return std::abs(a - b) < 0.001f;
            };
            const SDL_FRect small =
                unitSpriteRect(100.0f, 200.0f, 64.0f, false, 0);
            const SDL_FRect big =
                unitSpriteRect(100.0f, 200.0f, 64.0f, true, 0);
            check("спрайт: катапульта центрируется по клетке",
                  near(big.x + big.w / 2.0f, 132.0f) &&
                      near(big.y + big.h / 2.0f, 232.0f));
            check("спрайт: обычный юнит остаётся на нижней границе",
                  near(small.y + small.h, 264.0f));
            const SDL_FRect shifted =
                unitSpriteRect(100.0f, 200.0f, 64.0f, true, 5);
            check("спрайт: смещение +5 % сдвигает вниз на 0.05 клетки",
                  near(shifted.y - big.y, 3.2f));
        }

        // 13. Перевод экранных координат в клетку (screenToCell) на маленькой
        // центрированной карте: клик левее/выше (0, 0) должен давать -1, а не 0.
        {
            MapData smallMap;
            smallMap.width = 16;
            smallMap.height = 16;
            smallMap.tiles.assign(16 * 16, 1);

            Camera smallCam;
            smallCam.zoom = 2;
            smallCam.x = 0.0f;
            smallCam.y = 0.0f;
            smallCam.viewW = 1000.0f;
            smallCam.viewH = 650.0f;

            int cxIn = 99, cyIn = 99;
            screenToCell(244.0f + 4.0f, 69.0f + 4.0f, smallCam, smallMap,
                         cxIn, cyIn);

            int cxOut = 99, cyOut = 99;
            screenToCell(244.0f - 8.0f, 69.0f - 8.0f, smallCam, smallMap,
                         cxOut, cyOut);

            check("screenToCell: левее и выше границы карты даёт (-1, -1)",
                  cxIn == 0 && cyIn == 0 && cxOut == -1 && cyOut == -1);
        }

        // 14. Панель отряда: при большом выделении колесо листает иконки,
        // клик по видимой иконке выбирает правильного юнита.
        {
            std::vector<int> big;
            big.reserve(br::kMaxSquadSize);
            for (int i = 0; i < br::kMaxSquadSize; ++i) {
                br::UnitState u;
                u.id = esim.nextUnitId++;
                u.type = 0;
                u.owner = side;
                u.x = (20 + (i % 10)) * br::kCellUnits + br::kCellUnits / 2;
                u.y = (20 + (i / 10)) * br::kCellUnits + br::kCellUnits / 2;
                u.hp = 50;
                u.alive = true;
                esim.units.push_back(u);
                big.push_back(u.id);
            }
            session.appState().selection = big;
            session.appState().selectedBuilding = -1;
            session.appState().squadScroll = 0;

            const int zoomBefore = ecam.zoom;
            SDL_Event wheel{};
            wheel.type = SDL_EVENT_MOUSE_WHEEL;
            wheel.wheel.y = -1.0f;
            wheel.wheel.mouse_x = 100.0f;
            wheel.wheel.mouse_y = float(kHeight) - 10.0f;
            session.handleEvent(wheel, running);
            const SquadView scrolled = squadView(
                esim, session.appState().selection, kWidth,
                session.appState().squadScroll);
            check("панель отряда: колесо листает выделение, не меняя зум",
                  session.appState().squadScroll > 0 && scrolled.scroll > 0 &&
                      ecam.zoom == zoomBefore &&
                      scrolled.liveCount == br::kMaxSquadSize);

            SDL_Event iconClick{};
            iconClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            iconClick.button.button = SDL_BUTTON_LEFT;
            iconClick.button.clicks = 1;
            iconClick.button.x =
                float(gUi.bottom.squadX) + float(gUi.bottom.squadSize) * 0.5f;
            iconClick.button.y =
                float(kHeight - gUi.bottom.height + gUi.bottom.squadY) +
                float(gUi.bottom.squadSize) * 0.5f;
            session.handleEvent(iconClick, running);
            const bool clickedRight =
                !scrolled.ids.empty() &&
                session.appState().selection.size() == 1 &&
                session.appState().selection.front() == scrolled.ids.front() &&
                session.appState().squadScroll == 0;
            check("панель отряда: клик в прокрученном окне выбирает нужного",
                  clickedRight);
        }
        // 15. ПКМ-приказ движения во время замаха: атака не срывается,
        // приказ откладывается до удара.
        {
            esim.units.clear();
            esim.buildings.clear();
            UnitState me;
            me.id = esim.nextUnitId++;
            me.type = 4;
            me.owner = side;
            me.x = 10 * kCellUnits + kCellUnits / 2;
            me.y = 10 * kCellUnits + kCellUnits / 2;
            me.hp = 500;
            me.alive = true;
            me.action = UnitAction::Attack;
            me.autoTarget = false;
            me.attackPhase = 1;
            me.attackTicksLeft = 2;
            esim.units.push_back(me);
            UnitState foe = me;
            foe.id = esim.nextUnitId++;
            foe.owner = side == 0 ? 1 : 0;
            foe.x = 11 * kCellUnits + kCellUnits / 2;
            foe.y = 10 * kCellUnits + kCellUnits / 2;
            foe.action = UnitAction::Idle;
            foe.attackPhase = 0;
            foe.attackTicksLeft = 0;
            foe.targetId = -1;
            const int foeId = foe.id;
            esim.units.push_back(foe);
            if (UnitState* u = esim.findUnit(me.id)) u->targetId = foeId;
            esim.rebuildOccupancy();

            int tx = -1;
            int ty = -1;
            const int ux = me.x / kCellUnits;
            const int uy = me.y / kCellUnits;
            static const int kOff[][2] = {
                {2, 0}, {-2, 0}, {0, 2}, {0, -2},
                {1, 1}, {-1, -1}, {2, 2}, {-2, -2}};
            for (const auto& o : kOff) {
                const int nx = ux + o[0];
                const int ny = uy + o[1];
                if (nx < 0 || ny < 0 || nx >= esim.grid.width ||
                    ny >= esim.grid.height)
                    continue;
                if (!esim.grid.free(nx, ny)) continue;
                bool busy = false;
                for (const UnitState& other : esim.units)
                    if (other.alive && other.x / kCellUnits == nx &&
                        other.y / kCellUnits == ny) {
                        busy = true;
                        break;
                    }
                if (busy) continue;
                if (findPath(esim.grid, ux, uy, nx, ny).empty()) continue;
                tx = nx;
                ty = ny;
                break;
            }

            centerCameraOnPlayer(ecam, content.map, esim, side);
            clampCamera(ecam, content.map);
            syncGameCameraViewport(ecam, kWidth, kHeight);
            session.appState() = AppState{};
            session.appState().selection = {me.id};
            const float px = ecam.worldToScreenX(
                float(tx * kCellUnits + kCellUnits / 2) / float(kSubPixel),
                content.map);
            const float py = ecam.worldToScreenY(
                float(ty * kCellUnits + kCellUnits / 2) / float(kSubPixel),
                content.map);
            SDL_Event rmb{};
            rmb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            rmb.button.button = SDL_BUTTON_RIGHT;
            rmb.button.clicks = 1;
            rmb.button.x = px;
            rmb.button.y = py;
            session.handleEvent(rmb, running);
            const UnitState* queued = esim.findUnit(me.id);
            check("ПКМ: приказ движения во время замаха отложен",
                  tx >= 0 && queued && queued->queuedMove &&
                      queued->action == UnitAction::Attack &&
                      queued->targetId == foeId);
        }
        destroyHudTextures(ehud);
        }
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    // Иконка исследования лука в лесопилке должна расти вместе с уровнем:
    // у кнопки есть branch, поэтому HUD считает bow + researchLevel.
    {
        SimState ms = initSim(content, simSeed);
        ms.aiEnabled = 0;
        const char* sawKey = (side == 1) ? "sawmill_kungi" : "sawmill";
        if (const BuildingInfo* saw = content.rules.buildingByKey(sawKey)) {
            BuildingState b;
            b.id = ms.nextBuildingId++;
            b.type = saw->id;
            b.owner = side;
            b.size = saw->size;
            b.hp = saw->health;
            b.alive = true;
            b.cx = 12;
            b.cy = 12;
            ms.buildings.push_back(b);
            ms.research[side].archer = 1;
            UiContext ctx;
            const std::vector<CmdButton> btns =
                buildCommands(ms, content, {}, b.id, side, nullptr, ctx);
            int bowIcon = -1;
            for (const CmdButton& cb : btns)
                if (cb.kind == CmdKind::Research) bowIcon = cb.icon;
            check("лесопилка: иконка лука обновилась после исследования",
                  bowIcon == gUi.buttons.bow + 1);
        }
    }

    // Конюшня: после третьего исследования researchLevel == 3, но
    // иконка должна остаться на третьей лошади (base + 2), а не уехать
    // на иконку дороги base + 3. Кнопка на максимуме остаётся серой.
    {
        SimState ms = initSim(content, simSeed);
        ms.aiEnabled = 0;
        const char* stableKey = (side == 1) ? "pen" : "stable";
        if (const BuildingInfo* stable =
                content.rules.buildingByKey(stableKey)) {
            BuildingState b;
            b.id = ms.nextBuildingId++;
            b.type = stable->id;
            b.owner = side;
            b.size = stable->size;
            b.hp = stable->health;
            b.alive = true;
            b.cx = 12;
            b.cy = 12;
            ms.buildings.push_back(b);
            bool iconsOk = true;
            bool maxDisabled = false;
            for (int level = 0; level <= 3; ++level) {
                ms.research[side].horse = level;
                UiContext ctx;
                const std::vector<CmdButton> btns =
                    buildCommands(ms, content, {}, b.id, side, nullptr, ctx);
                const CmdButton* horse = nullptr;
                for (const CmdButton& cb : btns)
                    if (cb.kind == CmdKind::Research) horse = &cb;
                const int expected =
                    gUi.buttons.horse + std::min(level, 2);
                if (!horse || horse->icon != expected) iconsOk = false;
                if (level == 3)
                    maxDisabled = horse && !horse->enabled;
            }
            check("конюшня: максимум лошади остаётся на иконке 15",
                  iconsOk);
            check("конюшня: исследование на максимуме серое",
                  maxDisabled);
        }
    }

    std::printf("итог: %s\n", fails == 0 ? "ввод и движение работают"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
