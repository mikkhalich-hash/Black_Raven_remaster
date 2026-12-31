// game/session_mouse — обработка мыши игровой сессии.
#include "game/session.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/group.h"
#include "core/units.h"
#include "game/selection.h"
#include "ui/debug_menu.h"
#include "ui/hud_minimap.h"

void GameSession::handleMouseDown(const SDL_Event& ev) {
    debugMenuGesture_.reset();
    // Новое нажатие сбрасывает флаги прошлого клика: отпускание могло прийти
    // за пределами окна и не сбросить их.
    app_.commandClick = false;
    app_.buildingClick = false;

    // Кнопка «?» (Справка) в правом нижнем углу правой панели.
    if (ev.button.button == keyCfg_.mouseSelect) {
        const SDL_FRect hr = helpButtonRect(kWidth, kHeight);
        if (ev.button.x >= hr.x && ev.button.x <= hr.x + hr.w &&
            ev.button.y >= hr.y && ev.button.y <= hr.y + hr.h) {
            app_.boxActive = false;
            app_.boxDragging = false;
            helpVisible_ = true;
            return;
        }

        // Кнопки ←/→/× выбранного ЛКМ ожидающего заказа в полосе очереди.
        if (app_.selectedBuilding >= 0) {
            for (const QueueActionRect& qa : hud_.queueActionRects) {
                if (ev.button.x < qa.rect.x ||
                    ev.button.x > qa.rect.x + qa.rect.w ||
                    ev.button.y < qa.rect.y ||
                    ev.button.y > qa.rect.y + qa.rect.h)
                    continue;
                const br::BuildingState* b =
                    sim_.findBuilding(app_.selectedBuilding);
                if (!b || b->owner != playerSide_ || qa.waitIndex < 0) return;
                // HUD мог отрисоваться до изменения очереди симуляцией:
                // не применяем действие к уже другому заказу.
                if (hud_.queueSelectedIndex >= 0 &&
                    (hud_.queueBuildingId != app_.selectedBuilding ||
                     std::size_t(qa.waitIndex) >= b->queue.size() ||
                     hud_.queueSelectionSnapshot != b->queue))
                    return;
                if (!qa.enabled) {
                    app_.commandClick = true;
                    return;
                }
                std::string why;
                bool ok = false;
                if (qa.action == 0)
                    ok = br::moveQueuedProduceToFront(
                        sim_, app_.selectedBuilding, qa.waitIndex, &why);
                else if (qa.action == 1)
                    ok = br::moveQueuedProduceToEnd(
                        sim_, app_.selectedBuilding, qa.waitIndex, &why);
                else
                    ok = br::removeQueuedProduceAt(
                        sim_, app_.selectedBuilding, qa.waitIndex, &why);
                if (ok) {
                    hud_.queueActionRects.clear();
                    hud_.queueHoverIndex = -1;
                    if (qa.action == 2) {
                        hud_.queueSelectedIndex = -1;
                        hud_.queueSelectedType = -1;
                        hud_.queueSelectionSnapshot.clear();
                    } else if (const br::BuildingState* after =
                                   sim_.findBuilding(app_.selectedBuilding)) {
                        if (!after->queue.empty()) {
                            const int nextIndex =
                                qa.action == 0
                                    ? 0
                                    : int(after->queue.size()) - 1;
                            hud_.queueSelectedIndex = nextIndex;
                            hud_.queueSelectedType =
                                after->queue[std::size_t(nextIndex)];
                            hud_.queueSelectionSnapshot = after->queue;
                        }
                    }
                    std::printf("очередь: заказ изменён\n");
                } else {
                    std::printf("очередь: нельзя: %s\n", why.c_str());
                }
                app_.commandClick = true;
                return;
            }

            // ЛКМ по ожидающему заказу выбирает его. Повторный клик снимает
            // выбор; клик по текущему заказу или промежутку тоже сбрасывает
            // выбор, но не даёт приказов карте.
            if (hud_.queueBuildingId == app_.selectedBuilding) {
                br::BuildingState* b =
                    sim_.findBuilding(app_.selectedBuilding);
                if (b && b->owner == playerSide_) {
                    for (std::size_t qi = 0; qi < hud_.queueRects.size(); ++qi) {
                        const SDL_FRect& qr = hud_.queueRects[qi];
                        if (ev.button.x < qr.x ||
                            ev.button.x > qr.x + qr.w ||
                            ev.button.y < qr.y ||
                            ev.button.y > qr.y + qr.h)
                            continue;
                        const int waitIndex =
                            qi < hud_.queueRectIndexes.size()
                                ? hud_.queueRectIndexes[qi]
                                : -1;
                        if (waitIndex < 0 ||
                            std::size_t(waitIndex) >= b->queue.size())
                            return;
                        const bool same =
                            hud_.queueSelectedIndex == waitIndex &&
                            hud_.queueSelectedType ==
                                b->queue[std::size_t(waitIndex)];
                        if (same) {
                            hud_.queueSelectedIndex = -1;
                            hud_.queueSelectedType = -1;
                            hud_.queueSelectionSnapshot.clear();
                        } else {
                            hud_.queueSelectedIndex = waitIndex;
                            hud_.queueSelectedType =
                                b->queue[std::size_t(waitIndex)];
                            hud_.queueSelectionSnapshot = b->queue;
                        }
                        hud_.queueActionRects.clear();
                        app_.commandClick = true;
                        return;
                    }
                    const SDL_FRect& strip = hud_.queueStripRect;
                    if (strip.w > 0.0f && strip.h > 0.0f &&
                        ev.button.x >= strip.x &&
                        ev.button.x <= strip.x + strip.w &&
                        ev.button.y >= strip.y &&
                        ev.button.y <= strip.y + strip.h) {
                        hud_.queueSelectedIndex = -1;
                        hud_.queueSelectedType = -1;
                        hud_.queueSelectionSnapshot.clear();
                        hud_.queueActionRects.clear();
                        app_.commandClick = true;
                        return;
                    }
                }
            }
        }

        // Клик по плашке ресурсов не должен проваливаться в карту.
        const SDL_FRect resBox = resourcesBarRect(hud_);
        if (resBox.w > 0.0f && resBox.h > 0.0f &&
            ev.button.x >= resBox.x && ev.button.x <= resBox.x + resBox.w &&
            ev.button.y >= resBox.y && ev.button.y <= resBox.y + resBox.h) {
            app_.commandClick = true;
            return;
        }

        // Клик по одному из индикаторов outLED: центрируем камеру на
        // клетке последнего события и не трогаем выделение отряда.
        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell = wbarLedRect(idx, kWidth, kHeight);
            if (ev.button.x < cell.x || ev.button.x > cell.x + cell.w ||
                ev.button.y < cell.y || ev.button.y > cell.y + cell.h)
                continue;
            if (sim_.ledX[idx] >= 0 && sim_.ledY[idx] >= 0) {
                const float viewW = panelFrame(kWidth, kHeight).x;
                const float viewH = float(kHeight - gUi.bottom.height);
                cam_.x = (float(sim_.ledX[idx]) + 0.5f) *
                             float(br::kTileSide) *
                             float(cam_.zoom) -
                         viewW * 0.5f;
                cam_.y = (float(sim_.ledY[idx]) + 0.5f) *
                             float(br::kTileSide) *
                             float(cam_.zoom) -
                         viewH * 0.5f;
                clampCamera(cam_, map_);
            }
            return;
        }

        // Клик по иконкам выделенного отряда в нижней панели.
        const UiBottom& bottom = gUi.bottom;
        const float bottomY = float(kHeight - bottom.height);
        if (ev.button.y >= bottomY && !app_.selection.empty()) {
            const float step = float(bottom.squadSize + bottom.squadGap);
            const float sz = float(bottom.squadSize);
            const float y0 = bottomY + float(bottom.squadY);
            const SquadView squad =
                squadView(sim_, app_.selection, kWidth, app_.squadScroll);
            int shown = 0;
            for (int id : squad.ids) {
                const float x0 = float(bottom.squadX) + float(shown) * step;
                if (ev.button.x >= x0 && ev.button.x <= x0 + sz &&
                    ev.button.y >= y0 && ev.button.y <= y0 + sz) {
                    const bool shift =
                        (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                    if (shift) {
                        app_.selection.erase(
                            std::remove(app_.selection.begin(),
                                        app_.selection.end(), id),
                            app_.selection.end());
                    } else {
                        app_.selection = {id};
                        app_.squadScroll = 0;
                    }
                    releaseUnselectedMoveOnly();
                    return;
                }
                ++shown;
            }
        }
    }

    // Средняя кнопка мыши — панорамирование камеры (PC-управление), если
    // она не назначена пользователем на выбор/приказ: явная привязка
    // важнее настройки панорамирования по умолчанию.
    const bool panAssignedToAction =
        gUi.camera.panButton == keyCfg_.mouseSelect ||
        gUi.camera.panButton == keyCfg_.mouseOrder;
    if (ev.button.button == gUi.camera.panButton && !panAssignedToAction) {
        if (ev.button.x >= panelFrame(kWidth, kHeight).x ||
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
            const float viewW = std::max(64.0f, panelFrame(kWidth, kHeight).x);
            const float viewH =
                std::max(64.0f, float(kHeight - gUi.bottom.height));
            cam_.x = (float(mcx) + 0.5f) * float(br::kTileSide) *
                         float(cam_.zoom) - viewW * 0.5f;
            cam_.y = (float(mcy) + 0.5f) * float(br::kTileSide) *
                         float(cam_.zoom) - viewH * 0.5f;
            clampCamera(cam_, map_);
            return;
        }
        if (ev.button.button == keyCfg_.mouseOrder && ordersAllowed() &&
            !app_.selection.empty()) {
            int given = 0;
            if (app_.selection.size() == 1) {
                given = br::orderMove(sim_, app_.selection.front(), mcx, mcy,
                                      true, &content_) ? 1 : 0;
            } else {
                given = br::orderGroupMove(sim_, content_, app_.selection, mcx,
                                           mcy);
            }
            std::printf("миникарта: приказ %d юнит(ам) в (%d,%d)\n", given, mcx,
                        mcy);
            return;
        }
        if (ev.button.button == keyCfg_.mouseOrder && ordersAllowed() &&
            app_.selection.empty() && app_.selectedBuilding >= 0) {
            const br::BuildingState* b =
                sim_.findBuilding(app_.selectedBuilding);
            const bool ctrlAppend =
                (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
            if (b && b->alive && b->owner == playerSide_ &&
                br::setBuildingRallyPoint(sim_, content_, b->id, mcx, mcy,
                                          ctrlAppend)) {
                std::printf("миникарта: точка сбора (%d,%d)%s\n", mcx, mcy,
                            ctrlAppend ? " [цепочка]" : "");
            }
            return;
        }
        return;
    }

    // ПКМ по кнопке найма/исследования в правой панели отменяет заказ.
    // Проверяем до общего запрета кликов по HUD, иначе отмена не сработает.
    if (ev.button.button == keyCfg_.mouseOrder) {
        for (std::size_t ci = 0; ci < hud_.commandRects.size(); ++ci) {
            const SDL_FRect& r = hud_.commandRects[ci];
            const bool hitBtn = ev.button.x >= r.x &&
                                ev.button.x <= r.x + r.w &&
                                ev.button.y >= r.y &&
                                ev.button.y <= r.y + r.h;
            if (!hitBtn) continue;
            if (ci < hud_.commands.size() &&
                hud_.commands[ci].kind == CmdKind::Hire &&
                app_.selectedBuilding >= 0) {
                std::string why;
                if (br::cancelProduceOrder(sim_, content_,
                                           app_.selectedBuilding, &why))
                    std::printf("найм: последний заказ отменён\n");
                else
                    std::printf("найм: отменить нельзя: %s\n", why.c_str());
            } else if (ci < hud_.commands.size() &&
                       hud_.commands[ci].kind == CmdKind::Research &&
                       app_.selectedBuilding >= 0) {
                if (br::cancelResearch(sim_, content_, playerSide_,
                                       hud_.commands[ci].arg))
                    std::printf("исследование: отменено\n");
            }
            return;
        }
    }

    // ЛКМ по кнопке команды обрабатываем до проверки HUD: иначе клик по
    // правой панели будет отброшен как «клик по фону».
    if (ev.button.button == keyCfg_.mouseSelect) {
        for (std::size_t ci = 0; ci < hud_.commandRects.size(); ++ci) {
            const SDL_FRect& r = hud_.commandRects[ci];
            const bool hitBtn = ev.button.x >= r.x &&
                                ev.button.x <= r.x + r.w &&
                                ev.button.y >= r.y &&
                                ev.button.y <= r.y + r.h;
            if (!hitBtn || ci >= hud_.commands.size()) continue;
            const CmdButton& cb = hud_.commands[ci];
            if (ev.button.clicks >= 2 && cb.kind == CmdKind::Spell &&
                (cb.arg == 16 || cb.arg == 19)) {
                bool toggled = false;
                for (int id : app_.selection)
                    if (br::toggleAutoSupport(sim_, id, cb.arg))
                        toggled = true;
                if (toggled) {
                    app_.pendingSpell = -1;
                    app_.commandClick = true;
                    std::printf("режим автоподдержки переключён\n");
                    return;
                }
            }
            if (!cb.enabled) {
                if (!cb.disabledReason.empty()) {
                    showStatusBanner("Недоступно: " + cb.disabledReason,
                                     SDL_Color{255, 140, 140, 255}, 2200);
                    std::printf("команда: нельзя: %s\n",
                                cb.disabledReason.c_str());
                }
                app_.commandClick = true;
                return;
            }
            if (!executeCommandButton(cb)) continue;
            app_.commandClick = true;
            return;   // кнопка обработана
        }
    }

    int cx = 0;
    int cy = 0;
    screenToCell(ev.button.x, ev.button.y, cam_, map_, cx, cy);
    const HoverTarget hit = findHoverTargetAt(ev.button.x, ev.button.y);

    // Режим приказа из панели: ЛКМ выполняет его, ПКМ отменяет.
    if (ev.button.button == keyCfg_.mouseOrder &&
        (app_.pendingOrder > 0 || app_.pendingPath ||
         app_.pendingWall || app_.pendingSpell >= 0)) {
        app_.pendingOrder = 0;
        app_.pendingPath = false;
        app_.pendingWall = false;
        app_.pendingSpell = -1;
        std::printf("приказ: отменено\n");
        return;
    }

    // Клики по правой колонке WBAR (мимо миникарты/кнопок) и нижней полосе HUD
    // не должны проваливаться на карту (ни ЛКМ, ни ПКМ).
    const float panelLeft = panelFrame(kWidth, kHeight).x;
    const float bottomTop = float(kHeight - gUi.bottom.height);
    const SDL_FRect resBox = resourcesBarRect(hud_);
    const bool inResBox =
        (resBox.w > 0.0f && resBox.h > 0.0f &&
         ev.button.x >= resBox.x && ev.button.x <= resBox.x + resBox.w &&
         ev.button.y >= resBox.y && ev.button.y <= resBox.y + resBox.h);
    if (ev.button.x >= panelLeft || ev.button.y >= bottomTop || inResBox) return;

    if (app_.pendingWall) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            app_.commandClick = true;
            if (!ordersAllowed()) return;
            std::string why;
            if (br::orderBuildWall(sim_, content_, playerSide_, cx, cy, &why)) {
                br::applyBuiltTiles(sim_, content_);
                std::printf("частокол: построен в (%d,%d)\n", cx, cy);
            } else {
                std::printf("частокол: нельзя в (%d,%d): %s\n", cx, cy,
                            why.empty() ? "ошибка" : why.c_str());
            }
            return;
        }
    }

    if (app_.pendingPath) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            app_.commandClick = true;
            if (!ordersAllowed()) return;
            std::string why;
            if (br::orderBuildPath(sim_, content_, playerSide_, cx, cy, &why)) {
                br::applyBuiltTiles(sim_, content_);
                std::printf("дорога: построена в (%d,%d)\n", cx, cy);
                // Режим остаётся включённым для цепочки клеток.
            } else {
                std::printf("дорога: нельзя в (%d,%d): %s\n", cx, cy,
                            why.empty() ? "ошибка" : why.c_str());
            }
            return;
        }
    }

    if (app_.pendingOrder > 0) {
        if (ev.button.button == keyCfg_.mouseOrder) {
            app_.pendingOrder = 0;
            std::printf("приказ: отменено\n");
            return;
        }
        if (ev.button.button == keyCfg_.mouseSelect) {
            const int mode = app_.pendingOrder;
            app_.pendingOrder = 0;
            app_.commandClick = true;
            if (!ordersAllowed() || app_.selection.empty()) return;
            if (mode == 1) {
                if (app_.selection.size() == 1)
                    br::orderMove(sim_, app_.selection.front(), cx, cy, true,
                                  &content_);
                else
                    br::orderGroupMove(sim_, content_, app_.selection, cx, cy);
                return;
            }
            if (mode == 2) {
                // Принудительная атака: можно указать и своего юнита.
                if (hit.unitId >= 0) {
                    if (app_.selection.size() > 1)
                        br::orderGroupAttack(sim_, content_, app_.selection,
                                             hit.unitId, true);
                    else
                        for (int id : app_.selection)
                            if (id != hit.unitId)
                                br::orderAttack(sim_, id, hit.unitId, true);
                    return;
                }
                if (hit.buildingId >= 0 && !hit.isMine) {
                    if (app_.selection.size() > 1)
                        br::orderGroupAttackBuilding(sim_, content_,
                                                     app_.selection,
                                                     hit.buildingId);
                    else
                        for (int id : app_.selection)
                            br::orderAttackBuilding(sim_, id, hit.buildingId);
                    for (int id : app_.selection)
                        if (br::UnitState* u = sim_.findUnit(id))
                            u->siegeForced = true;
                    return;
                }
                // Катапульты могут стрелять по пустой клетке/частоколу.
                int catapults = 0;
                std::vector<int> others;
                for (int id : app_.selection)
                    if (br::orderAttackArea(sim_, content_, id, cx, cy, true))
                        ++catapults;
                    else
                        others.push_back(id);
                if (catapults > 0) {
                    // Смешанная группа: катапульты получили огневой приказ,
                    // остальные идут к точке обычным движением, а не молча
                    // остаются без приказа.
                    if (others.size() == 1)
                        br::orderMove(sim_, others.front(), cx, cy, true,
                                      &content_);
                    else if (!others.empty())
                        br::orderGroupMove(sim_, content_, others, cx, cy);
                    std::printf("катапульта: огонь по площади (%d,%d)\n", cx,
                                cy);
                    return;
                }
                if (app_.selection.size() == 1)
                    br::orderMove(sim_, app_.selection.front(), cx, cy, true,
                                  &content_);
                else
                    br::orderGroupMove(sim_, content_, app_.selection, cx, cy);
                return;
            }
            if (mode == 3) {
                if (hit.buildingId >= 0 && !hit.isMine &&
                    hit.owner == playerSide_) {
                    for (int id : app_.selection)
                        br::orderRepair(sim_, content_, id, hit.buildingId);
                    return;
                }
                return;
            }
        }
    }


    // Отладка: ставим юнита или здание в выбранную клетку.
    if (app_.debugPlace != 0) {
        if (ev.button.button == keyCfg_.mouseOrder) {
            app_.debugPlace = 0;
            app_.debugPlaceType = -1;
            std::printf("отладка: установка отменена\n");
            return;
        }
        if (ev.button.button == keyCfg_.mouseSelect) {
            if (cx < 0 || cy < 0 || cx >= map_.width || cy >= map_.height)
                return;
            if (app_.debugPlace == 1) {
                if (br::debugSpawnUnit(sim_, content_, playerSide_,
                                       app_.debugPlaceType, cx, cy) >= 0)
                    std::printf("отладка: юнит %d в (%d,%d)\n",
                                app_.debugPlaceType, cx, cy);
            } else {
                br::debugBuildBuilding(sim_, content_, playerSide_,
                                       app_.debugPlaceType, cx, cy);
                br::applyNewBuildings(sim_, content_);
                br::applyFelledTrees(sim_, content_);
            }
            refreshFog_();
            app_.debugPlace = 0;
            app_.debugPlaceType = -1;
            return;
        }
    }

    // Режим постройки: ЛКМ ставит здание, ПКМ отменяет.
    if (buildPreview_.type >= 0) {
        if (ev.button.button == keyCfg_.mouseSelect) {
            // Клик постановки не должен обрабатываться ещё раз на mouse-up
            // как клик по земле: иначе выделение рабочих снимается сразу
            // после приказа строить.
            app_.commandClick = true;
            // Если за время выбора места выделение потеряло всех рабочих — сбрасываем режим.
            if (app_.selection.empty()) {
                buildPreview_ = BuildPreview{};
                return;
            }
            if (!ordersAllowed()) {
                std::printf("стройка: миссия окончена\n");
                return;
            }
            int built = 0;
            std::string why;
            for (int id : app_.selection)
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

    // Режим заклинания: ЛКМ выбирает цель и применяет магию.
    if (app_.pendingSpell >= 0 && ev.button.button == keyCfg_.mouseSelect) {
        // Как и у остальных приказов, после конца миссии заклинание не
        // применяется: orderSpell менял бы уже завершённую симуляцию.
        if (!ordersAllowed()) return;
        const br::SpellDef* sd = content_.spells.find(app_.pendingSpell);
        app_.commandClick = true;
        if (!sd) {
            app_.pendingSpell = -1;
        } else if (sd->effect == br::SpellEffect::Raise) {
            const int corpseId = corpseUnderCursor(
                ev.button.x, ev.button.y, cam_, map_, sim_);
            if (corpseId < 0) {
                std::printf("магия: выберите труп\n");
                return;
            }
            int cast = 0;
            for (int id : app_.selection)
                if (br::orderRaise(sim_, content_, id, corpseId)) ++cast;
            if (cast > 0) {
                std::printf("магия: %s (%d маг.)\n",
                            sd->name.c_str(), cast);
                app_.pendingSpell = -1;
            } else {
                std::printf("магия: нельзя оживить этот труп\n");
            }
            return;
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
            int walking = 0;
            std::string why;
            for (int id : app_.selection) {
                if (br::orderSpellManual(sim_, content_, id, app_.pendingSpell,
                                         targetId, selfSpell ? -1 : cx,
                                         selfSpell ? -1 : cy, &why)) {
                    ++cast;
                    const br::UnitState* u = sim_.findUnit(id);
                    if (u && u->pendingSpellId >= 0) ++walking;
                }
            }
            if (cast > 0) {
                if (walking > 0) {
                    std::printf(
                        "магия: %s — приказ принят (идут к цели: %d, "
                        "применено: %d)\n",
                        sd->name.c_str(), walking, cast - walking);
                    showStatusBanner("Маг идёт к цели: " + sd->name,
                                     SDL_Color{255, 235, 130, 255}, 2000);
                } else {
                    std::printf("магия: %s применено (%d маг.)\n",
                                sd->name.c_str(), cast);
                }
                app_.pendingSpell = -1;
                refreshFog_();
            } else {
                std::printf("магия: нельзя: %s\n", why.c_str());
                showStatusBanner(
                    "Заклинание: " +
                        (why.empty() ? std::string("нельзя") : why),
                    SDL_Color{255, 140, 140, 255}, 2200);
            }
            return;
        }
    }

    if (ev.button.button == keyCfg_.mouseSelect) {
        // На двойном клике не начинаем рамку выделения: выбор всех однотипных
        // юнитов сработает при отпускании (handleMouseUp) или сразу по нажатию.
        if (ev.button.clicks >= 2) {
            app_.boxActive = false;
            app_.boxDragging = false;
            return;
        }

        // Рамка начинается в любой точке карты, независимо от проходимости
        // и от того, стоит ли под курсором здание. Здание выбирается уже
        // на отпускании, если протяжки не было.
        boxBegin(app_, ev.button.x, ev.button.y);
    } else if (ev.button.button == keyCfg_.mouseOrder &&
               app_.selection.empty() && app_.selectedBuilding >= 0 &&
               ordersAllowed() && insideMap) {
        const br::BuildingState* b =
            sim_.findBuilding(app_.selectedBuilding);
        const bool ctrlAppend = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
        if (b && b->alive && b->owner == playerSide_ &&
            br::setBuildingRallyPoint(sim_, content_, b->id, cx, cy,
                                      ctrlAppend)) {
            std::printf("здание %d: точка сбора (%d,%d)%s\n", b->id, cx, cy,
                        ctrlAppend ? " [цепочка]" : "");
        }
    } else if (ev.button.button == keyCfg_.mouseOrder && !app_.selection.empty() &&
               ordersAllowed()) {
        pruneDeadSelection(app_, sim_);
        if (app_.selection.empty()) return;
        bool ownSelection = false;
        for (int id : app_.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_) {
                ownSelection = true;
                break;
            }
        }
        if (!ownSelection) return;

        const SDL_Keymod mods = SDL_GetModState();
        const bool ctrlOrder = (mods & SDL_KMOD_CTRL) != 0;
        const bool shiftOrder = (mods & SDL_KMOD_SHIFT) != 0;
        if (ctrlOrder) {
            const int squad = br::beginGroupOrder(sim_, app_.selection);
            const br::FogState* activeFog =
                fogEnabled_ ? &fog_ : nullptr;
            for (int id : app_.selection) {
                br::UnitState* u = sim_.findUnit(id);
                if (!u || !u->alive || u->owner != playerSide_) continue;
                if (shiftOrder) {
                    u->stance = br::UnitStance::MoveOnly;
                    u->revertMoveOnlyOnArrive = false;
                }
                bool typed = false;
                bool queued = false;
                if (!shiftOrder && hit.valid && hit.buildingId >= 0) {
                    if (hit.isMine) {
                        typed = true;
                        queued = br::queueHarvestMineOrder(
                            sim_, content_, id, hit.targetCx, hit.targetCy,
                            activeFog);
                    } else if (hit.owner == playerSide_) {
                        const br::BuildingState* own =
                            sim_.findBuilding(hit.buildingId);
                        const br::BuildingInfo* bi =
                            own ? rules_.building(own->type) : nullptr;
                        if (own && bi &&
                            (own->hp < bi->health || own->buildProgress > 0)) {
                            typed = true;
                            queued = br::queueRepairOrder(
                                sim_, content_, id, own->id);
                        }
                    }
                }
                if (!typed) queued = br::queueMoveOrder(sim_, id, cx, cy);
                if (queued) {
                    if (br::UnitState* now = sim_.findUnit(id)) {
                        now->groupMove = true;
                        now->squadId = squad;
                    }
                }
            }
            return;
        }
        if (shiftOrder) {
            if (app_.selection.size() > 1) {
                for (int id : app_.selection) {
                    br::UnitState* u = sim_.findUnit(id);
                    if (!u || !u->alive || u->owner != playerSide_) continue;
                    u->stance = br::UnitStance::MoveOnly;
                    u->revertMoveOnlyOnArrive = false;
                    br::cancelRaise(sim_, id);
                }
                br::orderGroupMove(sim_, content_, app_.selection, cx, cy);
                return;
            }
            for (int id : app_.selection) {
                br::UnitState* u = sim_.findUnit(id);
                if (!u || !u->alive || u->owner != playerSide_) continue;
                u->stance = br::UnitStance::MoveOnly;
                u->revertMoveOnlyOnArrive = false;
                br::orderMove(sim_, id, cx, cy, true, &content_);
            }
            return;
        }
        for (int id : app_.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_)
                u->stance = br::UnitStance::Normal;
        }

        // Видимость: у здания/рудника решает блок целиком — подсказка под
        // курсором (findHoverTargetAt) показывает рамку по тому же правилу,
        // поэтому клик по кайме разведанного рудника не должен считаться
        // кликом в туман.
        bool cellSeen = !fogEnabled_ || br::fogSeen(fog_, cx, cy);
        if (!cellSeen && hit.buildingId >= 0) cellSeen = true;

        // Неразведанный туман: только движение, без атаки/добычи.
        if (!cellSeen) {
            if (app_.selection.size() == 1) {
                br::cancelRaise(sim_, app_.selection.front());
                br::orderMove(sim_, app_.selection.front(), cx, cy, true,
                              &content_);
            } else {
                for (int id : app_.selection) br::cancelRaise(sim_, id);
                br::orderGroupMove(sim_, content_, app_.selection, cx, cy);
            }
            return;
        }
        if (!hit.valid) return;

        // Здание или рудник.
        if (hit.buildingId >= 0) {
            if (hit.isMine) {
                const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
                int started = 0;
                for (int id : app_.selection)
                    if (br::orderHarvestAt(sim_, content_, id, hit.targetCx,
                                           hit.targetCy, true, activeFog,
                                           /*manual=*/true))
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
                    for (int id : app_.selection)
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
                    for (int id : app_.selection) {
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
                for (int id : app_.selection) br::cancelRaise(sim_, id);
                int attackers = 0;
                if (app_.selection.size() > 1)
                    attackers = br::orderGroupAttackBuilding(
                        sim_, content_, app_.selection, hit.buildingId);
                else
                    for (int id : app_.selection)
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
                sim_, content_, app_.selection, cx, cy, activeFog);
            if (started > 0) {
                std::printf("лес: %d рабочий(их) распределены у (%d,%d)\n",
                            started, cx, cy);
                return;
            }
        }

        // Вражеский юнит: любая сторона, кроме своей и нейтральной (2),
        // как в updateCursor и автоцели ядра.
        if (hit.unitId >= 0 && hit.owner != playerSide_ &&
            hit.owner != 2) {
            int ok = 0;
            if (app_.selection.size() > 1)
                ok = br::orderGroupAttack(sim_, content_, app_.selection,
                                          hit.unitId);
            else
                for (int id : app_.selection)
                    if (br::orderAttack(sim_, id, hit.unitId)) ++ok;
            if (ok > 0) {
                std::printf("приказ: %d юнит(ов) атакуют %d\n", ok, hit.unitId);
            }
            return;
        }

        // Труп — отправляем магов оживлять. Если в выделении нет никого,
        // кто умеет оживлять, клик должен работать как обычный приказ
        // движения: труп не занимает клетку и не должен блокировать ход.
        if (hit.corpseId >= 0) {
            int ok = 0;
            for (int id : app_.selection)
                if (br::orderRaise(sim_, content_, id, hit.corpseId)) ++ok;
            if (ok > 0) {
                std::printf("приказ: %d маг(ов) оживляют труп %d\n", ok,
                            hit.corpseId);
                return;
            }
        }

        if (app_.selection.size() == 1) {
            const int id = app_.selection.front();
            br::cancelRaise(sim_, id);
            if (br::orderMove(sim_, id, cx, cy, true, &content_)) {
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
            for (int id : app_.selection) br::cancelRaise(sim_, id);
            const int given =
                br::orderGroupMove(sim_, content_, app_.selection, cx, cy);
            std::printf("приказ: %d юнит(ов) идут группой в (%d,%d)\n", given, cx, cy);
        }

    }
}


void GameSession::handleMouseUp(const SDL_Event& ev) {
    if (ev.button.button == gUi.camera.panButton && panning_) {
        panning_ = false;
        return;
    }
    if (ev.button.button == keyCfg_.mouseSelect && minimapDrag_) {
        minimapDrag_ = false;
        return;
    }
    if (ev.button.button != keyCfg_.mouseSelect) return;

    // Рамка выделения: отпускание в любом месте завершает выбор — в том
    // числе над нижней панелью или правой колонкой, куда может зайти край
    // рамки. Угол подрезаем по игровой области, чтобы в выбор не попали
    // юниты, закрытые панелью (и клик не провалился в интерфейс).
    if (app_.boxActive && app_.boxDragging) {
        app_.boxX1 = std::clamp(app_.boxX1, 0.0f,
                                panelFrame(kWidth, kHeight).x);
        app_.boxY1 = std::clamp(app_.boxY1, 0.0f,
                                float(kHeight - gUi.bottom.height));
        const bool shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        const int count = selectInBox(app_, sim_, cam_, map_, playerSide_, shift,
                                      app_.selection);
        if (!shift) app_.squadScroll = 0;
        std::printf("рамка: выделено %d\n", count);
        lastClickUnitId_ = -1;
        app_.boxActive = false;
        app_.boxDragging = false;
        return;
    }

    // Отпускание ЛКМ над индикатором WBAR не должно снимать выделение.
    {
        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell = wbarLedRect(idx, kWidth, kHeight);
            if (ev.button.x >= cell.x && ev.button.x <= cell.x + cell.w &&
                ev.button.y >= cell.y && ev.button.y <= cell.y + cell.h)
                return;
        }
    }

    if (app_.buildingClick || app_.commandClick) {
        app_.buildingClick = false;
        app_.commandClick = false;
        app_.boxActive = false;
        app_.boxDragging = false;
        lastClickUnitId_ = -1;
        return;
    }

    // Отпускание ЛКМ над правой панелью WBAR или нижней полосой HUD не
    // выделяет юнитов и не снимает текущее выделение.
    if (ev.button.x >= panelFrame(kWidth, kHeight).x ||
        ev.button.y >= float(kHeight - gUi.bottom.height)) {
        app_.boxActive = false;
        app_.boxDragging = false;
        return;
    }

    // Одиночный клик: рамку (если она была протянута) завершили выше.
    {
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

                app_.selectedBuilding = -1;
                app_.pendingOrder = 0;
                app_.pendingPath = false;
                app_.pendingWall = false;
                app_.pendingSpell = -1;
                app_.cmdPage = 0;

                if (isDoubleClick) {
                    // Границы видимой области экрана (без правой и нижней панелей HUD).
                    const float viewRight = panelFrame(kWidth, kHeight).x;
                    const float viewBottom =
                        float(kHeight - gUi.bottom.height);

                    const int picked = selectSameTypeOnScreen(
                        sim_, content_, cam_, map_, playerSide_, hit.unitId,
                        viewRight, viewBottom, app_.selection);
                    app_.squadScroll = 0;
                    std::printf("двойной клик: выделено %d юнит(ов)\n", picked);
                    // Сбрасываем счётчик, чтобы тройной клик не срабатывал повторно.
                    lastClickUnitId_ = -1;
                    lastClickUnitTimeMs_ = 0;
                } else {
                    lastClickUnitId_ = hit.unitId;
                    lastClickUnitTimeMs_ = nowMs;
                    // Обычный одиночный клик (или Shift+клик).
                    bool hadEnemy = false;
                    for (int id : app_.selection)
                        for (const br::UnitState& u : sim_.units)
                            if (u.id == id && u.owner != playerSide_)
                                hadEnemy = true;

                    if (shift && !hadEnemy) {
                        auto it = std::find(app_.selection.begin(),
                                            app_.selection.end(), hit.unitId);
                        if (it != app_.selection.end())
                            app_.selection.erase(it);
                        else if (int(app_.selection.size()) < br::kMaxSquadSize)
                            app_.selection.push_back(hit.unitId);
                    } else {
                        app_.selection.clear();
                        app_.selection.push_back(hit.unitId);
                        app_.squadScroll = 0;
                    }
                    std::printf("выделен юнит %d (всего %zu)\n", hit.unitId,
                                app_.selection.size());
                }
            } else {
                // Клик по чужому юниту сбрасывает историю двойного клика.
                lastClickUnitId_ = -1;
                // Выделение чужого или нейтрального юнита для просмотра.
                app_.selectedBuilding = -1;
                app_.selection.clear();
                app_.squadScroll = 0;
                app_.pendingOrder = 0;
                app_.pendingPath = false;
                app_.pendingWall = false;
                app_.pendingSpell = -1;
                app_.cmdPage = 0;
                app_.selection.push_back(hit.unitId);
                std::printf("просмотр чужого юнита %d\n", hit.unitId);
            }
        } else if (hit.buildingId >= 0) {
            lastClickUnitId_ = -1;
            app_.selectedBuilding = hit.buildingId;
            app_.selection.clear();
            app_.squadScroll = 0;
            app_.pendingOrder = 0;
            app_.pendingPath = false;
            app_.pendingWall = false;
            app_.pendingSpell = -1;
            app_.cmdPage = 0;
            buildPreview_ = BuildPreview{};
            std::printf("выбрано здание %d\n", hit.buildingId);
        } else {
            lastClickUnitId_ = -1;
            if (!shift) {
                app_.selectedBuilding = -1;
                app_.selection.clear();
                app_.squadScroll = 0;
                app_.pendingOrder = 0;
                app_.pendingPath = false;
                app_.pendingWall = false;
                app_.pendingSpell = -1;
                app_.cmdPage = 0;
                std::printf("выделение снято\n");
            }
        }
    }
    app_.boxActive = false;
    app_.boxDragging = false;
}
