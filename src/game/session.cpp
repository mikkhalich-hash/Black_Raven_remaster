// game/session — интерактивная сессия: реализация.
//
// Подробное описание — в game/session.h.
//
// Зависимости: core (sim, group, keys, units), game/selection, ui/hud,
// render/world_view.
#include "game/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/assets.h"
#include "core/file_io.h"
#include "core/units.h"
#include "data/level_json.h"
#include "game/selection.h"
#include "ui/cursors.h"
#include "ui/hud_minimap.h"
#include "ui/menu.h"

namespace {

// Шаг симуляции: 50 тиков в секунду.
constexpr double kStep = 1.0 / 50.0;

// Кадр держим ~16 мс (60 Гц).
constexpr double kFrameMs = 16.0;

}  // namespace

void GameSession::updateCursor() {
    br::CursorKind want = br::CursorKind::Default;
    float mx = 0.0f;
    float my = 0.0f;
    const bool inOverlay =
        pauseMenu_.visible() || endMenu_.visible() || briefingVisible_ ||
        helpVisible_;
    if (!inOverlay && cursorRenderPos(mx, my)) {
        const SDL_FRect vp = gameViewportRect(kWidth, kHeight);
        const SDL_FRect resBar = resourcesBarRect(hud_);
        const bool overUi =
            mx >= vp.w || my >= vp.h ||
            (resBar.w > 0.0f && mx >= resBar.x && mx <= resBar.x + resBar.w &&
             my >= resBar.y && my <= resBar.y + resBar.h) ||
            minimapContains(gUi.minimap, kWidth, kHeight, mx, my);
        if (!overUi) {
        const HoverTarget hover = findHoverTargetAt(mx, my);
        bool hasOwnSelection = false;
        bool hasWorker = false;
        bool hasCombat = false;
        bool hasMoveOnly = false;
        for (int id : app_.selection) {
            const br::UnitState* u = sim_.findUnit(id);
            if (!u || !u->alive || u->owner != playerSide_) continue;
            hasOwnSelection = true;
            if (u->stance == br::UnitStance::MoveOnly) hasMoveOnly = true;
            const br::UnitSprite* sp = catalog_.byId(u->type);
            if (sp && sp->role == "worker")
                hasWorker = true;
            else
                hasCombat = true;
        }

        if (app_.pendingSpell >= 0) {
            want = hover.valid ? br::CursorKind::Spell : br::CursorKind::Invalid;
        } else if (app_.pendingOrder == 2) {
            want = hover.valid ? br::CursorKind::Attack : br::CursorKind::Invalid;
        } else if (app_.pendingOrder == 3) {
            bool canRepair = false;
            if (hover.buildingId >= 0) {
                const br::BuildingState* b =
                    sim_.findBuilding(hover.buildingId);
                if (b && b->alive && b->owner == playerSide_) {
                    const br::BuildingInfo* bi =
                        content_.rules.building(b->type);
                    if (b->buildProgress > 0 ||
                        (bi && bi->health > 0 && b->hp < bi->health))
                        canRepair = true;
                }
            }
            want = canRepair ? br::CursorKind::Repair : br::CursorKind::Invalid;
        } else if (hover.valid) {
            const bool enemyUnit =
                (hover.unitId >= 0 && hover.owner != playerSide_ &&
                 hover.owner != 2);
            const bool enemyBuilding =
                (hover.buildingId >= 0 && hover.owner != playerSide_ &&
                 hover.owner != 2);
            if (hasOwnSelection && (hasCombat || hasWorker) &&
                (enemyUnit || enemyBuilding)) {
                want = br::CursorKind::Attack;
            } else if (hasWorker &&
                       (br::isForestTile(content_, map_, hover.cellX,
                                         hover.cellY) ||
                        hover.isMine ||
                        br::isMineTile(content_, map_, hover.cellX,
                                       hover.cellY))) {
                want = br::CursorKind::Harvest;
            } else if (hasWorker && hover.buildingId >= 0 &&
                       hover.owner == playerSide_) {
                const br::BuildingState* b =
                    sim_.findBuilding(hover.buildingId);
                const br::BuildingInfo* bi =
                    b ? content_.rules.building(b->type) : nullptr;
                if (b && b->alive &&
                    (b->buildProgress > 0 ||
                     (bi && bi->health > 0 && b->hp < bi->health)))
                    want = br::CursorKind::Repair;
                else
                    want = br::CursorKind::Select;
            } else if (app_.pendingOrder == 1 || hasMoveOnly) {
                want = br::CursorKind::Move;
            } else if ((hover.unitId >= 0 || hover.buildingId >= 0) &&
                       hover.owner == playerSide_) {
                want = br::CursorKind::Select;
            }
        }
    }
}

    br::setCursor(want);
}
void GameSession::showStatusBanner(const std::string& text, SDL_Color color,
                                   Uint64 durationMs, bool right) {
    statusBannerText_ = text;
    statusBannerColor_ = color;
    statusBannerUntilMs_ = SDL_GetTicks() + durationMs;
    statusBannerRight_ = right;
}

GameSession::GameSession(SDL_Renderer* ren, br::TileAtlas& atlas,
                         br::UnitAtlas& unitAtlas, br::CorpseAtlas& corpses,
                         bool corpseOk, br::EffectAtlas& effectAtlas,
                         br::FontAtlas& hudFont, bool hudFontOk,
                         br::SimState& sim, br::Content& content, br::MapData& map,
                         br::Rules& rules, br::UnitCatalog& catalog, Camera& cam,
                         br::FogState& fog, BuildPreview& buildPreview,
                         br::MusicPlayer& music,
                         std::vector<std::string>& trackFiles, int& trackIndex,
                         const std::vector<br::MusicTrackInfo>& trackCatalog,
                         int playerSide, int enemySide,
                         br::GameSettings& settings, LaunchOptions& opts,
                         HudState& hud, AppState initialApp)
    : ren_(ren),
      atlas_(atlas),
      unitAtlas_(unitAtlas),
      corpses_(corpses),
      effectAtlas_(effectAtlas),
      corpseOk_(corpseOk),
      hudFont_(hudFont),
      hudFontOk_(hudFontOk),
      sim_(sim),
      content_(content),
      map_(map),
      rules_(rules),
      catalog_(catalog),
      cam_(cam),
      fog_(fog),
      buildPreview_(buildPreview),
      music_(music),
      trackFiles_(trackFiles),
      trackIndex_(trackIndex),
      trackCatalog_(trackCatalog),
      playerSide_(playerSide),
      enemySide_(enemySide),
      opts_(opts),
      hud_(hud),
      app_(initialApp),
      settings_(settings),
      fogEnabled_(opts.showFog && !opts.noFog) {
    syncGameCameraViewport(cam_, kWidth, kHeight);
}

void GameSession::applyFogMode_() {
    if (!fogEnabled_ || settings_.fogOfWar) return;
    // Опция «Туман войны: Выкл»: неизвестные клетки остаются чёрными,
    // но однажды разведанные считаются видимыми без текущего обзора.
    br::fogUseExploredAsVisible(fog_);
}

void GameSession::refreshFog_() {
    br::updateFog(fog_, sim_, content_, playerSide_);
    // Дальнее/чёрное зрение раскрывает область поверх обычного обзора.
    if (sim_.revealTicks > 0 && sim_.revealX >= 0)
        br::fogReveal(fog_, sim_.revealX, sim_.revealY, sim_.revealRadius);
    applyFogMode_();
}

int GameSession::run() {

    // Клавиши: из assets/data/keys.json; при ошибке — встроенные значения.
    keyCfg_ = br::defaultKeys();
    {
        std::vector<std::string> keyWarnings;
        std::string keysPath = br::resolveAsset(content_.manifest, "keys");
        if (keysPath.empty())
            keysPath =
                br::resolveRelativeAsset(content_.manifest, "data/keys.json");
        const std::string kerr =
            br::loadKeys(keysPath, keyCfg_, &keyWarnings);
        if (!kerr.empty())
            std::printf("клавиши: %s (значения по умолчанию)\n", kerr.c_str());
        for (const std::string& w : keyWarnings)
            std::printf("клавиши: %s\n", w.c_str());
    }
    br::applyCustomCommandKeys(keyCfg_, settings_.commandKeys);
    br::applyCustomControlKeys(keyCfg_, settings_.cameraKeys,
                               settings_.mouseSelect, settings_.mouseOrder);
    br::setCursor(br::CursorKind::Default);

    // Звук боя: короткие эффекты из sounds.json.
    if (sound_.init(8)) {
        if (!sound_.load(content_.sounds))
            std::printf("звук эффектов: WAV не загружены\n");
        sound_.setVolume(settings_.soundVolume);
    }

    briefingVisible_ = !content_.mission.briefingLines.empty();
    briefingScrollY_ = 0.0f;
    briefingMaxScroll_ = 0.0f;
    accumulator_ = 0.0;
    lastCounter_ = SDL_GetPerformanceCounter();
    kFreq_ = double(SDL_GetPerformanceFrequency());
    frames_ = 0;

    bool running = true;
    while (running) {
        const std::uint64_t frameStart = SDL_GetPerformanceCounter();
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            else handleEvent(ev, running);
        }

        update();
        if (finalVictoryRequested_) break;
        updateCursor();
        render();

        SDL_RenderPresent(ren_);
        ++frames_;

        // Держим кадр ~16 мс, вычитая время, потраченное на сам кадр.
        const double elapsedMs =
            double(SDL_GetPerformanceCounter() - frameStart) / kFreq_ * 1000.0;
        if (elapsedMs < kFrameMs) SDL_Delay(Uint32(kFrameMs - elapsedMs));
    }
    std::printf("кадров отрисовано: %llu\n",
                static_cast<unsigned long long>(frames_));
    sound_.shutdown();
    br::setCursor(br::CursorKind::Default);
    // Финал: 1 — путь «в главное меню», main.cpp после возврата запускает
    // титры и обновляет прогресс.
    if (finalVictoryRequested_) return 1;
    // 3 — следующая миссия, 2 — начать заново, 1 — в главное меню, 0 — выйти.
    if (nextMissionRequested_) return 3;
    if (restartRequested_) return 2;
    return exitToMenu_ ? 1 : 0;
}

void GameSession::update() {
    const std::uint64_t now = SDL_GetPerformanceCounter();
    const double dtSec = double(now - lastCounter_) / kFreq_;
    lastCounter_ = now;

    releaseUnselectedMoveOnly();

    // Автопереход к следующему треку по завершении текущей мелодии.
    if (settings_.musicAutoNext && settings_.musicMode != 2 &&
        !trackFiles_.empty() && music_.pollFinished()) {
        const int n = int(trackFiles_.size());
        const int cur = (trackIndex_ >= 0) ? (trackIndex_ % n) : 0;
        const bool atPlaylistEnd = (!settings_.musicShuffle && cur + 1 >= n);
        if (atPlaylistEnd && !settings_.musicLoop) {
            music_.stop();
        } else {
            int next = (cur + 1) % n;
            if (settings_.musicShuffle && n > 1) {
                int r = int(SDL_GetPerformanceCounter() % std::uint64_t(n - 1));
                next = (r >= cur) ? (r + 1) : r;
            }
            trackIndex_ = next;
            if (settings_.musicMode == 1) {
                settings_.musicTrack = next;
                br::saveSettings("settings.json", settings_);
            }
            if (music_.init() &&
                music_.playWav(trackFiles_[std::size_t(next)], false)) {
                const std::string title =
                    (next >= 0 && std::size_t(next) < trackCatalog_.size())
                        ? trackCatalog_[std::size_t(next)].title
                        : music_.currentTrack();
                showStatusBanner(
                    "Музыка: " + std::to_string(next + 1) + ". " + title,
                    SDL_Color{255, 235, 130, 255}, 2500);
                std::printf("музыка (автопереход): %s\n", title.c_str());
            }
        }
    }

    if (pauseMenu_.visible() || endMenu_.visible() || briefingVisible_ ||
        helpVisible_) {
        accumulator_ = 0.0;
        return;
    }

    // Прокрутка удерживаемыми клавишами.
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const float step = 6.0f * float(cam_.zoom);
    if (keyCfg_.camLeft.anyDown(keys)) cam_.x -= step;
    if (keyCfg_.camRight.anyDown(keys)) cam_.x += step;
    if (keyCfg_.camUp.anyDown(keys)) cam_.y -= step;
    if (keyCfg_.camDown.anyDown(keys)) cam_.y += step;

    // Прокрутка у края окна (Edge Scrolling). Работает только когда мышь
    // действительно в окне: SDL_GetMouseFocus() == nullptr в headless-режиме.
    if (gUi.camera.edgeScroll && !panning_) {
        float mx = 0.0f;
        float my = 0.0f;
        if (cursorRenderPos(mx, my)) {
            const float margin = float(std::max(1, gUi.camera.edgeMargin));
            const float speed = gUi.camera.edgeSpeed * float(cam_.zoom);
            if (mx < margin) cam_.x -= speed * (1.0f - mx / margin);
            if (mx > float(kWidth) - margin)
                cam_.x += speed * (1.0f - (float(kWidth) - mx) / margin);
            if (my < margin) cam_.y -= speed * (1.0f - my / margin);
            if (my > float(kHeight) - margin)
                cam_.y += speed * (1.0f - (float(kHeight) - my) / margin);
        }
    }
    clampCamera(cam_, map_);

    // Симуляция: фиксированный шаг, независимо от частоты кадров.
    // Калибровка шкалы: 100 % соответствуют прежним 50 % темпа.
    const double speed = br::gameSpeedFactor(settings_.gameSpeed);
    accumulator_ += dtSec * speed;
    if (accumulator_ > 0.5) accumulator_ = 0.5;   // защита от рывка
    bool stepped = false;
    while (accumulator_ >= kStep) {
        // Настройки поведения крестьян применяются к симуляции каждый шаг:
        // экран настроек меняет их на лету, без перезапуска миссии.
        sim_.peasantMineSearch = settings_.peasantMineSearch;
        sim_.mageBehavior = settings_.mageBehavior;
        sim_.peasantWaitTicks = settings_.peasantWaitTicks;
        sim_.peasantPassWaiting = settings_.peasantPassWaiting;
        sim_.peasantAutoRepair = settings_.peasantAutoRepair;
        sim_.peasantRepairRadius = settings_.peasantRepairRadius;
        sim_.peasantAutoWood = settings_.peasantAutoWood;
        sim_.peasantWoodRadius = settings_.peasantWoodRadius;
        sim_.attackerLimitAutoChase = settings_.attackerLimitAutoChase;
        sim_.autoAttackBuildings = settings_.autoAttackBuildings;
        sim_.attackerAutoChaseLimit = settings_.attackerAutoChaseLimit;
        sim_.groupAllowDetour = settings_.groupAllowDetour;
        sim_.groupMaxDetour = settings_.groupMaxDetour;
        sim_.groupWaitTicks = settings_.groupWaitTicks;
        sim_.siegeBehavior = settings_.siegeBehavior;
        sim_.siegeRepositionLimit = settings_.siegeRepositionLimit;
        br::stepSim(sim_, content_, &fog_);
        for (int sid : sim_.soundEvents) sound_.play(sid);
        br::applyNewBuildings(sim_, content_);
        br::applyDestroyedBuildings(sim_, content_);
        br::applyFelledTrees(sim_, content_);
        br::applyBuiltTiles(sim_, content_);
        br::applyRazedWalls(sim_, content_);
        for (const std::string& ev : sim_.events) {
            std::printf("%s\n", ev.c_str());
            // Телеметрия ИИ остаётся только в консоли; игровые события
            // показываем баннером.
            if (ev.rfind("ИИ:", 0) != 0)
                showStatusBanner(ev, SDL_Color{255, 235, 130, 255}, 3000);
        }
        sim_.events.clear();
        accumulator_ -= kStep;
        stepped = true;
    }
    // Туман пересчитываем один раз за кадр, даже если тиков было несколько.
    if (stepped) {
        // Погибшие юниты не должны оставаться в текущем выделении:
        // иначе ПКМ-приказы проверяют мёртвый «главный» id и молча
        // игнорируются, а HUD уже показывает только живых.
        pruneDeadSelection(app_, sim_);
        if (app_.selectedBuilding >= 0) {
            const br::BuildingState* selected =
                sim_.findBuilding(app_.selectedBuilding);
            if (!selected || !selected->alive) app_.selectedBuilding = -1;
        }
        refreshFog_();
    }

    // Миссия окончена — показываем экран итога один раз.
    if (sim_.outcome != br::MissionOutcome::None && !endMenu_.visible() &&
        !endShown_) {
        endShown_ = true;
        // Незавершённый ввод после конца миссии не имеет смысла: приказы
        // всё равно запрещены, а призрак постройки продолжал бы висеть
        // под курсором за спиной экрана итога.
        app_.pendingOrder = 0;
        app_.pendingPath = false;
        app_.pendingWall = false;
        app_.pendingSpell = -1;
        buildPreview_ = BuildPreview{};
        const bool win = (sim_.outcome == br::MissionOutcome::Win);
        // Победа в финальной миссии: не показываем обычный экран «ПОБЕДА»
        // с «Заново / В главное меню», а сразу выходим из сессии под финал.
        if (br::finalCampaignVictory(content_, sim_.outcome)) {
            finalVictoryRequested_ = true;
            return;
        }
        bool hasNext = false;
        if (win && content_.levelFile.fromJson &&
            content_.levelFile.number >= 1) {
            const std::string nextPath = br::data::levelPath(
                content_.manifest, content_.levelFile.campaign,
                content_.levelFile.number + 1);
            hasNext = br::fileExistsUtf8(nextPath);
        }
        endMenu_.open(win, hasNext);
    }
}

GameSession::HoverTarget GameSession::findHoverTargetAt(float mx, float my) const {
    HoverTarget res;

    // 1. Проверка попадания в интерфейс (правая панель, нижняя полоса, миникарта).
    const SDL_FRect vp = gameViewportRect(kWidth, kHeight);
    const SDL_FRect resBox = resourcesBarRect(hud_);
    const bool inResBox =
        (resBox.w > 0.0f && mx >= resBox.x && mx <= resBox.x + resBox.w &&
         my >= resBox.y && my <= resBox.y + resBox.h);
    if (mx >= vp.w || my >= vp.h || inResBox ||
        minimapContains(gUi.minimap, kWidth, kHeight, mx, my)) {
        return res;
    }

    int cx = 0;
    int cy = 0;
    screenToCell(mx, my, cam_, map_, cx, cy);
    if (cx < 0 || cy < 0 || cx >= int(map_.width) || cy >= int(map_.height)) {
        return res;
    }

    res.valid = true;
    res.cellX = cx;
    res.cellY = cy;
    res.targetCx = cx;
    res.targetCy = cy;
    res.size = 1;

    // 2. Живой юнит под курсором (приоритет над зданиями).
    const int hitUnitId = unitUnderCursor(mx, my, cam_, map_, sim_, -1);
    if (const br::UnitState* u = sim_.findUnit(hitUnitId);
        u && u->alive && !u->inside) {
        const int ux = u->x / br::kCellUnits;
        const int uy = u->y / br::kCellUnits;
        if (!fogEnabled_ || u->owner == playerSide_ ||
            br::fogVisible(fog_, ux, uy)) {
            res.unitId = u->id;
            res.owner = u->owner;
            res.targetCx = ux;
            res.targetCy = uy;

            std::string title;
            if (br::isTalabrukBoss(sim_, u->type)) title = "Талабрук";
            else if (const br::UnitSprite* sp = catalog_.byId(u->type)) title = sp->name;
            else title = "Юнит";

            const br::UnitStats* st = rules_.unit(u->type);
            res.label = "Цель: " + title + " — здоровье " + std::to_string(u->hp);
            if (st && st->health > 0) res.label += "/" + std::to_string(st->health);
            return res;
        }
    }

    // 3. Здание или рудник под курсором.
    int bcx = cx;
    int bcy = cy;
    if (br::buildingCenterAt(map_, cx, cy, &bcx, &bcy)) {
        for (const br::BuildingState& b : sim_.buildings) {
            if (!b.alive || b.cx != bcx || b.cy != bcy) continue;
            if (fogEnabled_) {
                bool anySeen = false;
                const int lo = -1;
                const int hi = (b.size >= 3) ? 1 : 0;
                for (int dy = lo; dy <= hi && !anySeen; ++dy) {
                    for (int dx = lo; dx <= hi; ++dx) {
                        if (br::fogSeen(fog_, b.cx + dx, b.cy + dy)) {
                            anySeen = true;
                            break;
                        }
                    }
                }
                if (!anySeen) break;
            }

            res.buildingId = b.id;
            res.owner = b.owner;
            res.targetCx = b.cx;
            res.targetCy = b.cy;
            res.size = b.size;

            const br::BuildingInfo* bi = rules_.building(b.type);
            res.isMine = (b.type == 255) || (bi && bi->key == "mine");
            const std::string bname = bi ? bi->name : std::string("Здание");

            if (res.isMine) {
                res.label = "Цель: " + bname + " — запас " +
                            std::to_string(b.stock * content_.resources.moneyPerTrip);
            } else if (b.buildProgress > 0) {
                const long long totalBuild =
                    static_cast<long long>(
                        (bi && bi->buildTicks > 0) ? bi->buildTicks : 100) *
                    br::kBuildTimeScale;
                const int pct = int(std::clamp<long long>(
                    100 - (static_cast<long long>(b.buildProgress) * 100) /
                              totalBuild,
                    0, 99));
                res.label = "Цель: " + bname + " — строится (" +
                            std::to_string(pct) + "%)";
            } else {
                res.label = "Цель: " + bname + " — прочность " + std::to_string(b.hp);
                if (bi && bi->health > 0) res.label += "/" + std::to_string(bi->health);
            }
            return res;
        }
    }

    // 4. Труп под курсором (если в клетке нет ни юнита, ни здания).
    const int hitCorpseId = corpseUnderCursor(mx, my, cam_, map_, sim_);
    if (hitCorpseId >= 0) {
        if (!fogEnabled_ || br::fogVisible(fog_, cx, cy)) {
            res.corpseId = hitCorpseId;
        }
    }

    return res;
}

GameSession::HoverTarget GameSession::findHoverTarget() const {
    if (SDL_GetMouseFocus() == nullptr || pauseMenu_.visible() ||
        endMenu_.visible() || briefingVisible_ || app_.boxDragging) {
        return HoverTarget{};
    }
    float mx = 0.0f;
    float my = 0.0f;
    if (!cursorRenderPos(mx, my)) return HoverTarget{};
    return findHoverTargetAt(mx, my);
}

bool GameSession::cursorRenderPos(float& mx, float& my) const {
    return getMouseRenderCoords(ren_, mx, my);
}

UiContext GameSession::buildUiContext() const {
    UiContext ctx;
    ctx.viewW = kWidth;
    ctx.viewH = kHeight;
    ctx.cmdPage = app_.cmdPage;
    ctx.pendingOrder = app_.pendingOrder;
    ctx.pendingPath = app_.pendingPath;
    ctx.pendingWall = app_.pendingWall;
    ctx.pendingSpell = app_.pendingSpell;
    ctx.boxActive = app_.boxActive;
    ctx.boxDragging = app_.boxDragging;
    // Рамку рисуем только в игровой области: иначе её край ложится поверх
    // нижней панели/правой колонки.
    const float boxMaxX = panelFrame(kWidth, kHeight).x;
    const float boxMaxY = float(kHeight - gUi.bottom.height);
    ctx.boxX0 = std::clamp(app_.boxX0, 0.0f, boxMaxX);
    ctx.boxY0 = std::clamp(app_.boxY0, 0.0f, boxMaxY);
    ctx.boxX1 = std::clamp(app_.boxX1, 0.0f, boxMaxX);
    ctx.boxY1 = std::clamp(app_.boxY1, 0.0f, boxMaxY);
    ctx.squadScroll = app_.squadScroll;

    // Индекс групп — по существующим юнитам, не по nextUnitId (значение из
    // сейва не должно управлять размером аллокации на каждый вызов UI).
    std::size_t groupIndexSize = 0;
    for (const br::UnitState& u : sim_.units)
        if (u.id >= 0)
            groupIndexSize =
                std::max(groupIndexSize, std::size_t(u.id) + 1);
    unitGroupIndex_.assign(groupIndexSize, -1);
    for (int g = 0; g < 10; ++g) {
        for (int id : app_.groups[std::size_t(g)]) {
            if (id >= 0 && std::size_t(id) < unitGroupIndex_.size())
                unitGroupIndex_[std::size_t(id)] = g;
        }
    }
    ctx.unitGroupIndex = &unitGroupIndex_;
    return ctx;
}

void GameSession::render() {
    applyFogMode_();

    // Номера контрольных групп по id юнита — для бейджа на спрайте.
    // Считаем перед отрисовкой: слой render не должен знать про app_
    fillUnitGroupBadges(app_, sim_, groupBadges_);

    const HoverTarget hover = findHoverTarget();
    drawScene(ren_, atlas_, unitAtlas_, catalog_, map_, sim_, app_.selection, cam_,
              SDL_GetTicks(), sim_.tick, rules_,
              corpseOk_ ? &corpses_ : nullptr,
              content_.corpses, &fog_, fogEnabled_,
              content_.buildings, content_.buildingMask,
              content_.buildingFrames, hudFontOk_ ? &hudFont_ : nullptr,
              &effectAtlas_,
              &content_.effects, &groupBadges_,
              app_.selectedBuilding,
              settings_.showUnitStanceBadges,
              settings_.showUnselectedStanceBadges,
              true, hover.unitId, hover.buildingId,
              content_.spells.maxMana, settings_.unitSpriteOffsetY);

    if (app_.selectedBuilding >= 0) {
        if (const br::BuildingState* sb =
                sim_.findBuilding(app_.selectedBuilding);
            sb && sb->alive && sb->owner == playerSide_ &&
            sb->rallyX >= 0 && sb->rallyY >= 0) {
            const br::BuildingInfo* bi = rules_.building(sb->type);
            if (bi && !bi->produces.empty()) {
                drawRallyPoint(ren_, hudFontOk_ ? &hudFont_ : nullptr, cam_,
                               map_, sb->cx, sb->cy,
                               sb->rallyWaypoints, sb->rallyX, sb->rallyY);
            }
        }
    }

    if (hudFontOk_)
        drawHud(ren_, hudFont_, sim_, app_.selection, catalog_, rules_,
                groupOfSelection(app_), playerSide_, hover.label,
                content_.spells.maxMana);
    const UiContext uiCtx = buildUiContext();
    if (hudFontOk_)
        drawUi(ren_, hudFont_, sim_, app_.selection, catalog_, rules_,
               unitAtlas_, app_.selectedBuilding, &content_, &atlas_,
               playerSide_, hud_, fogEnabled_ ? &fog_ : nullptr, &keyCfg_,
               uiCtx);
    MinimapLayoutConfig mmCfg = gUi.minimap;
    mmCfg.showFog = mmCfg.showFog && fogEnabled_;
    drawMinimap(ren_, mmCfg, content_, sim_, fog_, cam_.zoom, cam_.x, cam_.y,
                playerSide_, kWidth, kHeight);
    if (hudFontOk_)
        drawMissionBanner(ren_, hudFont_, sim_.outcome,
                          uiCtx.viewW, uiCtx.viewH);

    // Пересчитываем площадку под курсором каждый кадр.
    float mx = 0.0f;
    float my = 0.0f;
    const bool hasCursor = cursorRenderPos(mx, my);

    if (buildPreview_.type >= 0 && hasCursor) {
        screenToCell(mx, my, cam_, map_, buildPreview_.cx, buildPreview_.cy);
        buildPreview_.ok = br::canPlaceBuilding(sim_, content_, buildPreview_.type,
                                                buildPreview_.cx, buildPreview_.cy,
                                                playerSide_);
    }
    drawBuildPreview(ren_, buildPreview_, cam_, map_);

    if (app_.pendingPath && hasCursor) {
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        const bool ok = br::canPlacePath(sim_, content_, playerSide_, cx, cy);
        drawPlacementFrame(ren_, cam_, map_, cx, cy, 1, ok);
    }
    if (app_.pendingWall && hasCursor) {
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        const bool ok = br::canPlaceWall(sim_, content_, playerSide_, cx, cy);
        drawPlacementFrame(ren_, cam_, map_, cx, cy, 1, ok);
    }
    if (app_.pendingPath && hudFontOk_) {
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      "Дорога (50): ЛКМ — строить, ПКМ/Esc — отмена",
                      SDL_Color{150, 255, 170, 255});
    }
    if (app_.pendingWall && hudFontOk_) {
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      "Частокол (100/75): ЛКМ — строить, ПКМ/Esc — отмена",
                      SDL_Color{150, 255, 170, 255});
    }
    if ((app_.pendingOrder > 0 || app_.pendingSpell >= 0) &&
        hover.valid) {
        const bool isAttack = (app_.pendingOrder == 2);
        const bool isRepair = (app_.pendingOrder == 3);

        int rCx = hover.cellX;
        int rCy = hover.cellY;
        int rSize = 1;
        bool hostile = isAttack;

        if (hover.unitId >= 0 && (isAttack || app_.pendingSpell >= 0)) {
            rCx = hover.targetCx;
            rCy = hover.targetCy;
            if (!isAttack) hostile = (hover.owner != playerSide_);
        } else if (hover.buildingId >= 0) {
            if (isAttack && !hover.isMine) {
                rCx = hover.targetCx;
                rCy = hover.targetCy;
                rSize = hover.size;
            } else if (isRepair && !hover.isMine &&
                       hover.owner == playerSide_) {
                for (const br::BuildingState& b : sim_.buildings) {
                    if (b.id != hover.buildingId) continue;
                    const br::BuildingInfo* bi = rules_.building(b.type);
                    if (bi && (b.hp < bi->health || b.buildProgress > 0)) {
                        rCx = hover.targetCx;
                        rCy = hover.targetCy;
                        rSize = hover.size;
                    }
                    break;
                }
            }
        }

        drawTargetOutline(ren_, cam_, map_, rCx, rCy, rSize, hostile);
    } else if (hover.valid && buildPreview_.type < 0 && !app_.pendingPath &&
               !app_.pendingWall && app_.debugPlace == 0 &&
               (hover.unitId >= 0 || hover.buildingId >= 0)) {
        SDL_Color col{255, 90, 90, 210};
        if (hover.owner == playerSide_)
            col = SDL_Color{255, 240, 150, 190};
        else if (hover.isMine || hover.owner == 2)
            col = SDL_Color{220, 200, 100, 200};

        drawHoverOutline(ren_, cam_, map_, hover.targetCx, hover.targetCy,
                         hover.size, col);
    }
    if (app_.pendingOrder > 0 && hudFontOk_) {
        const char* hint = app_.pendingOrder == 1
                               ? "Идти: ЛКМ по точке, ПКМ отмена"
                               : (app_.pendingOrder == 2
                                      ? "Атака: ЛКМ по цели, ПКМ отмена"
                                      : "Ремонт: ЛКМ по своему зданию, ПКМ отмена");
        hudFont_.draw(ren_, 12.0f, 12.0f, 1, hint,
                      SDL_Color{150, 255, 170, 255});
    }

    // Отладка: рамка под курсором для установки юнита или здания.
    if (app_.debugPlace != 0 && hasCursor) {
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        int size = 1;
        if (app_.debugPlace == 2) {
            if (const br::BuildingInfo* bi =
                    content_.rules.building(app_.debugPlaceType))
                size = bi->size;
        }
        const int half = size >= 2 ? 1 : 0;
        bool ok = true;
        for (int dy = -half; dy <= half && ok; ++dy)
            for (int dx = -half; dx <= half; ++dx) {
                if (size == 2 && (dx > 0 || dy > 0)) continue;
                const int x = cx + dx;
                const int y = cy + dy;
                if (x < 0 || y < 0 || x >= map_.width || y >= map_.height ||
                    !sim_.grid.free(x, y))
                    ok = false;
            }
        drawPlacementFrame(ren_, cam_, map_, cx, cy, size, ok);
        if (hudFontOk_)
            hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                          "ЛКМ — поставить, ПКМ или Esc — отмена",
                          SDL_Color{255, 230, 120, 255});
    }
    drawSelectionBox(ren_, uiCtx);

    if (app_.pendingSpell >= 0 && hudFontOk_) {
        const br::SpellDef* sd = content_.spells.find(app_.pendingSpell);
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      std::string("Магия: ") + (sd ? sd->name : "?") +
                          " — ЛКМ цель, ПКМ отмена",
                      SDL_Color{150, 220, 255, 255});
    }

    if (!statusBannerText_.empty() && hudFontOk_) {
        if (SDL_GetTicks() < statusBannerUntilMs_) {
            const float bw =
                float(hudFont_.textWidth(statusBannerText_, 1)) + 14.0f;
            // Уведомление о зуме показываем справа, у края боковой панели.
            float bx = 4.0f;
            if (statusBannerRight_) {
                const float rightEdge =
                    panelFrame(uiCtx.viewW, uiCtx.viewH).x - 8.0f;
                bx = std::max(4.0f, rightEdge - bw);
            }
            const SDL_FRect box{bx, 76.0f, bw, 20.0f};
            SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren_, 14, 16, 24, 210);
            SDL_RenderFillRect(ren_, &box);
            SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren_, statusBannerColor_.r,
                                   statusBannerColor_.g,
                                   statusBannerColor_.b, 255);
            SDL_RenderRect(ren_, &box);
            hudFont_.draw(ren_, bx + 6.0f, 82.0f, 1, statusBannerText_,
                          statusBannerColor_);
        } else {
            statusBannerText_.clear();
        }
    }

    if (helpVisible_ && hudFontOk_)
        drawHelpOverlay(ren_, hudFont_, keyCfg_,
                        uiCtx.viewW, uiCtx.viewH);
    if (pauseMenu_.visible())
        pauseMenu_.draw(ren_, hudFont_, content_.mission.name);
    if (endMenu_.visible())
        endMenu_.draw(ren_, hudFont_, content_.mission.name);
    if (briefingVisible_) {
        std::string lvlLabel = content_.mission.name;
        if (content_.levelFile.fromJson && content_.levelFile.number > 0) {
            const std::string sideName =
                (content_.levelFile.campaign == "kung") ? "Кунги" : "Люди";
            lvlLabel = sideName + "-" + std::to_string(content_.levelFile.number);
        }
        const std::string briefingArt =
            content_.levelFile.fromJson
                ? briefingScreenFor(content_.levelFile.campaign,
                                    content_.levelFile.number)
                : std::string();
        drawBriefing(ren_, hudFont_, content_.mission.briefingLines,
                     content_.mission.name, lvlLabel, sim_.aiDifficult,
                     sim_.tick / 50, briefingArt,
                     briefingScrollY_, &briefingMaxScroll_,
                     uiCtx.viewW, uiCtx.viewH);
    }
}
