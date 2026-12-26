// game/session_keyboard — обработка событий и клавиатуры игровой сессии.
#include "game/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/units.h"
#include "data/savegame.h"
#include "game/selection.h"
#include "ui/cursors.h"
#include "ui/debug_menu.h"
#include "ui/hud_minimap.h"
#include "ui/intro.h"
#include "ui/missions.h"

// Меняет зум и, если он реально изменился, показывает его величину
// уведомлением справа — тем же, что и при сохранении.
void GameSession::applyZoomAt(int zoom, float screenX, float screenY) {
    const int before = cam_.zoom;
    zoomCameraAt(cam_, map_, screenX, screenY,
                 SDL_clamp(zoom, gUi.camera.zoomMin, gUi.camera.zoomMax));
    if (cam_.zoom == before) return;
    // Держим настройку «Зум карты» в согласии с текущим масштабом: она же
    // задаёт зум в следующей миссии.
    settings_.mapZoom = cam_.zoom;
    showStatusBanner("Зум: " + std::to_string(cam_.zoom) + "x",
                     SDL_Color{140, 245, 140, 255}, 1500, true);
}

// Зум колесом/клавишами/настройками — относительно центра игровой области.
void GameSession::applyZoom(int zoom) {
    const float viewW = std::max(64.0f, panelFrame(kWidth, kHeight).x);
    const float viewH = std::max(64.0f, float(kHeight - gUi.bottom.height));
    applyZoomAt(zoom, viewW * 0.5f, viewH * 0.5f);
}

void GameSession::handleEvent(const SDL_Event& rawEv, bool& running) {
    if (rawEv.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_, settings_,
                                 false);
        syncGameCameraViewport(cam_, kWidth, kHeight);
        clampCamera(cam_, map_);
        return;
    }
    if (rawEv.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        panning_ = false;
        minimapDrag_ = false;
        app_.boxActive = false;
        app_.boxDragging = false;
        suppressMouseUntilRelease_ = false;
        debugMenuGesture_.reset();
        return;
    }
    if (rawEv.type == SDL_EVENT_KEY_DOWN &&
        (rawEv.key.scancode == SDL_SCANCODE_RETURN ||
         rawEv.key.scancode == SDL_SCANCODE_KP_ENTER) &&
        (rawEv.key.mod & SDL_KMOD_ALT) != 0) {
        settings_.fullscreen = !settings_.fullscreen;
        br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_, settings_,
                                 true);
        syncGameCameraViewport(cam_, kWidth, kHeight);
        clampCamera(cam_, map_);
        br::saveSettings("settings.json", settings_);
        return;
    }

    SDL_Event ev = rawEv;
    SDL_ConvertEventToRenderCoordinates(ren_, &ev);
    // Пока открыт любой оверлей, жест мышью не может продолжать жить:
    // иначе после возврата в игру камера/рамка остаются «зажатыми».
    if (briefingVisible_ || helpVisible_ || endMenu_.visible() ||
        pauseMenu_.visible()) {
        panning_ = false;
        minimapDrag_ = false;
        app_.boxActive = false;
        app_.boxDragging = false;
    }
    // Пока открыт брифинг: колесо и стрелки прокручивают задание,
    // остальные клавиши и клик закрывают окно.
    if (briefingVisible_) {
        if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
            briefingScrollY_ = SDL_clamp(
                briefingScrollY_ - ev.wheel.y * 24.0f, 0.0f,
                briefingMaxScroll_);
        } else if (ev.type == SDL_EVENT_KEY_DOWN) {
            const SDL_Scancode sc = ev.key.scancode;
            if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                briefingScrollY_ = SDL_clamp(
                    briefingScrollY_ - 24.0f, 0.0f, briefingMaxScroll_);
            } else if (sc == SDL_SCANCODE_DOWN ||
                       sc == SDL_SCANCODE_S) {
                briefingScrollY_ = SDL_clamp(
                    briefingScrollY_ + 24.0f, 0.0f, briefingMaxScroll_);
            } else if (sc == SDL_SCANCODE_PAGEUP) {
                briefingScrollY_ = SDL_clamp(
                    briefingScrollY_ - 96.0f, 0.0f, briefingMaxScroll_);
            } else if (sc == SDL_SCANCODE_PAGEDOWN) {
                briefingScrollY_ = SDL_clamp(
                    briefingScrollY_ + 96.0f, 0.0f, briefingMaxScroll_);
            } else {
                briefingVisible_ = false;
                accumulator_ = 0.0;
                lastCounter_ = SDL_GetPerformanceCounter();
                lastGroupKeyIndex_ = -1;
                lastClickUnitId_ = -1;
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            briefingVisible_ = false;
            accumulator_ = 0.0;
            lastCounter_ = SDL_GetPerformanceCounter();
            lastGroupKeyIndex_ = -1;
            lastClickUnitId_ = -1;
        }
        if (!briefingVisible_ && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            SDL_GetMouseState(nullptr, nullptr) != 0)
            suppressMouseUntilRelease_ = true;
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
        if (!helpVisible_ && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            SDL_GetMouseState(nullptr, nullptr) != 0)
            suppressMouseUntilRelease_ = true;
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
        if (!endMenu_.visible() && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            SDL_GetMouseState(nullptr, nullptr) != 0)
            suppressMouseUntilRelease_ = true;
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
            case br::PauseResult::Restart:
                pauseMenu_.close();
                running = false;
                restartRequested_ = true;
                nextMissionRequested_ = false;
                exitToMenu_ = false;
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
                briefingScrollY_ = 0.0f;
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
                    br::setCursor(br::CursorKind::Default);
                    br::runSettings(ren_, hudFont_, settings_, &music_, &sound_,
                                    trackCatalog_,
                                    content_.levelFile.music);
                    br::applyDisplaySettings(SDL_GetRenderWindow(ren_), ren_,
                                             settings_, true);
                    syncGameCameraViewport(cam_, kWidth, kHeight);
                    clampCamera(cam_, map_);
                    // Пункт «Зум карты» в настройках меняет масштаб сразу,
                    // а не только в следующей миссии.
                    applyZoom(settings_.mapZoom);
                    accumulator_ = 0.0;
                    lastCounter_ = SDL_GetPerformanceCounter();
                    br::applyCustomCommandKeys(keyCfg_,
                                               settings_.commandKeys);
                    br::applyCustomControlKeys(
                        keyCfg_, settings_.cameraKeys,
                        settings_.mouseSelect, settings_.mouseOrder);
                    br::applySettings(settings_, &music_, &sound_);
                    refreshFog_();
                    invalidateMinimapCache();
                    br::saveSettings("settings.json", settings_);
                    sim_.aiDifficult =
                        (settings_.difficult ||
                         content_.levelFile.difficult > 0)
                            ? 1
                            : 0;
                    if (settings_.musicMode == 2) {
                        music_.stop();
                    }
                    // Сам переход режима и запуск трека делает экран
                    // настроек (ui/settings.cpp): здесь только синхронизируем
                    // индекс, чтобы «следующий трек» и HUD совпадали.
                    if (!trackFiles_.empty()) {
                        const int n = int(trackFiles_.size());
                        trackIndex_ =
                            ((settings_.musicTrack % n) + n) % n;
                    }
                }
                break;
            case br::PauseResult::PeasantSettings:
                {
                    br::setCursor(br::CursorKind::Default);
                    if (br::runPeasantSettings(ren_, hudFont_, settings_))
                        br::saveSettings("settings.json", settings_);
                    accumulator_ = 0.0;
                    lastCounter_ = SDL_GetPerformanceCounter();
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
        if (!pauseMenu_.visible() && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            SDL_GetMouseState(nullptr, nullptr) != 0)
            suppressMouseUntilRelease_ = true;
        return;
    }
    if (suppressMouseUntilRelease_) {
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP)
            suppressMouseUntilRelease_ = false;
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
            ev.type == SDL_EVENT_MOUSE_BUTTON_UP ||
            ev.type == SDL_EVENT_MOUSE_MOTION)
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
            const float viewW = std::max(64.0f, panelFrame(kWidth, kHeight).x);
            const float viewH =
                std::max(64.0f, float(kHeight - gUi.bottom.height));
            cam_.x = (float(cx) + 0.5f) * float(br::kTileSide) *
                         float(cam_.zoom) - viewW * 0.5f;
            cam_.y = (float(cy) + 0.5f) * float(br::kTileSide) *
                         float(cam_.zoom) - viewH * 0.5f;
            clampCamera(cam_, map_);
        } else {
            boxMove(app_, ev.motion.x, ev.motion.y);
        }
    }
    else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
        if (std::abs(ev.wheel.y) < 0.01f) return;
        const float mx = ev.wheel.mouse_x;
        const float my = ev.wheel.mouse_y;
        // Колесо над нижней панелью листает иконки отряда, если они не
        // помещаются. Зум карты при этом не меняется.
        if (my >= float(kHeight - gUi.bottom.height)) {
            const SDL_FRect qs = hud_.queueStripRect;
            if (qs.w > 0.0f && mx >= qs.x && mx <= qs.x + qs.w &&
                my >= qs.y && my <= qs.y + qs.h) {
                const int dir = ev.wheel.y > 0.0f ? -1 : 1;
                hud_.queueScroll = std::max(
                    0, hud_.queueScroll + dir * std::max(1, hud_.queuePage));
                return;
            }
            const SquadView squad =
                squadView(sim_, app_.selection, kWidth, app_.squadScroll);
            if (squad.liveCount > squad.capacity && squad.capacity > 0) {
                const int dir = ev.wheel.y > 0.0f ? -1 : 1;
                app_.squadScroll = std::clamp(
                    squad.scroll + dir * squad.capacity, 0,
                    squad.liveCount - squad.capacity);
            }
            return;
        }
        // Колесо над интерфейсом не должно менять зум карты.
        const SDL_FRect resBox = resourcesBarRect(hud_);
        const bool inResBox =
            (resBox.w > 0.0f && mx >= resBox.x && mx <= resBox.x + resBox.w &&
             my >= resBox.y && my <= resBox.y + resBox.h);
        if (mx >= panelFrame(kWidth, kHeight).x ||
            my >= float(kHeight - gUi.bottom.height) || inResBox ||
            minimapContains(gUi.minimap, kWidth, kHeight, mx, my)) {
            return;
        }
        const int next = cam_.zoom + (ev.wheel.y > 0.0f ? 1 : -1);
        applyZoomAt(next, ev.wheel.mouse_x, ev.wheel.mouse_y);
    }
    else if (ev.type == SDL_EVENT_KEY_DOWN) handleKeyDown(ev, running);
}


void GameSession::openDebugMenu(bool& running) {
    // Отладочный экран: ресурсы, технологии, юниты, здания.
    br::setCursor(br::CursorKind::Default);
    br::DebugRequest req;
    if (br::runDebugMenu(ren_, hudFont_, sim_, content_, app_.selection,
                         playerSide_, fogEnabled_, req))
        refreshFog_();
    accumulator_ = 0.0;
    lastCounter_ = SDL_GetPerformanceCounter();
    // Просьба поставить юнита или здание — переходим в режим установки.
    if (req.winMission) {
        sim_.outcome = br::MissionOutcome::Win;
    } else if (req.selectMission) {
        const std::vector<br::MissionEntry> list =
            br::listCampaignMissions(&content_.manifest);
        const int midx = br::runMissionSelect(ren_, hudFont_, list, -1);
        if (midx >= 0) {
            opts_.restartMapPath = list[std::size_t(midx)].mapPath;
            running = false;
            restartRequested_ = true;
            nextMissionRequested_ = false;
            exitToMenu_ = false;
        }
    } else if (req.finaleCamp == 1 || req.finaleCamp == 2) {
        br::runFinale(ren_, hudFont_, music_,
                      settings_.musicVolume > 0, req.finaleCamp == 2,
                      &content_.manifest);
    } else if (req.spawnType >= 0) {
        app_.debugPlace = 1;
        app_.debugPlaceType = req.spawnType;
        std::printf("отладка: ЛКМ — место юнита, ПКМ — отмена\n");
    } else if (req.buildType >= 0) {
        app_.debugPlace = 2;
        app_.debugPlaceType = req.buildType;
        std::printf("отладка: ЛКМ — место здания, ПКМ — отмена\n");
    }
}

void GameSession::handleKeyDown(const SDL_Event& ev, bool& running) {
    // Меню отладки: ровно пять одиночных нажатий клавиши debug_menu подряд
    // с паузой не более 2 секунд. Автоповтор удерживаемой клавиши не
    // считается, а нажатие любой другой клавиши сбрасывает счётчик.
    if (keyCfg_.debugMenu.matches(ev.key.scancode)) {
        if (ev.key.repeat) return;
        if (debugMenuGesture_.press(SDL_GetTicks()))
            openDebugMenu(running);
        return;
    }
    debugMenuGesture_.reset();

    // Скорость игры: PageDown/PageUp или переназначенные клавиши.
    if (keyCfg_.speedDown.matches(ev.key.scancode) ||
        keyCfg_.speedUp.matches(ev.key.scancode)) {
        static const int kSpeeds[5] = {25, 50, 100, 200, 300};
        int idx = 2;
        for (int i = 0; i < 5; ++i)
            if (settings_.gameSpeed <= kSpeeds[i]) {
                idx = i;
                break;
            }
        if (keyCfg_.speedDown.matches(ev.key.scancode))
            idx = std::max(0, idx - 1);
        else
            idx = std::min(4, idx + 1);
        settings_.gameSpeed = kSpeeds[idx];
        showStatusBanner("Скорость игры: " +
                             std::to_string(settings_.gameSpeed) + "%",
                         SDL_Color{255, 235, 130, 255});
        return;
    }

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
        if (commandSlot < int(hud_.commands.size())) {
            const CmdButton& cb = hud_.commands[std::size_t(commandSlot)];
            if (cb.kind != CmdKind::None) {
                const std::uint64_t nowMs = SDL_GetTicks();
                const bool autoSupportSpell =
                    cb.kind == CmdKind::Spell &&
                    (cb.arg == 16 || cb.arg == 19);
                if (autoSupportSpell) {
                    const bool isDoubleTap =
                        lastCommandKeyIndex_ == commandSlot &&
                        nowMs - lastCommandKeyTimeMs_ <= 350;
                    lastCommandKeyIndex_ = commandSlot;
                    lastCommandKeyTimeMs_ = nowMs;
                    if (isDoubleTap) {
                        bool toggled = false;
                        for (int id : app_.selection)
                            if (br::toggleAutoSupport(sim_, id, cb.arg))
                                toggled = true;
                        if (toggled) {
                            app_.pendingSpell = -1;
                            lastCommandKeyIndex_ = -1;
                            lastCommandKeyTimeMs_ = 0;
                            std::printf("режим автоподдержки переключён\n");
                            return;
                        }
                    }
                } else {
                    lastCommandKeyIndex_ = -1;
                }
                if (ctrl && cb.kind == CmdKind::Hire &&
                    app_.selectedBuilding >= 0) {
                    std::string why;
                    if (br::cancelProduceOrder(sim_, content_,
                                               app_.selectedBuilding, &why))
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
            const int n = assignGroup(app_, groupIndex, sim_, app_.selection);
            lastGroupKeyIndex_ = -1;
            std::printf("группа %d: записано %d\n", displayNum, n);
        } else {
            const std::uint64_t nowMs = SDL_GetTicks();
            const bool isDoubleTap = (lastGroupKeyIndex_ == groupIndex) &&
                                     (nowMs - lastGroupKeyTimeMs_ <= 350);
            lastGroupKeyTimeMs_ = nowMs;
            lastGroupKeyIndex_ = groupIndex;

            app_.selection = selectGroup(app_, groupIndex, sim_);
            app_.squadScroll = 0;
            app_.selectedBuilding = -1;
            app_.cmdPage = 0;
            // Смена выделения снимает незавершённый ввод: иначе, например,
            // включённый режим дороги остался бы и следующий ЛКМ строил бы
            // дорогу вместо приказа отряду.
            app_.pendingOrder = 0;
            app_.pendingPath = false;
            app_.pendingWall = false;
            app_.pendingSpell = -1;
            buildPreview_ = BuildPreview{};
            std::printf("группа %d: выбрано %zu\n", displayNum,
                        app_.selection.size());

            const bool overlayOpen = briefingVisible_ || helpVisible_ ||
                                     pauseMenu_.visible() ||
                                     endMenu_.visible();

            // Повторное нажатие цифры группы центрирует камеру на центре отряда,
            // только если поверх карты не открыты пауза, брифинг или справка.
            if (isDoubleTap && !overlayOpen && !app_.selection.empty()) {
                long long sumX = 0;
                long long sumY = 0;
                int aliveCount = 0;
                for (int id : app_.selection) {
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
                    const float viewW = panelFrame(kWidth, kHeight).x;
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
        if (app_.pendingOrder > 0 || app_.pendingPath ||
            app_.pendingWall || app_.pendingSpell >= 0) {
            app_.pendingOrder = 0;
            app_.pendingPath = false;
            app_.pendingWall = false;
            app_.pendingSpell = -1;
            std::printf("приказ: отменено\n");
        } else if (app_.debugPlace != 0) {
            app_.debugPlace = 0;
            app_.debugPlaceType = -1;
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
        for (int id : app_.selection) {
            br::orderStop(sim_, id);
            ++stopped;
        }
        std::printf("стоп: %d юнит(ов)\n", stopped);
    } else if (keyCfg_.harvestWood.matches(sc)) {
        if (!ordersAllowed()) return;
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int ok =
            br::orderGroupHarvest(sim_, content_, app_.selection, false, activeFog);
        std::printf("лес: приказ получили %d из %zu\n", ok,
                    app_.selection.size());
    } else if (keyCfg_.harvestMine.matches(sc)) {
        if (!ordersAllowed()) return;
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int ok =
            br::orderGroupHarvest(sim_, content_, app_.selection, true, activeFog);
        std::printf("шахта: приказ получили %d из %zu\n", ok,
                    app_.selection.size());
    } else if (keyCfg_.build.matches(sc)) {
        // Базовое жилище зависит от стороны: у людей hut, у кунгов shack.
        const char* hutKey = (playerSide_ == 0) ? "hut" : "shack";
        const br::BuildingInfo* hut = content_.rules.buildingByKey(hutKey);
        // Проверяем, что выбран живой рабочий и изба разрешена в миссии.
        bool hasWorkerSelected = false;
        for (int id : app_.selection) {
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
        } else if (!hut) {
            std::printf("стройка: жилище не найдено в buildings.json\n");
        } else {
            buildPreview_.type = hut->id;
            buildPreview_.size = hut->size;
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
        briefingScrollY_ = 0.0f;
    } else if (keyCfg_.zoomIn.matches(sc)) {
        applyZoom(cam_.zoom + 1);
    } else if (keyCfg_.zoomOut.matches(sc)) {
        applyZoom(cam_.zoom - 1);
    }
}
