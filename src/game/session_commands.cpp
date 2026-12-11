// game/session_commands — команды HUD и сохранения сессии.
#include "game/session.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/units.h"
#include "data/level_json.h"
#include "data/savegame.h"
#include "ui/menu.h"

int GameSession::resolveAutoTrackIndex(int fsMus) const {
    return br::resolveAutoTrackIndex(trackCatalog_, fsMus);
}

void GameSession::releaseUnselectedMoveOnly() {
    for (br::UnitState& u : sim_.units) {
        if (!u.alive || u.owner != playerSide_ ||
            u.stance != br::UnitStance::MoveOnly)
            continue;
        const bool selected =
            std::find(app_.selection.begin(), app_.selection.end(), u.id) !=
            app_.selection.end();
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
        if (cb.kind == CmdKind::Cancel && app_.selectedBuilding >= 0) {
            const br::BuildingState* b =
                sim_.findBuilding(app_.selectedBuilding);
            if (b && b->buildProgress > 0) {
                if (br::cancelBuildingConstruction(
                        sim_, content_, app_.selectedBuilding)) {
                    br::applyDestroyedBuildings(sim_, content_);
                    app_.selectedBuilding = -1;
                    app_.cmdPage = 0;
                    return true;
                }
            }
            if (b && b->buildProgress <= 0 && b->produceType >= 0) {
                std::string why;
                br::cancelProduceOrder(sim_, content_, app_.selectedBuilding,
                                       &why);
                return true;
            }
            if (cb.arg >= 0 &&
                br::cancelResearch(sim_, content_, playerSide_, cb.arg))
                return true;
        }
        app_.cmdPage = 0;
        app_.selectedBuilding = -1;
        buildPreview_ = BuildPreview{};
        std::printf("меню: отмена\n");
    } else if (cb.kind == CmdKind::BuildMenu) {
        app_.cmdPage = 1;
        std::printf("меню: что строить\n");
    } else if (cb.kind == CmdKind::HarvestMenu) {
        app_.cmdPage = 2;
        std::printf("меню: что добывать\n");
    } else if (cb.kind == CmdKind::Page) {
        app_.cmdPage = cb.page != 0 ? cb.page : cb.arg;
        std::printf("меню: страница %d\n", app_.cmdPage);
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
        if (!ordersAllowed()) return true;
        app_.pendingPath = true;
        app_.pendingWall = false;
        app_.pendingOrder = 0;
        app_.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("дорога: укажите клетку (ЛКМ — строить, ПКМ — отмена)\n");
    } else if (cb.kind == CmdKind::Wall) {
        if (!ordersAllowed()) return true;
        app_.pendingWall = true;
        app_.pendingPath = false;
        app_.pendingOrder = 0;
        app_.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        std::printf("частокол: укажите клетку (ЛКМ — строить, ПКМ — отмена)\n");
    } else if (cb.kind == CmdKind::Move) {
        if (!ordersAllowed()) return true;
        bool anyMove = false;
        for (int id : app_.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_ &&
                u->stance == br::UnitStance::MoveOnly)
                anyMove = true;
        }
        for (int id : app_.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (!u || !u->alive || u->owner != playerSide_) continue;
            u->stance = anyMove ? br::UnitStance::Normal
                                : br::UnitStance::MoveOnly;
            u->revertMoveOnlyOnArrive = false;
        }
        app_.pendingOrder = anyMove ? 0 : 1;
        app_.pendingSpell = -1;
        // Режимы дороги/частокола — тоже незавершённый ввод: иначе
        // следующий ЛКМ строил бы дорогу вместо приказа «идти».
        app_.pendingPath = false;
        app_.pendingWall = false;
        buildPreview_ = BuildPreview{};
        std::printf(anyMove ? "идти: режим выключен\n"
                            : "идти: выберите точку\n");
    } else if (cb.kind == CmdKind::Repair) {
        if (!ordersAllowed()) return true;
        app_.pendingOrder = 3;
        app_.pendingSpell = -1;
        app_.pendingPath = false;
        app_.pendingWall = false;
        buildPreview_ = BuildPreview{};
        std::printf("ремонт: выберите своё повреждённое здание\n");
    } else if (cb.kind == CmdKind::Attack) {
        if (!ordersAllowed()) return true;
        for (int id : app_.selection) {
            br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_) {
                u->stance = br::UnitStance::Normal;
                u->revertMoveOnlyOnArrive = false;
            }
        }
        app_.pendingOrder = 2;
        app_.pendingSpell = -1;
        app_.pendingPath = false;
        app_.pendingWall = false;
        buildPreview_ = BuildPreview{};
        std::printf("атака: выберите цель\n");
    } else if (cb.kind == CmdKind::Stop) {
        if (!ordersAllowed()) return true;
        for (int id : app_.selection) br::orderStop(sim_, id);
        std::printf("стой: приказ отдан\n");
    } else if (cb.kind == CmdKind::Shield) {
        std::printf("щит: пассивная защита, уровень — в исследованиях\n");
    } else if (cb.kind == CmdKind::Hold) {
        if (!ordersAllowed()) return true;
        bool anyHold = false;
        for (int id : app_.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (u && u->alive && u->owner == playerSide_ &&
                u->stance == br::UnitStance::Hold)
                anyHold = true;
        }
        for (int id : app_.selection) {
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
        if (!ordersAllowed()) return true;
        app_.pendingSpell = cb.arg;
        app_.pendingOrder = 0;
        app_.pendingPath = false;
        app_.pendingWall = false;
        buildPreview_ = BuildPreview{};
        std::printf("магия: выберите цель (%s)\n", cb.name.c_str());
    } else if (cb.kind == CmdKind::Harvest) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        const bool mine = (cb.arg != 0);
        const br::FogState* activeFog = fogEnabled_ ? &fog_ : nullptr;
        const int okH = br::orderGroupHarvest(
            sim_, content_, app_.selection, mine, activeFog);
        std::printf("%s: приказ получили %d\n", mine ? "шахта" : "лес", okH);
        app_.cmdPage = 0;
    } else if (cb.kind == CmdKind::Deliver) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        for (int id : app_.selection)
            br::orderDeliverCargo(sim_, content_, id);
        app_.cmdPage = 0;
    } else if (cb.kind == CmdKind::DropCargo) {
        if (!ordersAllowed()) {
            std::printf("миссия окончена\n");
            return true;
        }
        for (int id : app_.selection) br::dropCargo(sim_, id);
        app_.cmdPage = 0;
    } else if (cb.kind == CmdKind::Build) {
        if (!ordersAllowed()) return true;
        app_.pendingOrder = 0;
        app_.pendingSpell = -1;
        app_.pendingPath = false;
        app_.pendingWall = false;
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
            if (!br::orderProduce(sim_, content_, app_.selectedBuilding,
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


void GameSession::quickSave() {
    std::string usedPath;
    const std::string err =
        br::data::quickSaveRotate(sim_, content_, &fog_, app_.groups,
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
        br::data::quickLoadLatest(sim_, content_, &fog_, app_.groups,
                                  &usedPath);
    if (err.empty()) {
        applyLoadedState(oldTileset, usedPath);
    } else {
        showStatusBanner("Ошибка загрузки: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
        std::printf("загрузка: %s\n", err.c_str());
    }
}
void GameSession::applyLoadedState(const std::string& oldTileset,
                                   const std::string& label) {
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
    br::applyNewBuildings(sim_, content_);
    br::applyDestroyedBuildings(sim_, content_);
    br::applyFelledTrees(sim_, content_);
    br::applyBuiltTiles(sim_, content_);
    br::applyRazedWalls(sim_, content_);
    sim_.rebuildOccupancy();
    playerSide_ = sim_.playerSide;
    enemySide_ = 1 - playerSide_;
    endShown_ = false;
    app_.selection.clear();
    app_.selectedBuilding = -1;
    app_.cmdPage = 0;
    app_.pendingOrder = 0;
    app_.pendingPath = false;
    app_.pendingWall = false;
    app_.pendingSpell = -1;
    app_.boxActive = false;
    app_.boxDragging = false;
    app_.buildingClick = false;
    app_.commandClick = false;
    // Зажатая кнопка после загрузки уже не считается нажатой: иначе камера
    // продолжала бы ехать за курсором без нажатой кнопки.
    panning_ = false;
    minimapDrag_ = false;
    app_.debugPlace = 0;
    app_.debugPlaceType = -1;
    lastClickUnitId_ = -1;
    if (content_.levelFile.fromJson && content_.levelFile.number > 0) {
        opts_.mapPath = br::data::levelPath(
            content_.manifest, content_.levelFile.campaign,
            content_.levelFile.number);
    }
    buildPreview_ = BuildPreview{};
    syncGameCameraViewport(cam_, kWidth, kHeight);
    centerCameraOnPlayer(cam_, map_, sim_, playerSide_);
    if (!opts_.noMusic && settings_.musicMode == 0 && !trackFiles_.empty() &&
        music_.init()) {
        const int idx =
            resolveAutoTrackIndex(content_.levelFile.music);
        trackIndex_ = idx;
        const bool loopSingle =
            !settings_.musicAutoNext && settings_.musicLoop;
        music_.playWav(trackFiles_[std::size_t(idx)], loopSingle);
    }
    showStatusBanner("Загружено (" + label + ")",
                     SDL_Color{140, 245, 140, 255}, 2500);
    std::printf("загружено: %s (тик %d)\n", label.c_str(), sim_.tick);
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
        br::data::saveGame(sim_, content_, target, &fog_, app_.groups);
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
        br::data::loadGame(sim_, content_, target, &fog_, app_.groups);
    if (err.empty()) {
        applyLoadedState(oldTileset, target);
    } else {
        showStatusBanner("Ошибка загрузки: " + err,
                         SDL_Color{255, 120, 120, 255}, 3000);
    }
}
