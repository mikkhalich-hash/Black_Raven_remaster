// game/menu_demo — демо-сценарии запуска, сборка атласа и фоновая битва меню.
#pragma once

#include <SDL3/SDL.h>

#include <string>

#include "core/content.h"
#include "core/fog.h"
#include "core/sim.h"
#include "game/camera.h"
#include "game/cli_options.h"
#include "game/state.h"
#include "render/atlas.h"
#include "render/corpses.h"
#include "render/effects.h"
#include "render/units.h"
#include "ui/settings.h"

// Карта фоновой битвы главного меню (путь относительно assets/).
inline constexpr const char* kMenuDemoMapRelPath =
    "data/maps/w0_s1.brmap";

// Фон меню не показывает привязанные к юнитам эффекты заклинаний: стартовые
// люди там бессмертны технически (invulnTicks=1e9), и сфера бессмертия
// иначе рисовалась бы вокруг них постоянно как побочный эффект.
inline constexpr bool kMenuDemoShowUnitSpellEffects = false;

// Собирает TileAtlas из PNG-листа загруженного Content.
bool buildTileAtlas(SDL_Renderer* ren, br::TileAtlas& atlas,
                    const br::Content& content);

// Применяет отладочные демо-флаги к живому состоянию игры.
void applyDebugOptions(LaunchOptions& o, AppState& app, br::SimState& sim,
                       br::Content& content, Camera& cam, int playerSide,
                       int enemySide);

// Живая фоновая демо-битва под главным меню.
class MenuDemoBattle {
public:
    MenuDemoBattle() = default;
    ~MenuDemoBattle();

    MenuDemoBattle(const MenuDemoBattle&) = delete;
    MenuDemoBattle& operator=(const MenuDemoBattle&) = delete;

    void init(SDL_Renderer* ren, const std::string& manifestPath,
              const br::Content& baseContent, const LaunchOptions& opts);

    void updateAndDraw(SDL_Renderer* ren, const br::GameSettings& settings,
                       br::CorpseAtlas* corpses,
                       br::EffectAtlas* effects);

    bool valid() const { return valid_; }

private:
    br::Content content_;
    br::TileAtlas atlas_;
    br::UnitAtlas unitAtlas_;
    br::SimState sim_;
    br::FogState fog_;
    Camera cam_;
    Uint64 lastStepMs_ = 0;
    double accumMs_ = 0.0;
    bool valid_ = false;
};
