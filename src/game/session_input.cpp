// game/session_input — обработка ввода игровой сессии.
//
// Вынесено из session.cpp, чтобы файл не превышал лимит архитектурных
// правил (800 строк): здесь события SDL, мышь, клавиатура и миникарта;
// в session.cpp остаются жизненный цикл, шаг симуляции и отрисовка.
//
// Зависимости: core, data/savegame, game/selection, ui/*.

#include "game/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/file_io.h"
#include "core/group.h"
#include "core/units.h"
#include "data/savegame.h"
#include "game/selection.h"
#include "render/world_view.h"
#include "ui/hud_minimap.h"
#include "ui/cursors.h"
#include "ui/menu.h"
#include "ui/intro.h"
#include "ui/research.h"
#include "ui/debug_menu.h"

namespace {

// Ищет id здания по ключу в правилах.
int findBuildingId(const br::Rules& rules, const char* key) {
    for (const br::BuildingInfo& bi : rules.buildings)
        if (bi.key == key) return bi.id;
    return -1;
}

}  // namespace

int GameSession::resolveAutoTrackIndex(int fsMus) const {
    const int n = int(trackFiles_.size());
    if (n <= 0) return -1;
    for (int i = 0; i < n; ++i)
        if (std::size_t(i) < trackCatalog_.size() &&
            trackCatalog_[std::size_t(i)].id == fsMus)
            return i;
    return ((fsMus % n) + n) % n;
}

void GameSession::releaseUnselectedMoveOnly() {
    for (br::UnitState& u : sim_.units) {
        if (!u.alive || u.owner != playerSide_ ||
            u.stance != br::UnitStance::MoveOnly)
            continue;
        const bool selected =
            std::find(gApp.selection.begin(), gApp.selection.end(), u.id) !=
            gApp.selection.end();
        if (selected) {
            u.revertMoveOnlyOnArrive = false;
        } else if (u.action == br::UnitAction::Move) {
            u.revertMoveOnlyOnArrive = true;
        } else {
            u.stance = br::UnitStance::Normal;
            u.revertMoveOnlyOnArrive = false;
        }
    }
}

bool GameSession::executeCommandButton(const CmdButton& cb) {    if (cb.kind == CmdKind::None) return false;
    if (cb.kind == CmdKind::Back || cb.kind == CmdKind::Cancel) {
        if (cb.kind == CmdKind::Cancel && gApp.selectedBuilding >= 0) {
            const br::BuildingState* b =
                sim_.findBuilding(gApp.selectedBuilding);
            if (b && b->buildProgress > 0) {
                if (br::cancelBuildingConstruction(
                        sim_, content_, gApp.selectedBuilding)) {
                    applyDestroyedBuildings(sim_, content_);
                    gApp.selectedBuilding = -1;
                    gApp.cmdPage = 0;
                    return true;
                }
            }
            if (b && b->buildProgress <= 0 && b->produceType >= 0) {
                std::string why;
                br::cancelProduceOrder(sim_, content_, gApp.selectedBuilding,
                                       &why);
                return true;
            }
            if (cb.arg >= 0 &&
                br::cancelResearch(sim_, content_, playerSide_, cb.arg))
                return true;
        }
        gApp.cmdPage = 0;
        gApp.selectedBuilding = -1;
        buildPreview_ = BuildPreview{};
        std::printf("меню: отмена\n");
    } else if (cb.kind == CmdKind::BuildMenu) {
        gApp.cmdPage = 1;
        std::printf("меню: что строить\n");
    } else if (cb.kind == CmdKind::HarvestMenu) {
        gApp.cmdPage = 2;
        std::printf("меню: что добывать\n");
    } else if (cb.kind == CmdKind::Page) {
        gApp.cmdPage = cb.page != 0 ? cb.page : cb.arg;
        std::printf("меню: страница %d\n", gApp.cmdPage);
    } else if (cb.kind == CmdKind::Info) {
        if (cb.infoKind == 1) {
            int people = 0;
            for (const br::UnitState& u : sim_.units)
                if (u.alive && u.owner == playerSide_) ++people;
            std::printf("люди: %d\n", people);
        } else {
            std::printf("пища: учитывается по числу людей\n");
        }
    } else if (cb.kind == CmdKind::Path) {
        gApp.pendingPath = true;
        gApp.pendingWall = false;
        gApp.pendingOrder = 0;
        gApp.pendingRepair = false;
        gApp.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("дорога: укажите клетку (ЛКМ — строить, ПКМ — отмена)\n");
    } else if (cb.kind == CmdKind::Wall) {
        gApp.pendingWall = true;
        gApp.pendingPath = false;
        gApp.pendingOrder = 0;
        gApp.pendingRepair = false;
        gApp.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("частокол: укажите клетку (ЛКМ — строить, ПКМ — отмена)\n");
    } else if (cb.kind == CmdKind::Move) {
        bool anyMove = false;
        for (int id : gApp.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_ &&
                u->stance == br::UnitStance::MoveOnly)
                anyMove = true;
        }
        for (int id : gApp.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (!u || !u->alive || u->owner != playerSide_) continue;
            u->stance = anyMove ? br::UnitStance::Normal
                                : br::UnitStance::MoveOnly;
            u->revertMoveOnlyOnArrive = false;
        }
        gApp.pendingOrder = anyMove ? 0 : 1;
        gApp.pendingRepair = false;
        gApp.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf(anyMove ? "идти: режим выключен\n"
                            : "идти: выберите точку\n");
    } else if (cb.kind == CmdKind::Repair) {
        gApp.pendingOrder = 3;
        gApp.pendingRepair = false;
        gApp.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("ремонт: выберите своё повреждённое здание\n");
    } else if (cb.kind == CmdKind::Attack) {
        for (int id : gApp.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_) {
                u->stance = br::UnitStance::Normal;
                u->revertMoveOnlyOnArrive = false;
            }
        }
        gApp.pendingOrder = 2;
        gApp.pendingRepair = false;
        gApp.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("атака: выберите цель\n");
    } else if (cb.kind == CmdKind::Stop) {
        for (int id : gApp.selection) br::orderStop(sim_, id);
        std::printf("стой: приказ отдан\n");
    } else if (cb.kind == CmdKind::Shield) {
        std::printf("щит: пассивная защита, уровень — в исследованиях\n");
    } else if (cb.kind == CmdKind::Hold) {
        bool anyHold = false;
        for (int id : gApp.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_ &&
                u->stance == br::UnitStance::Hold)
                anyHold = true;
        }
        for (int id : gApp.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (!u || !u->alive || u->owner != playerSide_) continue;
            u->stance = anyHold ? br::UnitStance::Normal
                                : br::UnitStance::Hold;
            u->revertMoveOnlyOnArrive = false;
            if (!anyHold) {
                u->targetId = -1;
                u->targetBuildingId = -1;
                u->attackPhase = 0;
                u->attackTicksLeft = 0;
                u->path.clear();
                u->pathIndex = 0;
                u->targetX = -1;
                u->targetY = -1;
                u->action = br::UnitAction::Idle;
            }
        }
        std::printf(anyHold ? "держать: обычный режим\n"
                            : "держать: держать позицию\n");
    } else if (cb.kind == CmdKind::Spell) {
        gApp.pendingSpell = cb.arg;
        gApp.pendingOrder = 0;
        std::printf("магия: выберите цель (%s)\n", cb.name.c_str());
    } else if (cb.kind == CmdKind::Harvest) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        const bool mine = (cb.arg != 0);
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int okH = br::orderGroupHarvest(
            sim_, content_, gApp.selection, mine, activeFog);
        std::printf("%s: приказ получили %d\n", mine ? "шахта" : "лес", okH);
        gApp.cmdPage = 0;
    } else if (cb.kind == CmdKind::Deliver) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        for (int id : gApp.selection)
            br::orderDeliverCargo(sim_, content_, id);
        gApp.cmdPage = 0;
    } else if (cb.kind == CmdKind::DropCargo) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        for (int id : gApp.selection) br::dropCargo(sim_, id);
        gApp.cmdPage = 0;
    } else if (cb.kind == CmdKind::Build) {
        buildPreview_.type = cb.arg;
        buildPreview_.size = 2;
        for (const br::BuildingInfo& bi : content_.rules.buildings)
            if (bi.id == cb.arg) buildPreview_.size = bi.size;
        std::printf("команда: строим %s (ЛКМ — место, ПКМ — отмена)\n",
                    cb.name.c_str());
    } else if (cb.kind == CmdKind::Research) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        if (cb.researchLevel > 0) {
            const int current =
                br::researchLevel(sim_, playerSide_, cb.arg);
            if (current + 1 != cb.researchLevel) {
                std::printf("команда: сначала предыдущий уровень\n");
                return true;
            }
        }
        std::string why;
        if (br::requestResearch(sim_, content_, playerSide_, cb.arg, &why))
            std::printf("команда: исследование %s запущено\n",
                        cb.name.c_str());
        else
            std::printf("команда: нельзя: %s\n", why.c_str());
    } else if (cb.kind == CmdKind::Hire) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        const bool shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        const int repeat = shift ? 5 : 1;
        int done = 0;
        std::string why;
        for (int n = 0; n < repeat; ++n) {
            if (!br::orderProduce(sim_, content_, gApp.selectedBuilding,
                                  cb.arg, &why))
                break;
            ++done;
        }
        if (done > 0)
            std::printf("команда: заказано %d x %s\n", done, cb.name.c_str());
        else
            std::printf("команда: нельзя: %s\n", why.c_str());
    }
    return true;
}

void GameSession::handleEvent(const SDL_Event& rawEv, bool& running) {
    if (rawEv.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_, settings_,
                                 false);
        clampCamera(cam_, map_);
        return;
    }
    if (rawEv.type == SDL_EVENT_KEY_DOWN &&
        (rawEv.key.scancode == SDL_SCANCODE_RETURN ||
         rawEv.key.scancode == SDL_SCANCODE_KP_ENTER) &&
        (rawEv.key.mod & SDL_KMOD_ALT) != 0) {
        settings_.fullscreen = !settings_.fullscreen;
        br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_, settings_,
                                 true);
        clampCamera(cam_, map_);
        br::saveSettings("settings.json", settings_);
        return;
    }

    SDL_Event ev = rawEv;
    SDL_ConvertEventToRenderCoordinates(ren_, &ev);
    // Пока открыт брифинг, любое нажатие его закрывает.
    if (briefingVisible_ && (ev.type == SDL_EVENT_KEY_DOWN ||
                             ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
        briefingVisible_ = false;
        accumulator_ = 0.0;
        lastCounter_ = SDL_GetPerformanceCounter();
        lastGroupKeyIndex_ = -1;
        lastClickUnitId_ = -1;
        return;
    }
    if (helpVisible_) {
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            if (keyCfg_.help.matches(ev.key.scancode) ||
                keyCfg_.quit.matches(ev.key.scancode)) {
                helpVisible_ = false;
                accumulator_ = 0.0;
                lastCounter_ = SDL_GetPerformanceCounter();
                lastGroupKeyIndex_ = -1;
                lastClickUnitId_ = -1;
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            helpVisible_ = false;
            accumulator_ = 0.0;
            lastCounter_ = SDL_GetPerformanceCounter();
            lastGroupKeyIndex_ = -1;
            lastClickUnitId_ = -1;
        }
        return;
    }
    // Экран конца миссии: ввод только в него.
    if (endMenu_.visible()) {
        switch (endMenu_.handleEvent(ev)) {
            case br::EndResult::NextMission:
                endMenu_.close();
                running = false;
                nextMissionRequested_ = true;
                restartRequested_ = false;
                exitToMenu_ = false;
                break;
            case br::EndResult::Restart:
                endMenu_.close();
                running = false;
                restartRequested_ = true;
                exitToMenu_ = false;
                break;
            case br::EndResult::MainMenu:
                endMenu_.close();
                running = false;
                exitToMenu_ = true;
                break;
            case br::EndResult::Quit:
                endMenu_.close();
                running = false;
                exitToMenu_ = false;
                break;
            default:
                break;
        }
        return;
    }

    // В паузе весь ввод идёт в меню паузы.
    if (pauseMenu_.visible()) {
        switch (pauseMenu_.handleEvent(ev)) {
            case br::PauseResult::Resume:
                pauseMenu_.close();
                accumulator_ = 0.0;
                lastCounter_ = SDL_GetPerformanceCounter();
                break;
            case br::PauseResult::SaveGame:
                pauseMenu_.close();
                saveToSlotMenu();
                break;
            case br::PauseResult::LoadGame:
                pauseMenu_.close();
                loadFromSlotMenu();
                break;
            case br::PauseResult::Briefing:
                pauseMenu_.close();
                briefingVisible_ = true;
                break;
            case br::PauseResult::Music:
                br::setCursor(br::CursorKind::Default);
                if (br::runTrackSelect(ren_, hudFont_, settings_, &music_,
                                       trackCatalog_)) {
                    br::saveSettings("settings.json", settings_);
                    if (!trackFiles_.empty()) {
                        const int n = int(trackFiles_.size());
                        trackIndex_ =
                            ((settings_.musicTrack % n) + n) % n;
                    }
                }
                accumulator_ = 0.0;
                lastCounter_ = SDL_GetPerformanceCounter();
                break;
            case br::PauseResult::Settings:
                {
                    const int prevMode = settings_.musicMode;
                    br::setCursor(br::CursorKind::Default);
                    br::runSettings(ren_, hudFont_, settings_, &music_, &sound_,
                                    trackCatalog_);
                    br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_,
                                             settings_, true);
                    clampCamera(cam_, map_);
                    accumulator_ = 0.0;
                    lastCounter_ = SDL_GetPerformanceCounter();
                    br::applyCustomCommandKeys(keyCfg_,
                                               settings_.commandKeys);
                    br::applyCustomControlKeys(
                        keyCfg_, settings_.cameraKeys,
                        settings_.mouseSelect, settings_.mouseOrder);
                    br::applySettings(settings_, &music_, &sound_);
                    br::saveSettings("settings.json", settings_);
                    sim_.aiDifficult =
                        (settings_.difficult ||
                         content_.levelFile.difficult > 0)
                            ? 1
                            : 0;
                    if (settings_.musicMode == 2) {
                        music_.stop();
                    } else if (settings_.musicMode == 0 &&
                               prevMode != 0 && !trackFiles_.empty() &&
                               music_.init()) {
                        const int levelTrack =
                            resolveAutoTrackIndex(content_.levelFile.music);
                        trackIndex_ = levelTrack;
                        const bool loopSingle =
                            !settings_.musicAutoNext && settings_.musicLoop;
                        music_.playWav(trackFiles_[std::size_t(levelTrack)],
                                       loopSingle);
                    } else if (settings_.musicMode == 1 &&
                               !trackFiles_.empty()) {
                        const int n = int(trackFiles_.size());
                        trackIndex_ = ((settings_.musicTrack % n) + n) % n;
                    }
                }
                break;
            case br::PauseResult::MainMenu:
                pauseMenu_.close();
                running = false;
                exitToMenu_ = true;
                break;
            case br::PauseResult::Quit:
                pauseMenu_.close();
                running = false;
                exitToMenu_ = false;
                break;
            default:
                break;
        }
        return;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) handleMouseDown(ev);
    else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP) handleMouseUp(ev);
    else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        if (panning_) {
            panCameraBy(cam_, map_, ev.motion.x - panLastX_,
                        ev.motion.y - panLastY_);
            panLastX_ = ev.motion.x;
            panLastY_ = ev.motion.y;
        } else if (minimapDrag_) {
            int cx = 0;
            int cy = 0;
            minimapCellAt(gUi.minimap, kWidth, kHeight, ev.motion.x, ev.motion.y,
                          map_.width, map_.height, cx, cy);
            const float viewW = std::max(64.0f, panelFrame().x);
            const float viewH =
                std::max(64.0f, float(kHeight - gUi.bottom.height));
            cam_.x = (float(cx) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - viewW * 0.5f;
            cam_.y = (float(cy) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - viewH * 0.5f;
            clampCamera(cam_, map_);
        } else {
            boxMove(ev.motion.x, ev.motion.y);
        }
    }
    else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
        if (std::abs(ev.wheel.y) < 0.01f) return;
        // Колесо над интерфейсом не должно менять зум карты.
        const float mx = ev.wheel.mouse_x;
        const float my = ev.wheel.mouse_y;
        const SDL_FRect resBox = resourcesBarRect();
        const bool inResBox =
            (resBox.w > 0.0f && mx >= resBox.x && mx <= resBox.x + resBox.w &&
             my >= resBox.y && my <= resBox.y + resBox.h);
        if (mx >= panelFrame().x ||
            my >= float(kHeight - gUi.bottom.height) || inResBox ||
            minimapContains(gUi.minimap, kWidth, kHeight, mx, my)) {
            return;
        }
        const int next = cam_.zoom + (ev.wheel.y > 0.0f ? 1 : -1);
        zoomCameraAt(cam_, map_, ev.wheel.mouse_x, ev.wheel.mouse_y,
                     SDL_clamp(next, gUi.camera.zoomMin, gUi.camera.zoomMax));
    }
    else if (ev.type == SDL_EVENT_KEY_DOWN) handleKeyDown(ev, running);
}

void GameSession::handleMouseDown(const SDL_Event& ev) {
    // Новое нажатие сбрасывает флаги прошлого клика: отпускание могло прийти
    // за пределами окна и не сбросить их.
    gApp.commandClick = false;
    gApp.buildingClick = false;

    // Кнопка «?» (Справка) в правом нижнем углу правой панели.
    if (ev.button.button == keyCfg_.mouseSelect) {
        const SDL_FRect hr = helpButtonRect();
        if (ev.button.x >= hr.x && ev.button.x <= hr.x + hr.w &&
            ev.button.y >= hr.y && ev.button.y <= hr.y + hr.h) {
            helpVisible_ = true;
            return;
        }

        // Клик по плашке ресурсов не должен проваливаться в карту.
        const SDL_FRect resBox = resourcesBarRect();
        if (resBox.w > 0.0f && resBox.h > 0.0f &&
            ev.button.x >= resBox.x && ev.button.x <= resBox.x + resBox.w &&
            ev.button.y >= resBox.y && ev.button.y <= resBox.y + resBox.h) {
            gApp.commandClick = true;
            return;
        }

        // Клик по одному из индикаторов outLED: центрируем камеру на
        // клетке последнего события и не трогаем выделение отряда.
        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell = wbarLedRect(idx);
            if (ev.button.x < cell.x || ev.button.x > cell.x + cell.w ||
                ev.button.y < cell.y || ev.button.y > cell.y + cell.h)
                continue;
            if (sim_.ledX[idx] >= 0 && sim_.ledY[idx] >= 0) {
                const float viewW = panelFrame().x;
                const float viewH = float(kHeight - gUi.bottom.height);
                cam_.x = (float(sim_.ledX[idx]) + 0.5f) *
                             float(br::Tileset::kTileSide) *
                             float(cam_.zoom) -
                         viewW * 0.5f;
                cam_.y = (float(sim_.ledY[idx]) + 0.5f) *
                             float(br::Tileset::kTileSide) *
                             float(cam_.zoom) -
                         viewH * 0.5f;
                clampCamera(cam_, map_);
            }
            return;
        }

        // Клик по иконкам выделенного отряда в нижней панели.
        const UiBottom& bottom = gUi.bottom;
        const float bottomY = float(kHeight - bottom.height);
        if (ev.button.y >= bottomY && !gApp.selection.empty()) {
            const float step = float(bottom.squadSize + bottom.squadGap);
            const float sz = float(bottom.squadSize);
            const float y0 = bottomY + float(bottom.squadY);
            int shown = 0;
            for (int id : gApp.selection) {
                if (shown >= 8) break;
                const br::UnitState* u = sim_.findUnit(id);
                if (!u) continue;
                const float x0 = float(bottom.squadX) + float(shown) * step;
                if (ev.button.x >= x0 && ev.button.x <= x0 + sz &&
                    ev.button.y >= y0 && ev.button.y <= y0 + sz) {
                    const bool shift =
                        (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                    if (shift) {
                        gApp.selection.erase(
                            std::remove(gApp.selection.begin(),
                                        gApp.selection.end(), id),
                            gApp.selection.end());
                    } else {
                        gApp.selection = {id};
                    }
                    releaseUnselectedMoveOnly();
                    return;
                }
                ++shown;
            }
        }
    }

    // Средняя кнопка мыши — панорамирование камеры (PC-управление).
    if (ev.button.button == gUi.camera.panButton) {
        if (ev.button.x >= panelFrame().x ||
            ev.button.y >= float(kHeight - gUi.bottom.height) ||
            minimapContains(gUi.minimap, kWidth, kHeight, ev.button.x,
                            ev.button.y)) {
            return;
        }
        panning_ = true;
        panLastX_ = ev.button.x;
        panLastY_ = ev.button.y;
        return;
    }

    // Клик по миникарте: ЛКМ/протяжка двигает камеру, ПКМ отдаёт приказ.
    if (minimapContains(gUi.minimap, kWidth, kHeight, ev.button.x, ev.button.y)) {
        int mcx = 0;
        int mcy = 0;
        minimapCellAt(gUi.minimap, kWidth, kHeight, ev.button.x, ev.button.y,
                      map_.width, map_.height, mcx, mcy);
        if (ev.button.button == keyCfg_.mouseSelect) {
            minimapDrag_ = true;
            const float viewW = std::max(64.0f, panelFrame().x);
            const float viewH =
                std::max(64.0f, float(kHeight - gUi.bottom.height));
            cam_.x = (float(mcx) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - viewW * 0.5f;
            cam_.y = (float(mcy) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - viewH * 0.5f;
            clampCamera(cam_, map_);
            return;
        }
        if (ev.button.button == keyCfg_.mouseOrder && ordersAllowed() &&
            !gApp.selection.empty()) {
            int given = 0;
            if (gApp.selection.size() == 1) {
                given = br::orderMove(sim_, gApp.selection.front(), mcx, mcy) ? 1 : 0;
            } else {
                given = br::orderGroupMove(sim_, gApp.selection, mcx, mcy);
            }
            std::printf("миникарта: приказ %d юнит(ам) в (%d,%d)\n", given, mcx,
                        mcy);
            return;
        }
        return;
    }

    int cx = 0;
    int cy = 0;
    screenToCell(ev.button.x, ev.button.y, cam_, map_, cx, cy);
    const HoverTarget hit = findHoverTargetAt(ev.button.x, ev.button.y);

    // Режим приказа из панели: ЛКМ выполняет его, ПКМ отменяет.
    if (ev.button.button == keyCfg_.mouseOrder &&
        (gApp.pendingOrder > 0 || gApp.pendingPath ||
         gApp.pendingWall || gApp.pendingSpell >= 0)) {
        gApp.pendingOrder = 0;
        gApp.pendingPath = false;
        gApp.pendingWall = false;
        gApp.pendingSpell = -1;
        std::printf("приказ: отменено\n");
        return;
    }

    if (gApp.pendingWall) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            gApp.commandClick = true;
            if (!ordersAllowed()) return;
            std::string why;
            if (br::orderBuildWall(sim_, content_, playerSide_, cx, cy, &why)) {
                applyBuiltTiles(sim_, content_);
                std::printf("частокол: построен в (%d,%d)\n", cx, cy);
            } else {
                std::printf("частокол: нельзя в (%d,%d): %s\n", cx, cy,
                            why.empty() ? "ошибка" : why.c_str());
            }
            return;
        }
    }

    if (gApp.pendingPath) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            gApp.commandClick = true;
            if (!ordersAllowed()) return;
            std::string why;
            if (br::orderBuildPath(sim_, content_, playerSide_, cx, cy, &why)) {
                applyBuiltTiles(sim_, content_);
                std::printf("дорога: построена в (%d,%d)\n", cx, cy);
                // Режим остаётся включённым для цепочки клеток.
            } else {
                std::printf("дорога: нельзя в (%d,%d): %s\n", cx, cy,
                            why.empty() ? "ошибка" : why.c_str());
            }
            return;
        }
    }

    if (gApp.pendingOrder > 0) {
        if (ev.button.button == keyCfg_.mouseOrder) {
            gApp.pendingOrder = 0;
            std::printf("приказ: отменено\n");
            return;
        }
        if (ev.button.button == keyCfg_.mouseSelect) {
            const int mode = gApp.pendingOrder;
            gApp.pendingOrder = 0;
            gApp.commandClick = true;
            if (!ordersAllowed() || gApp.selection.empty()) return;
            if (mode == 1) {
                if (gApp.selection.size() == 1)
                    br::orderMove(sim_, gApp.selection.front(), cx, cy);
                else
                    br::orderGroupMove(sim_, gApp.selection, cx, cy);
                return;
            }
            if (mode == 2) {
                // Принудительная атака: можно указать и своего юнита.
                if (hit.unitId >= 0) {
                    for (int id : gApp.selection)
                        if (id != hit.unitId)
                            br::orderAttack(sim_, id, hit.unitId, true);
                    return;
                }
                if (hit.buildingId >= 0 && !hit.isMine) {
                    for (int id : gApp.selection)
                        br::orderAttackBuilding(sim_, id, hit.buildingId);
                    return;
                }
                // Катапульты могут стрелять по пустой клетке/частоколу.
                int catapults = 0;
                for (int id : gApp.selection)
                    if (br::orderAttackArea(sim_, content_, id, cx, cy))
                        ++catapults;
                if (catapults > 0) {
                    std::printf("катапульта: огонь по площади (%d,%d)\n", cx,
                                cy);
                    return;
                }
                if (gApp.selection.size() == 1)
                    br::orderMove(sim_, gApp.selection.front(), cx, cy);
                else
                    br::orderGroupMove(sim_, gApp.selection, cx, cy);
                return;
            }
            if (mode == 3) {
                if (hit.buildingId >= 0 && !hit.isMine &&
                    hit.owner == playerSide_) {
                    for (int id : gApp.selection)
                        br::orderRepair(sim_, content_, id, hit.buildingId);
                    return;
                }
                return;
            }
        }
    }

    // Старый режим ремонта из кнопки/контекста.
    if (gApp.pendingRepair) {
        if (ev.button.button == keyCfg_.mouseOrder) {
            gApp.pendingRepair = false;
            std::printf("ремонт: отменено\n");
            return;
        }
        if (ev.button.button == keyCfg_.mouseSelect) {
            if (hit.buildingId >= 0 && !hit.isMine &&
                hit.owner == playerSide_) {
                int started = 0;
                for (int id : gApp.selection)
                    if (br::orderRepair(sim_, content_, id, hit.buildingId))
                        ++started;
                std::printf(started > 0
                                ? "ремонт: приказ отдан\n"
                                : "ремонт: нельзя чинить это здание\n");
            }
            gApp.pendingRepair = false;
            return;
        }
    }

    // Отладка: ставим юнита или здание в выбранную клетку.
    if (gApp.debugPlace != 0) {
        if (ev.button.button == keyCfg_.mouseOrder) {
            gApp.debugPlace = 0;
            gApp.debugPlaceType = -1;
            std::printf("отладка: установка отменена\n");
            return;
        }
        if (ev.button.button == keyCfg_.mouseSelect) {
            if (cx < 0 || cy < 0 || cx >= map_.width || cy >= map_.height)
                return;
            if (gApp.debugPlace == 1) {
                if (br::debugSpawnUnit(sim_, content_, playerSide_,
                                       gApp.debugPlaceType, cx, cy) >= 0)
                    std::printf("отладка: юнит %d в (%d,%d)\n",
                                gApp.debugPlaceType, cx, cy);
            } else {
                br::debugBuildBuilding(sim_, content_, playerSide_,
                                       gApp.debugPlaceType, cx, cy);
                applyNewBuildings(sim_, content_);
                applyFelledTrees(sim_, content_);
            }
            br::updateFog(fog_, sim_, content_.rules, playerSide_);
            gApp.debugPlace = 0;
            gApp.debugPlaceType = -1;
            return;
        }
    }

    // Режим постройки: ЛКМ ставит здание, ПКМ отменяет.
    if (buildPreview_.type >= 0) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            // Если за время выбора места выделение потеряло всех рабочих — сбрасываем режим.
            if (gApp.selection.empty()) {
                buildPreview_ = BuildPreview{};
                return;
            }
            if (!ordersAllowed()) {
                std::printf("стройка: миссия окончена\n");
                return;
            }
            int built = 0;
            std::string why;
            for (int id : gApp.selection)
                if (br::orderBuild(sim_, content_, id, buildPreview_.type, cx, cy,
                                   &why))
                    ++built;
            if (built > 0) {
                std::printf("стройка: приказ получили %d юнит(ов) на (%d,%d)\n",
                            built, cx, cy);
                buildPreview_ = BuildPreview{};
            } else {
                std::printf("стройка: нельзя на (%d,%d): %s\n", cx, cy,
                            why.empty() ? "нет подходящего рабочего" : why.c_str());
            }
        } else if (ev.button.button == keyCfg_.mouseOrder) {
            buildPreview_ = BuildPreview{};
            std::printf("стройка: отменено\n");
        }
        return;
    }

    const bool insideMap = cx >= 0 && cy >= 0 && cx < int(map_.width) &&
                           cy < int(map_.height);
    const int tileNum = insideMap ? int(br::resolveTile(map_, cx, cy)) : -1;
    if (gDebugCells) {
        std::printf("клик %s: экран (%d,%d) -> клетка (%d,%d), тайл %d\n",
                    ev.button.button == keyCfg_.mouseSelect ? "ЛКМ"
                    : (ev.button.button == keyCfg_.mouseOrder ? "ПКМ" : "др."),
                    int(ev.button.x), int(ev.button.y), cx, cy, tileNum);
    }

    // ПКМ по кнопке найма отменяет последний заказ (или текущий с возвратом).
    if (ev.button.button == keyCfg_.mouseOrder &&
        (gApp.pendingSpell >= 0 || gApp.pendingOrder > 0)) {
        gApp.pendingSpell = -1;
        gApp.pendingOrder = 0;
        std::printf("приказ: отменено\n");
        return;
    }
    if (ev.button.button == keyCfg_.mouseOrder) {
        for (std::size_t ci = 0; ci < gCommandRects.size(); ++ci) {
            const SDL_FRect& r = gCommandRects[ci];
            const bool hit = ev.button.x >= r.x && ev.button.x <= r.x + r.w &&
                             ev.button.y >= r.y && ev.button.y <= r.y + r.h;
            if (!hit) continue;
            if (ci < gCommands.size() && gCommands[ci].kind == CmdKind::Hire &&
                gApp.selectedBuilding >= 0) {
                std::string why;
                if (br::cancelProduceOrder(sim_, content_, gApp.selectedBuilding,
                                           &why))
                    std::printf("найм: последний заказ отменён\n");
                else
                    std::printf("найм: отменить нельзя: %s\n", why.c_str());
            } else if (ci < gCommands.size() &&
                       gCommands[ci].kind == CmdKind::Research &&
                       gApp.selectedBuilding >= 0) {
                // ПКМ по кнопке активного исследования также отменяет его.
                if (br::cancelResearch(sim_, content_, playerSide_,
                                       gCommands[ci].arg))
                    std::printf("исследование: отменено\n");
            }
            // Клик по панели не должен превращаться в приказ по карте.
            return;
        }
    }

    // Режим заклинания: ЛКМ выбирает цель и применяет магию.
    if (gApp.pendingSpell >= 0 && ev.button.button == keyCfg_.mouseSelect) {
        const br::SpellDef* sd = content_.spells.find(gApp.pendingSpell);
        gApp.commandClick = true;
        if (!sd) {
            gApp.pendingSpell = -1;
        } else {
            int targetId = -1;
            const bool selfSpell = sd->target == "self";
            if (sd->target == "unit") {
                targetId = unitUnderCursor(ev.button.x, ev.button.y, cam_, map_,
                                           sim_, -1);
                if (targetId < 0) {
                    std::printf("магия: нужна цель-юнит\n");
                    return;
                }
            }
            int cast = 0;
            std::string why;
            for (int id : gApp.selection) {
                if (br::orderSpell(sim_, content_, id, gApp.pendingSpell,
                                   targetId, selfSpell ? -1 : cx,
                                   selfSpell ? -1 : cy, &why))
                    ++cast;
            }
            if (cast > 0) {
                std::printf("магия: %s применено (%d маг.)\n", sd->name.c_str(),
                            cast);
                gApp.pendingSpell = -1;
                br::updateFog(fog_, sim_, content_.rules, playerSide_);
            } else {
                std::printf("магия: нельзя: %s\n", why.c_str());
            }
            return;
        }
    }

    if (ev.button.button == keyCfg_.mouseSelect) {
        for (std::size_t ci = 0; ci < gCommandRects.size(); ++ci) {
            const SDL_FRect& r = gCommandRects[ci];
            const bool hit = ev.button.x >= r.x && ev.button.x <= r.x + r.w &&
                             ev.button.y >= r.y && ev.button.y <= r.y + r.h;
            if (!hit || ci >= gCommands.size()) continue;
            const CmdButton& cb = gCommands[ci];
            if (!cb.enabled) {
                if (!cb.disabledReason.empty())
                    std::printf("команда: нельзя: %s\n",
                                cb.disabledReason.c_str());
                gApp.commandClick = true;
                return;
            }
            if (!executeCommandButton(cb)) continue;
            gApp.commandClick = true;
            return;   // кнопка обработана
        }

        // Нажали кнопку меню — не проверяем клик по карте и зданиям.
        if (gApp.commandClick) return;

        // Клик по фону правой панели WBAR или нижней полосе HUD не должен
        // проваливаться в карту и снимать выделение со здания/отряда.
        const float panelLeft = panelFrame().x;
        const float bottomTop = float(kHeight - gUi.bottom.height);
        if (ev.button.x >= panelLeft || ev.button.y >= bottomTop) return;

        // На двойном клике не начинаем рамку выделения: выбор всех однотипных
        // юнитов сработает при отпускании (handleMouseUp) или сразу по нажатию.
        if (ev.button.clicks >= 2) {
            gApp.boxActive = false;
            gApp.boxDragging = false;
            return;
        }

        // Рамка начинается в любой точке карты, независимо от проходимости
        // и от того, стоит ли под курсором здание. Здание выбирается уже
        // на отпускании, если протяжки не было.
        boxBegin(ev.button.x, ev.button.y);
    } else if (ev.button.button == keyCfg_.mouseOrder && !gApp.selection.empty() &&
               ordersAllowed()) {
        bool ownSelection = false;
        for (const br::UnitState& u : sim_.units)
            if (u.id == gApp.selection.front() && u.alive &&
                u.owner == playerSide_)
                ownSelection = true;
        if (!ownSelection) return;

        const SDL_Keymod mods = SDL_GetModState();
        const bool ctrlOrder = (mods & SDL_KMOD_CTRL) != 0;
        const bool shiftOrder = (mods & SDL_KMOD_SHIFT) != 0;
        if (ctrlOrder) {
            std::vector<int> places = br::formationCells(
                sim_, cx, cy, playerSide_, int(gApp.selection.size()) * 2,
                &gApp.selection);
            for (std::size_t idx = 0; idx < gApp.selection.size(); ++idx) {
                br::UnitState* u = sim_.findUnit(gApp.selection[idx]);
                if (!u || !u->alive || u->owner != playerSide_) continue;
                if (shiftOrder) {
                    u->stance = br::UnitStance::MoveOnly;
                    u->revertMoveOnlyOnArrive = false;
                }
                const int gx = (idx < places.size())
                                   ? sim_.grid.unpackX(places[idx])
                                   : cx;
                const int gy = (idx < places.size())
                                   ? sim_.grid.unpackY(places[idx])
                                   : cy;
                if (u->action != br::UnitAction::Move &&
                    u->waypoints.empty()) {
                    br::orderMove(sim_, u->id, gx, gy);
                } else {
                    u->waypoints.emplace_back(gx, gy);
                }
            }
            return;
        }
        if (shiftOrder) {
            for (int id : gApp.selection) {
                br::UnitState* u = sim_.findUnit(id);
                if (!u || !u->alive || u->owner != playerSide_) continue;
                u->stance = br::UnitStance::MoveOnly;
                u->revertMoveOnlyOnArrive = false;
                br::orderMove(sim_, id, cx, cy);
            }
            return;
        }
        for (int id : gApp.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_)
                u->stance = br::UnitStance::Normal;
        }

        const bool cellSeen = !fogEnabled_ || br::fogSeen(fog_, cx, cy);

        // Неразведанный туман: только движение, без атаки/добычи.
        if (!cellSeen) {
            if (gApp.selection.size() == 1) {
                br::cancelRaise(sim_, gApp.selection.front());
                br::orderMove(sim_, gApp.selection.front(), cx, cy);
            } else {
                for (int id : gApp.selection) br::cancelRaise(sim_, id);
                br::orderGroupMove(sim_, gApp.selection, cx, cy);
            }
            return;
        }
        if (!hit.valid) return;

        // Здание или рудник.
        if (hit.buildingId >= 0) {
            if (hit.isMine) {
                const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
                int started = 0;
                for (int id : gApp.selection)
                    if (br::orderHarvestAt(sim_, content_, id, hit.targetCx,
                                           hit.targetCy, true, activeFog))
                        ++started;
                if (started > 0) {
                    std::printf("шахта: %d рабочий(их) на (%d,%d)\n", started,
                                hit.targetCx, hit.targetCy);
                    return;
                }
            } else if (hit.owner == playerSide_) {
                const br::BuildingState* own = nullptr;
                for (const br::BuildingState& b : sim_.buildings)
                    if (b.id == hit.buildingId) own = &b;
                const br::BuildingInfo* bi =
                    own ? rules_.building(own->type) : nullptr;
                if (own && bi &&
                    (own->hp < bi->health || own->buildProgress > 0)) {
                    int started = 0;
                    std::string why;
                    for (int id : gApp.selection)
                        if (br::orderRepair(sim_, content_, id, own->id, &why))
                            ++started;
                    if (started > 0) {
                        std::printf(own->buildProgress > 0
                                        ? "стройка: %d рабочий(их) достраивают %s\n"
                                        : "ремонт: %d рабочий(их) чинят %s\n",
                                    started, bi->name.c_str());
                        return;
                    }
                    if (!why.empty()) {
                        std::printf("ремонт: %s\n", why.c_str());
                        return;
                    }
                }
                if (own && bi && own->buildProgress <= 0) {
                    const bool isMain =
                        (bi->key == "main" || bi->key == "main_kungi");
                    const bool isFort =
                        (bi->key == "fort" || bi->key == "fort_kungi");
                    const bool isSawmill =
                        (bi->key == "sawmill" || bi->key == "sawmill_kungi");
                    int delivered = 0;
                    for (int id : gApp.selection) {
                        const br::UnitState* u = sim_.findUnit(id);
                        if (!u || !u->alive) continue;
                        const bool isGold = (u->type == 2 || u->type == 11 ||
                            (u->carryKind == content_.resources.moneyIndex &&
                             u->carryAmount > 0));
                        const bool isWood = (u->type == 1 || u->type == 10 ||
                            (u->carryKind == content_.resources.woodIndex &&
                             u->carryAmount > 0));
                        if ((isGold && (isMain || isFort)) ||
                            (isWood && (isMain || isSawmill))) {
                            if (br::orderDeliverCargo(sim_, content_, id))
                                ++delivered;
                        }
                    }
                    if (delivered > 0) return;
                }
                // Своё здание не атакуем — переходим к обычному движению.
            } else {
                int attackers = 0;
                for (int id : gApp.selection)
                    if (br::orderAttackBuilding(sim_, id, hit.buildingId))
                        ++attackers;
                if (attackers > 0) {
                    std::printf("приказ: %d юнит(ов) атакуют здание %d\n",
                                attackers, hit.buildingId);
                    return;
                }
            }
        }

        // Лес.
        if (br::isForestTile(content_, map_, cx, cy)) {
            const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
            const int started = br::orderGroupHarvestAt(
                sim_, content_, gApp.selection, cx, cy, activeFog);
            if (started > 0) {
                std::printf("лес: %d рабочий(их) распределены у (%d,%d)\n",
                            started, cx, cy);
                return;
            }
        }

        // Вражеский юнит.
        if (hit.unitId >= 0 && hit.owner == enemySide_) {
            int ok = 0;
            for (int id : gApp.selection)
                if (br::orderAttack(sim_, id, hit.unitId)) ++ok;
            if (ok > 0) {
                std::printf("приказ: %d юнит(ов) атакуют %d\n", ok, hit.unitId);
            }
            return;
        }

        // Труп — отправляем магов оживлять.
        if (hit.corpseId >= 0) {
            int ok = 0;
            for (int id : gApp.selection)
                if (br::orderRaise(sim_, id, hit.corpseId)) ++ok;
            if (ok > 0) {
                std::printf("приказ: %d маг(ов) оживляют труп %d\n", ok,
                            hit.corpseId);
            } else {
                std::printf("приказ: некому оживлять\n");
            }
            return;
        }

        if (gApp.selection.size() == 1) {
            const int id = gApp.selection.front();
            br::cancelRaise(sim_, id);
            if (br::orderMove(sim_, id, cx, cy)) {
                int tx = cx;
                int ty = cy;
                for (const br::UnitState& u : sim_.units)
                    if (u.id == id) { tx = u.targetX; ty = u.targetY; }
                if (tx == cx && ty == cy)
                    std::printf("приказ: юнит %d идёт в (%d,%d)\n", id, cx, cy);
                else
                    std::printf("приказ: юнит %d идёт в (%d,%d) — рядом с (%d,%d)\n",
                                id, tx, ty, cx, cy);
            } else {
                std::printf("приказ: пути в (%d,%d) нет\n", cx, cy);
            }
        } else {
            for (int id : gApp.selection) br::cancelRaise(sim_, id);
            const int given = br::orderGroupMove(sim_, gApp.selection, cx, cy);
            std::printf("приказ: %d юнит(ов) идут строем в (%d,%d)\n", given, cx, cy);
        }

    }
}

void GameSession::handleMouseUp(const SDL_Event& ev) {
    if (ev.button.button == gUi.camera.panButton) {
        panning_ = false;
        return;
    }
    if (ev.button.button == keyCfg_.mouseSelect && minimapDrag_) {
        minimapDrag_ = false;
        return;
    }
    if (ev.button.button != keyCfg_.mouseSelect) return;

    // Отпускание ЛКМ над индикатором WBAR не должно снимать выделение.
    {
        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell = wbarLedRect(idx);
            if (ev.button.x >= cell.x && ev.button.x <= cell.x + cell.w &&
                ev.button.y >= cell.y && ev.button.y <= cell.y + cell.h)
                return;
        }
    }

    if (gApp.buildingClick || gApp.commandClick) {
        gApp.buildingClick = false;
        gApp.commandClick = false;
        gApp.boxActive = false;
        gApp.boxDragging = false;
        lastClickUnitId_ = -1;
        return;
    }

    if (gApp.boxActive && gApp.boxDragging) {
        const int count = selectInBox(sim_, cam_, map_, playerSide_, gApp.selection);
        std::printf("рамка: выделено %d\n", count);
        lastClickUnitId_ = -1;
    } else {
        const bool shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        const HoverTarget hit = findHoverTargetAt(ev.button.x, ev.button.y);

        if (hit.unitId >= 0) {
            if (hit.owner == playerSide_) {
                const std::uint64_t nowMs = SDL_GetTicks();
                // SDL3 ставит clicks == 2 для второго клика в пределах системного интервала.
                // Дополнительно сверяем lastClickUnitId_ и таймаут (500 мс).
                const bool isDoubleClick =
                    !shift && (ev.button.clicks >= 2) &&
                    (lastClickUnitId_ == hit.unitId) &&
                    (nowMs - lastClickUnitTimeMs_ <= 500);

                gApp.selectedBuilding = -1;
                gApp.pendingOrder = 0;
                gApp.pendingPath = false;
                gApp.pendingWall = false;
                gApp.cmdPage = 0;

                if (isDoubleClick) {
                    // Границы видимой области экрана (без правой и нижней панелей HUD).
                    const float viewRight = panelFrame().x;
                    const float viewBottom =
                        float(kHeight - gUi.bottom.height);

                    const int picked = selectSameTypeOnScreen(
                        sim_, content_, cam_, map_, playerSide_, hit.unitId,
                        viewRight, viewBottom, gApp.selection);
                    std::printf("двойной клик: выделено %d юнит(ов)\n", picked);
                    // Сбрасываем счётчик, чтобы тройной клик не срабатывал повторно.
                    lastClickUnitId_ = -1;
                    lastClickUnitTimeMs_ = 0;
                } else {
                    lastClickUnitId_ = hit.unitId;
                    lastClickUnitTimeMs_ = nowMs;
                    // Обычный одиночный клик (или Shift+клик).
                    bool hadEnemy = false;
                    for (int id : gApp.selection)
                        for (const br::UnitState& u : sim_.units)
                            if (u.id == id && u.owner != playerSide_)
                                hadEnemy = true;

                    if (shift && !hadEnemy) {
                        auto it = std::find(gApp.selection.begin(),
                                            gApp.selection.end(), hit.unitId);
                        if (it != gApp.selection.end())
                            gApp.selection.erase(it);
                        else if (gApp.selection.size() < 12)
                            gApp.selection.push_back(hit.unitId);
                    } else {
                        gApp.selection.clear();
                        gApp.selection.push_back(hit.unitId);
                    }
                    std::printf("выделен юнит %d (всего %zu)\n", hit.unitId,
                                gApp.selection.size());
                }
            } else {
                // Клик по чужому юниту сбрасывает историю двойного клика.
                lastClickUnitId_ = -1;
                // Выделение чужого или нейтрального юнита для просмотра.
                gApp.selectedBuilding = -1;
                gApp.selection.clear();
                gApp.pendingOrder = 0;
                gApp.pendingPath = false;
                gApp.pendingWall = false;
                gApp.cmdPage = 0;
                gApp.selection.push_back(hit.unitId);
                std::printf("просмотр чужого юнита %d\n", hit.unitId);
            }
        } else if (hit.buildingId >= 0) {
            lastClickUnitId_ = -1;
            gApp.selectedBuilding = hit.buildingId;
            gApp.selection.clear();
            gApp.pendingOrder = 0;
            gApp.pendingPath = false;
            gApp.pendingWall = false;
            gApp.cmdPage = 0;
            buildPreview_ = BuildPreview{};
            std::printf("выбрано здание %d\n", hit.buildingId);
        } else {
            lastClickUnitId_ = -1;
            if (!shift) {
                gApp.selectedBuilding = -1;
                gApp.selection.clear();
                gApp.pendingOrder = 0;
                gApp.pendingPath = false;
                gApp.pendingWall = false;
                gApp.cmdPage = 0;
                std::printf("выделение снято\n");
            }
        }
    }
    gApp.boxActive = false;
    gApp.boxDragging = false;
}

void GameSession::handleKeyDown(const SDL_Event& ev, bool& running) {
    // Группы и модификатор — из keys.json (см. game/keys.h).
    int groupIndex = -1;
    for (int i = 0; i < 10 && groupIndex < 0; ++i)
        if (keyCfg_.groupSlots[i].matches(ev.key.scancode)) groupIndex = i;
    const int displayNum = groupIndex == 9 ? 0 : groupIndex + 1;
    const bool ctrl = (ev.key.mod & keyCfg_.groupModifier) != 0;

    int commandSlot = -1;
    for (int i = 0; i < 6 && commandSlot < 0; ++i)
        if (keyCfg_.commandSlots[i].matches(ev.key.scancode))
            commandSlot = i;
    if (commandSlot >= 0) {
        if (commandSlot < int(gCommands.size())) {
            const CmdButton& cb = gCommands[std::size_t(commandSlot)];
            if (cb.kind != CmdKind::None) {
                if (ctrl && cb.kind == CmdKind::Hire &&
                    gApp.selectedBuilding >= 0) {
                    std::string why;
                    if (br::cancelProduceOrder(sim_, content_,
                                               gApp.selectedBuilding, &why))
                        std::printf("найм: последний заказ отменён\n");
                } else if (!cb.enabled) {
                    if (!cb.disabledReason.empty())
                        std::printf("команда: нельзя: %s\n",
                                    cb.disabledReason.c_str());
                } else {
                    executeCommandButton(cb);
                }
            }
        }
        return;
    }

    if (groupIndex >= 0) {
        if (ctrl) {
            const int n = assignGroup(groupIndex, sim_, gApp.selection);
            lastGroupKeyIndex_ = -1;
            std::printf("группа %d: записано %d\n", displayNum, n);
        } else {
            const std::uint64_t nowMs = SDL_GetTicks();
            const bool isDoubleTap = (lastGroupKeyIndex_ == groupIndex) &&
                                     (nowMs - lastGroupKeyTimeMs_ <= 350);
            lastGroupKeyTimeMs_ = nowMs;
            lastGroupKeyIndex_ = groupIndex;

            gApp.selection = selectGroup(groupIndex, sim_);
            gApp.selectedBuilding = -1;
            gApp.cmdPage = 0;
            std::printf("группа %d: выбрано %zu\n", displayNum,
                        gApp.selection.size());

            const bool overlayOpen = briefingVisible_ || helpVisible_ ||
                                     pauseMenu_.visible() ||
                                     endMenu_.visible();

            // Повторное нажатие цифры группы центрирует камеру на центре отряда,
            // только если поверх карты не открыты пауза, брифинг или справка.
            if (isDoubleTap && !overlayOpen && !gApp.selection.empty()) {
                long long sumX = 0;
                long long sumY = 0;
                int aliveCount = 0;
                for (int id : gApp.selection) {
                    for (const br::UnitState& u : sim_.units) {
                        if (u.id == id && u.alive && !u.inside) {
                            sumX += u.x;
                            sumY += u.y;
                            ++aliveCount;
                            break;
                        }
                    }
                }
                if (aliveCount > 0) {
                    const float avgWx =
                        float(sumX / aliveCount) / float(br::kSubPixel);
                    const float avgWy =
                        float(sumY / aliveCount) / float(br::kSubPixel);

                    // Центрируем относительно видимой игровой области (без правой и нижней панелей).
                    const float viewW = panelFrame().x;
                    const float viewH = float(kHeight - gUi.bottom.height);

                    cam_.x = avgWx * float(cam_.zoom) - viewW * 0.5f;
                    cam_.y = avgWy * float(cam_.zoom) - viewH * 0.5f;
                    clampCamera(cam_, map_);
                    std::printf("группа %d: камера на отряде\n", displayNum);
                }
                lastGroupKeyIndex_ = -1;
            }
        }
        return;
    }

    const SDL_Scancode sc = ev.key.scancode;
    if (keyCfg_.quit.matches(sc)) {
        if (gApp.pendingOrder > 0 || gApp.pendingPath ||
            gApp.pendingWall || gApp.pendingSpell >= 0) {
            gApp.pendingOrder = 0;
            gApp.pendingPath = false;
            gApp.pendingWall = false;
            gApp.pendingSpell = -1;
            std::printf("приказ: отменено\n");
        } else if (gApp.debugPlace != 0) {
            gApp.debugPlace = 0;
            gApp.debugPlaceType = -1;
            std::printf("отладка: установка отменена\n");
        } else if (buildPreview_.type >= 0) {
            buildPreview_ = BuildPreview{};
            std::printf("стройка: отменено\n");
        } else {
            // Esc — пауза, а не выход из игры.
            bool anySave = false;
            for (const auto& s : br::data::listSaveSlots())
                if (s.exists) anySave = true;
            pauseMenu_.open(anySave);
        }
    } else if (keyCfg_.nextTrack.matches(sc)) {
        if (!trackFiles_.empty() && music_.init()) {
            const int n = int(trackFiles_.size());
            const int cur = (trackIndex_ >= 0) ? (trackIndex_ % n) : 0;
            if (settings_.musicShuffle && n > 1) {
                int r = int(SDL_GetPerformanceCounter() % std::uint64_t(n - 1));
                trackIndex_ = (r >= cur) ? (r + 1) : r;
            } else {
                trackIndex_ = (cur + 1) % n;
            }
            const bool loopSingle =
                !settings_.musicAutoNext && settings_.musicLoop;
            music_.playWav(trackFiles_[std::size_t(trackIndex_)], loopSingle);
            const std::string title =
                (trackIndex_ >= 0 &&
                 std::size_t(trackIndex_) < trackCatalog_.size())
                    ? trackCatalog_[std::size_t(trackIndex_)].title
                    : music_.currentTrack();
            showStatusBanner(
                "Музыка: " + std::to_string(trackIndex_ + 1) + ". " + title,
                SDL_Color{255, 235, 130, 255}, 2500);
            std::printf("музыка: %s\n", title.c_str());
        }
    } else if (keyCfg_.musicStop.matches(sc)) {
        music_.stop();
        showStatusBanner("Музыка: стоп", SDL_Color{255, 235, 130, 255},
                         1800);
        std::printf("музыка: стоп\n");
    } else if (keyCfg_.stop.matches(sc)) {
        if (!ordersAllowed()) return;
        int stopped = 0;
        for (int id : gApp.selection) {
            br::orderStop(sim_, id);
            ++stopped;
        }
        std::printf("стоп: %d юнит(ов)\n", stopped);
    } else if (keyCfg_.harvestWood.matches(sc)) {
        if (!ordersAllowed()) return;
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int ok =
            br::orderGroupHarvest(sim_, content_, gApp.selection, false, activeFog);
        std::printf("лес: приказ получили %d из %zu\n", ok,
                    gApp.selection.size());
    } else if (keyCfg_.harvestMine.matches(sc)) {
        if (!ordersAllowed()) return;
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int ok =
            br::orderGroupHarvest(sim_, content_, gApp.selection, true, activeFog);
        std::printf("шахта: приказ получили %d из %zu\n", ok,
                    gApp.selection.size());
    } else if (keyCfg_.build.matches(sc)) {
        // Базовое жилище зависит от стороны: у людей hut, у кунгов shack.
        const char* hutKey = (playerSide_ == 0) ? "hut" : "shack";
        const int hutId = findBuildingId(content_.rules, hutKey);
        // Проверяем, что выбран живой рабочий и изба разрешена в миссии.
        bool hasWorkerSelected = false;
        for (int id : gApp.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (!u || !u->alive || u->owner != playerSide_) continue;
            const br::UnitSprite* sp = content_.catalog.byId(u->type);
            if (sp && sp->role == "worker") {
                hasWorkerSelected = true;
                break;
            }
        }
        if (!hasWorkerSelected) {
            std::printf("стройка: выберите рабочего\n");
            return;
        }
        if (content_.limits.valid && (playerSide_ == 0 || playerSide_ == 1) &&
            content_.limits.sides[playerSide_].maxB1 < 1) {
            std::printf("стройка: избы недоступны в этой миссии\n");
            return;
        }
        if (buildPreview_.type >= 0) {
            buildPreview_ = BuildPreview{};
            std::printf("стройка: отменено\n");
        } else if (hutId < 0) {
            std::printf("стройка: жилище не найдено в buildings.json\n");
        } else {
            buildPreview_.type = hutId;
            const br::BuildingInfo* bi = content_.rules.building(hutId);
            buildPreview_.size = bi ? bi->size : 2;
            std::printf("стройка: выберите место (ЛКМ — строить, "
                        "ПКМ или Esc — отмена)\n");
        }
    } else if (keyCfg_.research.matches(sc)) {
        if (!ordersAllowed()) return;
        std::string why;
        int started = -1;
        for (int b = 0; b < 7 && started < 0; ++b) {
            if (br::requestResearch(sim_, content_, playerSide_, b, &why)) started = b;
        }
        if (started >= 0)
            std::printf("исследование: ветка %d запущена\n", started);
        else
            std::printf("исследование: нельзя: %s\n",
                        why.empty() ? "нет доступных ветвей" : why.c_str());
    } else if (keyCfg_.saveGame.matches(sc)) {
        quickSave();
    } else if (keyCfg_.loadGame.matches(sc)) {
        quickLoad();
    } else if (keyCfg_.help.matches(sc)) {
        helpVisible_ = !helpVisible_;
    } else if (keyCfg_.briefing.matches(sc)) {
        briefingVisible_ = !briefingVisible_;
    } else if (keyCfg_.debugMenu.matches(sc)) {
        // Отладочный экран: ресурсы, технологии, юниты, здания.
        br::setCursor(br::CursorKind::Default);
        br::DebugRequest req;
        if (br::runDebugMenu(ren_, hudFont_, sim_, content_, map_, cam_,
                             playerSide_, fogEnabled_, req))
            br::updateFog(fog_, sim_, content_.rules, playerSide_);
        accumulator_ = 0.0;
        lastCounter_ = SDL_GetPerformanceCounter();
        // Просьба поставить юнита или здание — переходим в режим установки.
        if (req.finaleCamp == 1 || req.finaleCamp == 2) {
            br::runFinale(ren_, hudFont_, music_,
                          settings_.musicVolume > 0, req.finaleCamp == 2);
        } else if (req.spawnType >= 0) {
            gApp.debugPlace = 1;
            gApp.debugPlaceType = req.spawnType;
            std::printf("отладка: ЛКМ — место юнита, ПКМ — отмена\n");
        } else if (req.buildType >= 0) {
            gApp.debugPlace = 2;
            gApp.debugPlaceType = req.buildType;
            std::printf("отладка: ЛКМ — место здания, ПКМ — отмена\n");
        }
    } else if (keyCfg_.researchScreen.matches(sc)) {
        // Экран исследований: Таб.
        br::setCursor(br::CursorKind::Default);
        br::runResearch(ren_, hudFont_, sim_, content_, playerSide_);
        accumulator_ = 0.0;
        lastCounter_ = SDL_GetPerformanceCounter();
    } else if (keyCfg_.zoomIn.matches(sc)) {
        const float viewW = std::max(64.0f, panelFrame().x);
        const float viewH =
            std::max(64.0f, float(kHeight - gUi.bottom.height));
        zoomCameraAt(cam_, map_, viewW * 0.5f, viewH * 0.5f,
                     SDL_clamp(cam_.zoom + 1, gUi.camera.zoomMin,
                               gUi.camera.zoomMax));
    } else if (keyCfg_.zoomOut.matches(sc)) {
        const float viewW = std::max(64.0f, panelFrame().x);
        const float viewH =
            std::max(64.0f, float(kHeight - gUi.bottom.height));
        zoomCameraAt(cam_, map_, viewW * 0.5f, viewH * 0.5f,
                     SDL_clamp(cam_.zoom - 1, gUi.camera.zoomMin,
                               gUi.camera.zoomMax));
    }
}

void GameSession::quickSave() {
    std::string usedPath;
    const std::string err =
        br::data::quickSaveRotate(sim_, content_, &fog_, gApp.groups,
                                  &usedPath);
    if (err.empty()) {
        showStatusBanner("Быстрое сохранение (" + usedPath + ")",
                         SDL_Color{140, 245, 140, 255}, 2500);
        std::printf("сохранено: %s\n", usedPath.c_str());
    } else {
        showStatusBanner("Ошибка сохранения: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
        std::printf("сейв: %s\n", err.c_str());
    }
}

void GameSession::quickLoad() {
    const std::string oldTileset = content_.tilesetId;
    std::string usedPath;
    const std::string err =
        br::data::quickLoadLatest(sim_, content_, &fog_, gApp.groups,
                                  &usedPath);
    if (err.empty()) {
        // Смена биома требует пересборки атласа тайлов.
        if (content_.tilesetId != oldTileset) {
            const bool colorPng =
                opts_.colorTiles && !content_.tilesetColorPath.empty();
            if (!(colorPng &&
                  atlas_.buildColor(ren_, content_.tilesetColorPath,
                                    content_.tileRects))) {
                atlas_.build(ren_, content_.tiles, content_.terrain,
                             opts_.colorTiles);
            }
        }
        applyNewBuildings(sim_, content_);
        applyDestroyedBuildings(sim_, content_);
        sim_.rebuildOccupancy();
        gApp.selection.clear();
        gApp.selectedBuilding = -1;
        gApp.cmdPage = 0;
        buildPreview_ = BuildPreview{};
        centerCameraOnPlayer(cam_, map_, sim_, playerSide_);
        if (settings_.musicMode == 0 && !trackFiles_.empty() &&
            music_.init()) {
            const int idx =
                resolveAutoTrackIndex(content_.levelFile.music);
            trackIndex_ = idx;
            const bool loopSingle =
                !settings_.musicAutoNext && settings_.musicLoop;
            music_.playWav(trackFiles_[std::size_t(idx)], loopSingle);
        }
        showStatusBanner("Загружено (" + usedPath + ")",
                         SDL_Color{140, 245, 140, 255}, 2500);
        std::printf("загружено: %s (тик %d)\n", usedPath.c_str(), sim_.tick);
    } else {
        showStatusBanner("Ошибка загрузки: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
        std::printf("загрузка: %s\n", err.c_str());
    }
}

void GameSession::saveToSlotMenu() {
    const std::vector<br::data::SaveSlotInfo> allSlots =
        br::data::listSaveSlots();
    std::vector<br::MenuItem> items;
    std::vector<std::string> paths;
    for (const auto& s : allSlots) {
        if (s.isQuick) continue;
        items.push_back({s.title, true});
        paths.push_back(s.path);
    }
    items.push_back({"Назад", true});

    const int choice =
        br::runMenu(ren_, hudFont_, "СОХРАНИТЬ ИГРУ",
                    "Выберите слот (1..8)", items, true, nullptr);
    if (choice < 0 || std::size_t(choice) >= paths.size()) return;

    const std::string& target = paths[std::size_t(choice)];
    const std::string err =
        br::data::saveGame(sim_, content_, target, &fog_, gApp.groups);
    if (err.empty()) {
        showStatusBanner("Сохранено в " + target,
                         SDL_Color{140, 245, 140, 255}, 2500);
        std::printf("сохранено: %s\n", target.c_str());
    } else {
        showStatusBanner("Ошибка сохранения: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
    }
}

void GameSession::loadFromSlotMenu() {
    const std::vector<br::data::SaveSlotInfo> allSlots =
        br::data::listSaveSlots();
    std::vector<br::MenuItem> items;
    std::vector<std::string> paths;
    for (const auto& s : allSlots) {
        if (!s.exists) continue;
        items.push_back({s.title, true});
        paths.push_back(s.path);
    }
    items.push_back({"Назад", true});

    const int choice = br::runMenu(ren_, hudFont_, "ЗАГРУЗИТЬ ИГРУ", "",
                                   items, true, nullptr);
    if (choice < 0 || std::size_t(choice) >= paths.size()) return;

    const std::string& target = paths[std::size_t(choice)];
    const std::string oldTileset = content_.tilesetId;
    const std::string err =
        br::data::loadGame(sim_, content_, target, &fog_, gApp.groups);
    if (err.empty()) {
        if (content_.tilesetId != oldTileset) {
            const bool colorPng =
                opts_.colorTiles && !content_.tilesetColorPath.empty();
            if (!(colorPng &&
                  atlas_.buildColor(ren_, content_.tilesetColorPath,
                                    content_.tileRects))) {
                atlas_.build(ren_, content_.tiles, content_.terrain,
                             opts_.colorTiles);
            }
        }
        applyNewBuildings(sim_, content_);
        applyDestroyedBuildings(sim_, content_);
        sim_.rebuildOccupancy();
        gApp.selection.clear();
        gApp.selectedBuilding = -1;
        gApp.cmdPage = 0;
        buildPreview_ = BuildPreview{};
        centerCameraOnPlayer(cam_, map_, sim_, playerSide_);
        showStatusBanner("Загружено (" + target + ")",
                         SDL_Color{140, 245, 140, 255}, 2500);
        std::printf("загружено: %s (тик %d)\n", target.c_str(), sim_.tick);
    } else {
        showStatusBanner("Ошибка загрузки: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
    }
}
