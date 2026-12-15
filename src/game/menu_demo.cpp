// game/menu_demo — реализация демо-сценариев и фоновой битвы меню.
#include "game/menu_demo.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/corpses.h"
#include "core/map.h"
#include "data/game_content.h"
#include "data/level_json.h"
#include "game/selection.h"
#include "game/state.h"
#include "render/world_view.h"

namespace {

void configureDemoSim(br::SimState& sim, const br::Content& content) {
    sim.aiEnabled = 1;
    sim.ai[0].alert = 1;
    sim.ai[1].alert = 1;
    sim.playerSide = -1;
    // В фоновой битве Idle-юниты не должны крутиться на месте.
    sim.idleLookEnabled = false;
    sim.research[0] = sim.research[1];
    sim.research[0].horse = 0;
    sim.research[1].horse = 0;

    int keepHum = 0;
    int keepKung = 0;
    std::vector<br::UnitState> filteredUnits;
    for (const br::UnitState& u : sim.units) {
        const br::UnitSprite* sp = content.catalog.byId(u.type);
        if (!sp || sp->role == "worker" || sp->role == "siege") continue;
        if (u.type == 17 || u.type == 24 || u.type == 25) continue;
        if (u.owner == 0 && keepHum++ >= 10) continue;
        if (u.owner == 1 && keepKung++ >= 10) continue;
        filteredUnits.push_back(u);
    }
    sim.units = std::move(filteredUnits);
    // Люди в фоновой битве: на 9 клеток ниже и левее, бессмертны и в
    // режиме охраны. После боя возвращаются на свою клетку.
    const int mapW = content.map.width;
    const int mapH = content.map.height;
    for (br::UnitState& u : sim.units) {
        if (u.owner != 0) continue;
        const int cx = std::clamp(u.x / br::kCellUnits - 9, 1,
                                  std::max(1, mapW - 2));
        const int cy = std::clamp(u.y / br::kCellUnits + 9, 1,
                                  std::max(1, mapH - 2));
        u.x = cx * br::kCellUnits + br::kCellUnits / 2;
        u.y = cy * br::kCellUnits + br::kCellUnits / 2;
        u.homeX = cx;
        u.homeY = cy;
        u.invulnTicks = 1000000000;   // демо: люди не умирают
        u.aiRole = br::AiRole::Guard; // не уходят в атаку волной
        u.stance = br::UnitStance::Guard;
        u.guardX = cx;
        u.guardY = cy;
        u.guardReturnTries = 0;
        u.guardWaitTicks = 0;
        u.action = br::UnitAction::Idle;
        u.targetId = -1;
        u.targetBuildingId = -1;
        u.path.clear();
        u.pathIndex = 0;
        u.targetX = -1;
        u.targetY = -1;
        u.timer = 0;
        u.stuckTicks = 0;
        u.attackPhase = 0;
        u.attackTicksLeft = 0;
    }
    sim.rebuildOccupancy();
}

}  // namespace

bool buildTileAtlas(SDL_Renderer* ren, br::TileAtlas& atlas,
                    const br::Content& content) {
    return atlas.build(ren, content.tilesetPath, content.tileRects);
}

void applyDebugOptions(LaunchOptions& o, AppState& app, br::SimState& sim,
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
            br::orderRaise(sim, content, mageId, foeId);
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
        cam.x = 6 * float(br::kTileSide) * float(cam.zoom) - 40.0f;
        cam.y = 5 * float(br::kTileSide) * float(cam.zoom) - 40.0f;
        o.cameraGiven = true;
        std::printf("направления: 0..7 слева направо, тип %d\n", o.dirTest);
    }

    if (o.selectId >= 0) {
        app.selection.clear();
        app.selection.push_back(o.selectId);
    }
    // Отладка: --cmd-page N — открыть страницу кнопок (1 — стройка, 2 — добыча).
    if (o.cmdPage > 0) app.cmdPage = o.cmdPage;
    // Отладка: --select-building N — выбрать здание по id.
    if (o.debugPlace > 0) {
        app.debugPlace = o.debugPlace;
        app.debugPlaceType = o.debugPlace == 1 ? 4 : 8;
    }
    if (o.buildingId >= 0) {
        for (const br::BuildingState& b : sim.buildings)
            std::printf("здание id %d тип %d\n", b.id, b.type);
        app.selectedBuilding = o.buildingId;
    }

    // Отладка: --group-num N записывает выделение в группу N, чтобы номер
    // группы попал в кадр (--shot).
    if (o.groupNum > 0 && !app.selection.empty())
        assignGroup(app, o.groupNum - 1, sim, app.selection);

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
        const br::BuildingInfo* hut = content.rules.buildingByKey("hut");
        int n = 0;
        for (int id : app.selection)
            if (hut && br::orderBuild(sim, content, id, hut->id, o.buildX,
                                      o.buildY))
                ++n;
        std::printf("демо: строить избу получили %d юнит(ов), площадка (%d,%d)\n", n,
                    o.buildX, o.buildY);
    }

    // Отладка: --harvest-demo X,Y — рабочий из выделения добывает клетку.
    if (o.harvestX >= 0 && o.harvestY >= 0) {
        for (int id : app.selection) {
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
    if (o.attackId >= 0 && !app.selection.empty()) {
        if (br::orderAttack(sim, app.selection.front(), o.attackId))
            std::printf("приказ: юнит %d атакует %d\n", app.selection.front(), o.attackId);
        else
            std::printf("приказ: атака %d невозможна\n", o.attackId);
    }
    if (o.orderX >= 0 && o.orderY >= 0 && !app.selection.empty()) {
        const int mover = app.selection.front();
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

MenuDemoBattle::~MenuDemoBattle() {
    unitAtlas_.destroy();
    atlas_.destroy();
}

void MenuDemoBattle::init(SDL_Renderer* ren, const std::string& manifestPath,
                          const br::Content& baseContent,
                          const LaunchOptions& opts) {
    valid_ = false;
    content_ = baseContent;
    const std::string bgPath =
        br::data::levelPath(baseContent.manifest, "human", 13);
    if (!br::data::loadGameContent(manifestPath, bgPath, content_,
                                   opts.modsList)
             .empty()) {
        return;
    }
    if (!buildTileAtlas(ren, atlas_, content_)) return;

    unitAtlas_.build(ren, content_.catalog, "assets/sprites/units");
    sim_ = br::initSim(content_, 1997u);
    configureDemoSim(sim_, content_);
    cam_.zoom = 3;
    cam_.viewW = float(kWidth);
    cam_.viewH = float(kHeight);

    float focusPxX = float(content_.map.width) * 16.0f * 0.5f;
    float focusPxY = float(content_.map.height) * 16.0f * 0.5f;
    bool foundCamp = false;
    for (const br::BuildingState& b : sim_.buildings) {
        if (!b.alive || b.owner != 0) continue;
        const br::BuildingInfo* bi = content_.rules.building(b.type);
        if (bi && (bi->key == "fort" || bi->key == "main")) {
            focusPxX = (float(b.cx) + 0.5f) * 16.0f;
            focusPxY = (float(b.cy) + 0.5f) * 16.0f;
            foundCamp = true;
            if (bi->key == "fort") break;
        }
    }
    if (!foundCamp) {
        for (const br::UnitState& u : sim_.units) {
            if (u.alive && u.owner == 0) {
                focusPxX = float(u.x) / float(br::kSubPixel);
                focusPxY = float(u.y) / float(br::kSubPixel);
                break;
            }
        }
    }

    cam_.x = focusPxX * float(cam_.zoom) - float(kWidth) * 0.5f;
    cam_.y = focusPxY * float(cam_.zoom) - float(kHeight) * 0.5f +
             1.0f * 16.0f * float(cam_.zoom);
    const float maxCamX =
        std::max(0.0f, float(content_.map.width) * 16.0f *
                           float(cam_.zoom) - float(kWidth));
    const float maxCamY =
        std::max(0.0f, float(content_.map.height) * 16.0f *
                           float(cam_.zoom) - float(kHeight));
    cam_.x = SDL_clamp(cam_.x, 0.0f, maxCamX);
    cam_.y = SDL_clamp(cam_.y, 0.0f, maxCamY);
    // Кадр главного меню сдвинут вправо на 13 клеток и вверх на 2:
    // люди после смещения остаются в кадре, а фон показывает другой
    // участок карты.
    cam_.x = SDL_clamp(cam_.x + 13.0f * 16.0f * float(cam_.zoom),
                       0.0f, maxCamX);
    cam_.y = SDL_clamp(cam_.y - 2.0f * 16.0f * float(cam_.zoom),
                       0.0f, maxCamY);

    if (!br::initFog(fog_, content_.map.width, content_.map.height)) {
        std::printf("демо: размер карты вне 0..%d\n", br::kMaxMapDim);
        valid_ = false;
        return;
    }
    lastStepMs_ = SDL_GetTicks();
    accumMs_ = 0.0;
    valid_ = sim_.valid;
}

void MenuDemoBattle::updateAndDraw(SDL_Renderer* ren,
                                   const br::GameSettings& settings,
                                   br::CorpseAtlas* corpses,
                                   br::EffectAtlas* effects) {
    if (!valid_) return;
    const Uint64 nowMs = SDL_GetTicks();
    const double dtMs = double(nowMs - lastStepMs_);
    lastStepMs_ = nowMs;

    const double speed =
        br::gameSpeedFactor(std::max(1, settings.gameSpeed));
    accumMs_ += std::min(dtMs, 500.0) * speed;

    constexpr double kBaseStepMs = 20.0;
    while (accumMs_ >= kBaseStepMs) {
        accumMs_ -= kBaseStepMs;
        for (br::BuildingState& b : sim_.buildings)
            if (b.alive && b.hp < 150) b.hp = 150;
        br::stepSim(sim_, content_);
        br::applyNewBuildings(sim_, content_);
        br::applyDestroyedBuildings(sim_, content_);
        br::applyFelledTrees(sim_, content_);
        br::applyRazedWalls(sim_, content_);
        if (sim_.outcome != br::MissionOutcome::None) {
            sim_ = br::initSim(content_, sim_.rng + 1u);
            configureDemoSim(sim_, content_);
        }
    }
    const int waterPhase = (sim_.tick / 12) % br::kWaterPhases;
    drawScene(ren, atlas_, unitAtlas_, content_.catalog, content_.map, sim_, {},
              cam_, waterPhase, sim_.tick, content_.rules,
              corpses, content_.corpses, &fog_,
              false, content_.buildings, content_.buildingMask,
              content_.buildingFrames, nullptr,
              effects, &content_.effects,
              nullptr, -1, true, true, false);
}