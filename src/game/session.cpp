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

#include "core/units.h"
#include "game/selection.h"
#include "ui/hud_minimap.h"
#include "ui/menu.h"

namespace {

// Шаг симуляции: 50 тиков в секунду.
constexpr double kStep = 1.0 / 50.0;

// Кадр держим ~16 мс (60 Гц).
constexpr double kFrameMs = 16.0;

// Ищет id здания по ключу в правилах.
int findBuildingId(const br::Rules& rules, const char* key) {
    for (const br::BuildingInfo& bi : rules.buildings)
        if (bi.key == key) return bi.id;
    return -1;
}

}  // namespace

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
                         br::GameSettings& settings, const LaunchOptions& opts)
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
      settings_(settings),
      fogEnabled_(opts.showFog && !opts.noFog) {}

int GameSession::run() {
    // Клавиши: из assets/data/keys.json; при ошибке — встроенные значения.
    keyCfg_ = br::defaultKeys();
    {
        std::vector<std::string> keyWarnings;
        const std::string kerr =
            br::loadKeys("assets/data/keys.json", keyCfg_, &keyWarnings);
        if (!kerr.empty())
            std::printf("клавиши: %s (значения по умолчанию)\n", kerr.c_str());
        for (const std::string& w : keyWarnings)
            std::printf("клавиши: %s\n", w.c_str());
    }

    // Звук боя: короткие эффекты из sounds.json.
    if (sound_.init(8)) {
        if (!sound_.load(content_.sounds))
            std::printf("звук эффектов: WAV не загружены\n");
    }

    briefingVisible_ = !content_.mission.briefingLines.empty();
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
    // 3 — следующая миссия, 2 — начать заново, 1 — в главное меню, 0 — выйти.
    if (nextMissionRequested_) return 3;
    if (restartRequested_) return 2;
    return exitToMenu_ ? 1 : 0;
}

void GameSession::update() {
    if (pauseMenu_.visible() || endMenu_.visible())
        return;   // на паузе и в конце миссии игра замирает

    // Прокрутка удерживаемыми клавишами.
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const float step = 6.0f * float(cam_.zoom);
    if (keyCfg_.camLeft.anyDown(keys)) cam_.x -= step;
    if (keyCfg_.camRight.anyDown(keys)) cam_.x += step;
    if (keyCfg_.camUp.anyDown(keys)) cam_.y -= step;
    if (keyCfg_.camDown.anyDown(keys)) cam_.y += step;

    // Прокрутка у края окна (Edge Scrolling). Работает только когда мышь
    // действительно в окне: SDL_GetMouseFocus() == nullptr в headless-режиме.
    if (gUi.camera.edgeScroll && SDL_GetMouseFocus() != nullptr && !panning_) {
        float mx = 0.0f;
        float my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        const float margin = float(std::max(1, gUi.camera.edgeMargin));
        const float speed = gUi.camera.edgeSpeed * float(cam_.zoom);
        if (mx < margin) cam_.x -= speed * (1.0f - mx / margin);
        if (mx > float(kWidth) - margin)
            cam_.x += speed * (1.0f - (float(kWidth) - mx) / margin);
        if (my < margin) cam_.y -= speed * (1.0f - my / margin);
        if (my > float(kHeight) - margin)
            cam_.y += speed * (1.0f - (float(kHeight) - my) / margin);
    }
    clampCamera(cam_, map_);

    // Симуляция: фиксированный шаг, независимо от частоты кадров.
    const std::uint64_t now = SDL_GetPerformanceCounter();
    // Скорость игры из настроек: 50/100/200 %.
    const double speed = double(settings_.gameSpeed) / 100.0;
    accumulator_ += double(now - lastCounter_) / kFreq_ * speed;
    lastCounter_ = now;
    if (accumulator_ > 0.5) accumulator_ = 0.5;   // защита от рывка
    bool stepped = false;
    while (accumulator_ >= kStep) {
        br::stepSim(sim_, content_);
        for (int sid : sim_.soundEvents) sound_.play(sid);
        applyNewBuildings(sim_, content_);
        applyDestroyedBuildings(sim_, content_);
        applyFelledTrees(sim_, content_);
        applyBuiltTiles(sim_, content_);
        applyRazedWalls(sim_, content_);
        for (const std::string& ev : sim_.events) std::printf("%s\n", ev.c_str());
        sim_.events.clear();
        accumulator_ -= kStep;
        stepped = true;
    }
    // Туман пересчитываем один раз за кадр, даже если тиков было несколько.
    if (stepped) {
        br::updateFog(fog_, sim_, content_.rules, playerSide_);
        // Дальнее/чёрное зрение раскрывает область поверх обычного обзора.
        if (sim_.revealTicks > 0 && sim_.revealX >= 0)
            br::fogReveal(fog_, sim_.revealX, sim_.revealY, sim_.revealRadius);
    }

    // Миссия окончена — показываем экран итога один раз.
    if (sim_.outcome != br::MissionOutcome::None && !endMenu_.visible() &&
        !endShown_) {
        endShown_ = true;
        const bool win = (sim_.outcome == br::MissionOutcome::Win);
        const bool hasNext = win && content_.levelFile.fromJson &&
                             content_.levelFile.number >= 1 &&
                             content_.levelFile.number < 16;
        endMenu_.open(win, hasNext);
    }
}

void GameSession::render() {
    const int waterPhase = int(frames_ / 12) % br::kWaterPhases;

    // Номера контрольных групп по id юнита — для бейджа на спрайте.
    // Считаем перед отрисовкой: слой render не должен знать про gApp.
    groupBadges_ = unitGroupBadges(sim_);

    drawScene(ren_, atlas_, unitAtlas_, catalog_, map_, sim_, gApp.selection, cam_,
              waterPhase, sim_.tick, rules_, corpseOk_ ? &corpses_ : nullptr,
              content_.corpses, &fog_, fogEnabled_,
              content_.buildings, content_.buildingMask,
              content_.buildingFrames, hudFontOk_ ? &hudFont_ : nullptr,
              &effectAtlas_,
              &content_.effects, &groupBadges_);
    MinimapLayoutConfig mmCfg = gUi.minimap;
    mmCfg.showFog = mmCfg.showFog && fogEnabled_;
    drawMinimap(ren_, mmCfg, content_, sim_, fog_, cam_, playerSide_,
                kWidth, kHeight);
    if (hudFontOk_)
        drawHud(ren_, hudFont_, sim_, gApp.selection, catalog_, rules_,
                groupOfSelection(), playerSide_);
    if (hudFontOk_)
        drawUi(ren_, hudFont_, sim_, gApp.selection, catalog_, rules_, unitAtlas_,
               gApp.selectedBuilding, &content_, &atlas_, playerSide_);
    if (hudFontOk_) drawMissionBanner(ren_, hudFont_, sim_.outcome);

    // Пересчитываем площадку под курсором каждый кадр.
    if (buildPreview_.type >= 0) {
        float mx = 0.0f;
        float my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        screenToCell(mx, my, cam_, map_, buildPreview_.cx, buildPreview_.cy);
        buildPreview_.ok = br::canPlaceBuilding(sim_, content_, buildPreview_.type,
                                                buildPreview_.cx, buildPreview_.cy,
                                                playerSide_);
    }
    drawBuildPreview(ren_, buildPreview_, cam_, map_);

    if (gApp.pendingPath) {
        float mx = 0.0f;
        float my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        const bool ok = br::canPlacePath(sim_, content_, playerSide_, cx, cy);
        drawPlacementFrame(ren_, cam_, map_, cx, cy, 1, ok);
    }
    if (gApp.pendingWall) {
        float mx = 0.0f;
        float my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        const bool ok = br::canPlaceWall(sim_, content_, playerSide_, cx, cy);
        drawPlacementFrame(ren_, cam_, map_, cx, cy, 1, ok);
    }
    if (gApp.pendingPath && hudFontOk_) {
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      "Дорога (50): ЛКМ — строить, ПКМ/Esc — отмена",
                      SDL_Color{150, 255, 170, 255});
    }
    if (gApp.pendingWall && hudFontOk_) {
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      "Частокол (100/75): ЛКМ — строить, ПКМ/Esc — отмена",
                      SDL_Color{150, 255, 170, 255});
    }
    if (gApp.pendingOrder > 0 && hudFontOk_) {
        const char* hint = gApp.pendingOrder == 1
                               ? "Идти: ЛКМ по точке, ПКМ отмена"
                               : (gApp.pendingOrder == 2
                                      ? "Атака: ЛКМ по цели, ПКМ отмена"
                                      : "Ремонт: ЛКМ по своему зданию, ПКМ отмена");
        hudFont_.draw(ren_, 12.0f, 12.0f, 1, hint,
                      SDL_Color{150, 255, 170, 255});
    }
    if (gApp.pendingRepair && hudFontOk_) {
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      "Ремонт: ЛКМ по своему зданию, ПКМ отмена",
                      SDL_Color{150, 255, 170, 255});
    }

    // Отладка: рамка под курсором для установки юнита или здания.
    if (gApp.debugPlace != 0) {
        float mx = 0.0f;
        float my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        int cx = 0;
        int cy = 0;
        screenToCell(mx, my, cam_, map_, cx, cy);
        int size = 1;
        if (gApp.debugPlace == 2) {
            if (const br::BuildingInfo* bi =
                    content_.rules.building(gApp.debugPlaceType))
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
    drawSelectionBox(ren_);

    if (gApp.pendingSpell >= 0 && hudFontOk_) {
        const br::SpellDef* sd = content_.spells.find(gApp.pendingSpell);
        hudFont_.draw(ren_, 12.0f, 12.0f, 1,
                      std::string("Магия: ") + (sd ? sd->name : "?") +
                          " — ЛКМ цель, ПКМ отмена",
                      SDL_Color{150, 220, 255, 255});
    }

    if (helpVisible_ && hudFontOk_)
        drawHelpOverlay(ren_, hudFont_);
    if (pauseMenu_.visible())
        pauseMenu_.draw(ren_, hudFont_, content_.mission.name);
    if (endMenu_.visible())
        endMenu_.draw(ren_, hudFont_, content_.mission.name);
    if (briefingVisible_)
        drawBriefing(ren_, hudFont_, content_.mission.briefingLines,
                     content_.mission.name);
}
