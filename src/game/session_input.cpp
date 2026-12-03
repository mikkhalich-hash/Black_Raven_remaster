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

#include "core/group.h"
#include "core/units.h"
#include "data/savegame.h"
#include "game/selection.h"
#include "ui/hud_minimap.h"
#include "ui/menu.h"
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

void GameSession::handleEvent(const SDL_Event& ev, bool& running) {
    // Пока открыт брифинг, любое нажатие его закрывает.
    if (briefingVisible_ && (ev.type == SDL_EVENT_KEY_DOWN ||
                             ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
        briefingVisible_ = false;
        return;
    }
    // Экран конца миссии: ввод только в него.
    if (endMenu_.visible()) {
        switch (endMenu_.handleEvent(ev)) {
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
                break;
            case br::PauseResult::Settings:
                br::runSettings(ren_, hudFont_, settings_, &music_, &sound_);
                br::applySettings(settings_, &music_, &sound_);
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
            cam_.x = (float(cx) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - kWidth / 2.0f;
            cam_.y = (float(cy) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - kHeight / 2.0f;
            clampCamera(cam_, map_);
        } else {
            boxMove(ev.motion.x, ev.motion.y);
        }
    }
    else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
        if (std::abs(ev.wheel.y) < 0.01f) return;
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

    // Средняя кнопка мыши — панорамирование камеры (PC-управление).
    if (ev.button.button == gUi.camera.panButton) {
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
            cam_.x = (float(mcx) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - kWidth / 2.0f;
            cam_.y = (float(mcy) + 0.5f) * float(br::Tileset::kTileSide) *
                         float(cam_.zoom) - kHeight / 2.0f;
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

    // Режим приказа из панели: ЛКМ выполняет его, ПКМ отменяет.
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
                const int foeId = unitUnderCursor(ev.button.x, ev.button.y,
                                                  cam_, map_, sim_, enemySide_);
                if (foeId >= 0) {
                    for (int id : gApp.selection)
                        br::orderAttack(sim_, id, foeId);
                    return;
                }
                int bcx = cx;
                int bcy = cy;
                if (br::buildingCenterAt(map_, cx, cy, &bcx, &bcy)) {
                    for (const br::BuildingState& b : sim_.buildings)
                        if (b.alive && b.owner != playerSide_ &&
                            b.cx == bcx && b.cy == bcy) {
                            for (int id : gApp.selection)
                                br::orderAttackBuilding(sim_, id, b.id);
                            return;
                        }
                }
                if (gApp.selection.size() == 1)
                    br::orderMove(sim_, gApp.selection.front(), cx, cy);
                else
                    br::orderGroupMove(sim_, gApp.selection, cx, cy);
                return;
            }
            if (mode == 3) {
                int bcx = cx;
                int bcy = cy;
                if (br::buildingCenterAt(map_, cx, cy, &bcx, &bcy)) {
                    for (const br::BuildingState& b : sim_.buildings)
                        if (b.alive && b.owner == playerSide_ &&
                            b.cx == bcx && b.cy == bcy) {
                            int started = 0;
                            for (int id : gApp.selection)
                                if (br::orderRepair(sim_, content_, id, b.id))
                                    ++started;
                            std::printf(started > 0
                                            ? "ремонт: приказ отдан\n"
                                            : "ремонт: нельзя чинить это здание\n");
                            break;
                        }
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
            int bcx = cx;
            int bcy = cy;
            if (br::buildingCenterAt(map_, cx, cy, &bcx, &bcy)) {
                for (const br::BuildingState& b : sim_.buildings) {
                    if (b.alive && b.cx == bcx && b.cy == bcy) {
                        int started = 0;
                        for (int id : gApp.selection)
                            if (br::orderRepair(sim_, content_, id, b.id))
                                ++started;
                        std::printf(started > 0
                                        ? "ремонт: приказ отдан\n"
                                        : "ремонт: нельзя чинить это здание\n");
                        break;
                    }
                }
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
    std::printf("клик %s: экран (%d,%d) -> клетка (%d,%d), тайл %d\n",
                ev.button.button == keyCfg_.mouseSelect ? "ЛКМ"
                : (ev.button.button == keyCfg_.mouseOrder ? "ПКМ" : "др."),
                int(ev.button.x), int(ev.button.y), cx, cy, tileNum);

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
            if (cb.kind == CmdKind::None || !cb.enabled) continue;
            if (cb.kind == CmdKind::Back || cb.kind == CmdKind::Cancel) {
                gApp.cmdPage = 0;
                gApp.selectedBuilding = -1;
                buildPreview_ = BuildPreview{};   // отмена сбрасывает стройку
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
                std::printf("дорожки: пока не реализованы\n");
            } else if (cb.kind == CmdKind::Wall) {
                std::printf("стена: пока не реализована\n");
            } else if (cb.kind == CmdKind::Move) {
                gApp.pendingOrder = 1;
                gApp.pendingRepair = false;
                gApp.pendingSpell = -1;
                buildPreview_ = BuildPreview{};
                std::printf("идти: выберите точку\n");
            } else if (cb.kind == CmdKind::Repair) {
                gApp.pendingOrder = 3;
                gApp.pendingRepair = false;
                gApp.pendingSpell = -1;
                buildPreview_ = BuildPreview{};
                std::printf("ремонт: выберите своё повреждённое здание\n");
            } else if (cb.kind == CmdKind::Attack) {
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
            } else if (cb.kind == CmdKind::Spell) {
                gApp.pendingSpell = cb.arg;
                gApp.pendingOrder = 0;
                std::printf("магия: выберите цель (%s)\n", cb.name.c_str());
            } else if (cb.kind == CmdKind::Harvest) {
                if (!ordersAllowed()) { std::printf("миссия окончена\n"); return; }
                const bool mine = (cb.arg != 0);
                int okH = 0;
                for (int id : gApp.selection)
                    if (br::orderHarvest(sim_, content_, id, mine)) ++okH;
                std::printf("%s: приказ получили %d\n", mine ? "шахта" : "лес", okH);
                gApp.cmdPage = 0;
            } else if (cb.kind == CmdKind::Build) {
                buildPreview_.type = cb.arg;
                buildPreview_.size = 2;
                for (const br::BuildingInfo& bi : content_.rules.buildings)
                    if (bi.id == cb.arg) buildPreview_.size = bi.size;
                std::printf("команда: строим %s (ЛКМ — место, ПКМ — отмена)\n",
                            cb.name.c_str());
            } else if (cb.kind == CmdKind::Research) {
                if (!ordersAllowed()) { std::printf("миссия окончена\n"); return; }
                if (cb.researchLevel > 0) {
                    const int current =
                        br::researchLevel(sim_, playerSide_, cb.arg);
                    if (current + 1 != cb.researchLevel) {
                        std::printf("команда: сначала предыдущий уровень\n");
                        continue;
                    }
                }
                std::string why;
                if (br::requestResearch(sim_, content_, playerSide_, cb.arg, &why))
                    std::printf("команда: исследование %s запущено\n",
                                cb.name.c_str());
                else
                    std::printf("команда: нельзя: %s\n", why.c_str());
            } else if (cb.kind == CmdKind::Hire) {
                if (!ordersAllowed()) { std::printf("миссия окончена\n"); return; }
                // ЛКМ +1, Shift+ЛКМ +5 (не больше девяти в очереди).
                const bool shift =
                    (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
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
            gApp.commandClick = true;
            return;   // кнопка обработана, другие не проверяем
        }

        // Нажали кнопку меню — не проверяем клик по карте и зданиям.
        if (gApp.commandClick) return;

        // Рамка начинается в любой точке карты, независимо от проходимости
        // и от того, стоит ли под курсором здание. Здание выбирается уже
        // на отпускании, если протяжки не было.
        boxBegin(ev.button.x, ev.button.y);
    } else if (ev.button.button == keyCfg_.mouseOrder && !gApp.selection.empty() &&
               ordersAllowed()) {
        // Лес и шахта распознаются через core/sim, а не магическими числами.
        const bool forest = br::isForestTile(content_, map_, cx, cy);
        int bcx = cx;
        int bcy = cy;
        const bool centerHit = br::buildingCenterAt(map_, cx, cy, &bcx, &bcy);
        const bool mineHit = centerHit && br::isMineTile(content_, map_, bcx, bcy);
        // ПКМ рабочим по своему повреждённому зданию — ремонт.
        if (centerHit && !mineHit) {
            const br::BuildingState* own = nullptr;
            for (const br::BuildingState& b : sim_.buildings)
                if (b.alive && b.cx == bcx && b.cy == bcy) own = &b;
            if (own && own->owner == playerSide_) {
                const br::BuildingInfo* bi = rules_.building(own->type);
                if (bi && own->hp < bi->health) {
                    int started = 0;
                    for (int id : gApp.selection)
                        if (br::orderRepair(sim_, content_, id, own->id))
                            ++started;
                    if (started > 0) {
                        std::printf("ремонт: %d рабочий(их) чинят %s\n",
                                    started, bi->name.c_str());
                        return;
                    }
                }
            }
        }
        if (forest || mineHit) {
            int started = 0;
            for (int id : gApp.selection)
                if (br::orderHarvestAt(sim_, content_, id, cx, cy, mineHit)) ++started;
            if (started > 0) {
                const int tx = mineHit ? bcx : cx;
                const int ty = mineHit ? bcy : cy;
                std::printf("%s: %d рабочий(их) на (%d,%d)\n",
                            mineHit ? "шахта" : "лес", started, tx, ty);
                return;
            }
        }

        const int foeId = unitUnderCursor(ev.button.x, ev.button.y, cam_, map_,
                                          sim_, enemySide_);
        const int corpseId =
            corpseUnderCursor(ev.button.x, ev.button.y, cam_, map_, sim_);
        if (foeId < 0 && corpseId >= 0) {
            int ok = 0;
            for (int id : gApp.selection)
                if (br::orderRaise(sim_, id, corpseId)) ++ok;
            if (ok > 0)
                std::printf("приказ: %d маг(ов) оживляют труп %d\n", ok, corpseId);
            else
                std::printf("приказ: некому оживлять\n");
        } else if (foeId >= 0) {
            int ok = 0;
            for (int id : gApp.selection)
                if (br::orderAttack(sim_, id, foeId)) ++ok;
            std::printf("приказ: %d юнит(ов) атакуют %d\n", ok, foeId);
        } else if (gApp.selection.size() == 1) {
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

    if (gApp.buildingClick || gApp.commandClick) {
        gApp.buildingClick = false;
        gApp.commandClick = false;
        gApp.boxActive = false;
        gApp.boxDragging = false;
        return;
    }

    if (gApp.boxActive && gApp.boxDragging) {
        const int count = selectInBox(sim_, cam_, map_, playerSide_, gApp.selection);
        std::printf("рамка: выделено %d\n", count);
    } else {
        // Клик без протяжки: сначала здание под курсором, иначе юнит.
        int cx = 0;
        int cy = 0;
        screenToCell(ev.button.x, ev.button.y, cam_, map_, cx, cy);
        int bcx = 0;
        int bcy = 0;
        int hitBuilding = -1;
        if (br::buildingCenterAt(map_, cx, cy, &bcx, &bcy)) {
            for (const br::BuildingState& b : sim_.buildings)
                if (b.alive && b.cx == bcx && b.cy == bcy) hitBuilding = b.id;
        }
        const int id = unitUnderCursor(ev.button.x, ev.button.y, cam_, map_,
                                       sim_, playerSide_);
        if (id >= 0) {
            // Юнит важнее здания: иначе крестьянин, стоящий у стены дома,
            // выбирал бы дом и его нельзя было бы сдвинуть с места.
            gApp.selectedBuilding = -1;
            gApp.selection.clear();
            gApp.pendingOrder = 0;
            gApp.cmdPage = 0;
            gApp.selection.push_back(id);
            std::printf("выделен юнит %d\n", id);
        } else if (hitBuilding >= 0) {
            gApp.selectedBuilding = hitBuilding;
            gApp.selection.clear();
            gApp.pendingOrder = 0;
            gApp.cmdPage = 0;
            buildPreview_ = BuildPreview{};   // выбор здания отменяет стройку
            const br::BuildingState* hb = nullptr;
            for (const br::BuildingState& b : sim_.buildings)
                if (b.id == hitBuilding) hb = &b;
            const br::BuildingInfo* bi = hb ? rules_.building(hb->type) : nullptr;
            std::printf("выбрано здание: %s\n", bi ? bi->name.c_str() : "?");
        } else {
            gApp.selectedBuilding = -1;
            gApp.selection.clear();
            gApp.pendingOrder = 0;
            gApp.cmdPage = 0;
            std::printf("выделение снято\n");
        }
    }
    gApp.boxActive = false;
    gApp.boxDragging = false;
}

void GameSession::handleKeyDown(const SDL_Event& ev, bool& running) {
    // Группы и модификатор — из keys.json (см. game/keys.h).
    int groupIndex = -1;
    for (int i = 0; i < 9 && groupIndex < 0; ++i)
        if (keyCfg_.groupSlots[i].matches(ev.key.scancode)) groupIndex = i;
    const bool ctrl = (ev.key.mod & keyCfg_.groupModifier) != 0;

    // Найм в казарме: только без Ctrl, только по своему зданию и только пока
    // миссия идёт. Иначе цифра работает как выбор группы.
    if (groupIndex >= 0 && groupIndex < 3 && !ctrl && gApp.selectedBuilding >= 0 &&
        ordersAllowed()) {
        const br::BuildingState* b = nullptr;
        for (const br::BuildingState& x : sim_.buildings)
            if (x.id == gApp.selectedBuilding) b = &x;
        if (b && b->alive && b->owner == playerSide_) {
            const br::BuildingInfo* bi = rules_.building(b->type);
            // Юниты берутся из данных здания (produces), а не из списка
            // констант: у кунгов другие типы.
            if (bi && bi->menu == br::BuildingMenu::Hire &&
                groupIndex < int(bi->produces.size())) {
                const int unitType = bi->produces[std::size_t(groupIndex)];
                std::string why;
                const bool ok = br::orderProduce(sim_, content_,
                                                 gApp.selectedBuilding, unitType,
                                                 &why);
                std::printf(ok ? "найм: готовим юнита\n" : "найм: нельзя: %s\n",
                            ok ? "" : why.c_str());
                return;
            }
        }
        // Не казарма — проваливаемся к переключению группы ниже.
    }

    if (groupIndex >= 0) {
        if (ctrl) {
            const int n = assignGroup(groupIndex, sim_, gApp.selection);
            std::printf("группа %d: записано %d\n", groupIndex + 1, n);
        } else {
            gApp.selection = selectGroup(groupIndex, sim_);
            gApp.cmdPage = 0;
            std::printf("группа %d: выбрано %zu\n", groupIndex + 1,
                        gApp.selection.size());
        }
        return;
    }

    const SDL_Scancode sc = ev.key.scancode;
    if (keyCfg_.quit.matches(sc)) {
        if (gApp.pendingOrder > 0 || gApp.pendingSpell >= 0) {
            gApp.pendingOrder = 0;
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
            pauseMenu_.open();
        }
    } else if (keyCfg_.nextTrack.matches(sc)) {
        if (!trackFiles_.empty() && music_.init()) {
            trackIndex_ = (trackIndex_ + 1) % int(trackFiles_.size());
            music_.playWav(trackFiles_[std::size_t(trackIndex_)]);
            std::printf("музыка: %s\n", music_.currentTrack().c_str());
        }
    } else if (keyCfg_.musicStop.matches(sc)) {
        music_.stop();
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
        int ok = 0;
        for (int id : gApp.selection)
            if (br::orderHarvest(sim_, content_, id, false)) ++ok;
        std::printf("лес: приказ получили %d из %zu\n", ok, gApp.selection.size());
    } else if (keyCfg_.harvestMine.matches(sc)) {
        if (!ordersAllowed()) return;
        int ok = 0;
        for (int id : gApp.selection)
            if (br::orderHarvest(sim_, content_, id, true)) ++ok;
        std::printf("шахта: приказ получили %d из %zu\n", ok, gApp.selection.size());
    } else if (keyCfg_.build.matches(sc)) {
        // Базовое жилище зависит от стороны: у людей hut, у кунгов shack.
        const char* hutKey = (playerSide_ == 0) ? "hut" : "shack";
        const int hutId = findBuildingId(content_.rules, hutKey);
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
        const std::string err =
            br::data::saveGame(sim_, content_, "quicksave.json");
        std::printf(err.empty() ? "сохранено: quicksave.json\n" : "сейв: %s\n",
                    err.c_str());
    } else if (keyCfg_.loadGame.matches(sc)) {
        const std::string err =
            br::data::loadGame(sim_, content_, "quicksave.json");
        if (err.empty()) {
            gApp.selection.clear();
            gApp.selectedBuilding = -1;
            gApp.cmdPage = 0;
            buildPreview_ = BuildPreview{};
            br::updateFog(fog_, sim_, content_.rules, playerSide_);
            centerCameraOnPlayer(cam_, map_, sim_, playerSide_);
            std::printf("загружено: quicksave.json (тик %d)\n", sim_.tick);
        } else {
            std::printf("загрузка: %s\n", err.c_str());
        }
    } else if (keyCfg_.debugMenu.matches(sc)) {
        // Отладочный экран: ресурсы, технологии, юниты, здания.
        br::DebugRequest req;
        if (br::runDebugMenu(ren_, hudFont_, sim_, content_, map_, cam_,
                             playerSide_, req))
            br::updateFog(fog_, sim_, content_.rules, playerSide_);
        // Просьба поставить юнита или здание — переходим в режим установки.
        if (req.spawnType >= 0) {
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
        br::runResearch(ren_, hudFont_, sim_, content_, playerSide_);
    } else if (keyCfg_.zoomIn.matches(sc)) {
        zoomCameraAt(cam_, map_, kWidth / 2.0f, kHeight / 2.0f,
                     SDL_clamp(cam_.zoom + 1, gUi.camera.zoomMin,
                               gUi.camera.zoomMax));
    } else if (keyCfg_.zoomOut.matches(sc)) {
        zoomCameraAt(cam_, map_, kWidth / 2.0f, kHeight / 2.0f,
                     SDL_clamp(cam_.zoom - 1, gUi.camera.zoomMin,
                               gUi.camera.zoomMax));
    }
}
