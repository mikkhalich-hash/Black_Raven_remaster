// render/world_view — отрисовка игрового мира: сцена и предпросмотр стройки.
//
// Сюда вынесены функции, которые раньше жили в game/main.cpp и отвечали за
// картинку мира, а не за логику ввода: drawScene рисует тайлы, здания, юнитов
// и туман войны; drawBuildPreview — подсветку места будущего здания.
//
// Зависимости: render/camera.h, core (map, sim, content, rules, fog, terrain,
// units, sprites), render (atlas, units, corpses, font, scene).
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <utility>
#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/map.h"
#include "core/rules.h"
#include "core/sim.h"
#include "core/sim_world.h"
#include "render/camera.h"
#include "render/atlas.h"
#include "render/effects.h"
#include "render/corpses.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/units.h"

// Отладка: рисовать рамку клетки под каждым юнитом (ключ --debug-cells).
extern bool gDebugCells;

// Предпросмотр стройки: что и где строим.
struct BuildPreview {
    int type = -1;    // id здания, -1 — режим выключен
    int size = 3;     // сторона блока
    int cx = 0;       // клетка центра под курсором
    int cy = 0;
    bool ok = false;  // можно ли строить (зелёная подсветка)
};

// Прямоугольник тайла на экране с целыми границами. Соседние тайлы
// делят одну границу, поэтому при дробном смещении камеры нет щелей.
SDL_FRect tileDstRect(float x, float y, float scale);
SDL_FRect tileDstRect(float x, float y, float scale,
                      const br::OutputTransform& tr);

// Рисует предпросмотр стройки: полупрозрачные клетки будущего здания —
// зелёные, где можно, красные, где нельзя, плюс рамка (сплошная или
// пунктирная).
//
// Вход: ren; preview; cam, map — для перевода клеток в экранные координаты.
// Рисует рамку установки (отладка): контур будущего юнита или здания.
//
// Логика: клетки подсвечиваются зелёным, если ставить можно, и красным,
// если нельзя (край карты или занято). Для 2x2 берутся клетки левее и выше
// центра, как у настоящей стройки.
//
// Вход: ren; cam; map; cx, cy — клетка центра; size — 1 (юнит), 2 или 3;
//   ok — можно ли ставить.
void drawPlacementFrame(SDL_Renderer* ren, const Camera& cam,
                        const br::MapData& map, int cx, int cy, int size,
                        bool ok);

// Рисует точку сбора здания и цепочку дополнительных точек.
void drawRallyPoint(SDL_Renderer* ren, br::FontAtlas* font,
                    const Camera& cam, const br::MapData& map,
                    int buildingCx, int buildingCy,
                    const std::vector<std::pair<int, int>>& waypoints,
                    int rallyX, int rallyY);

// Рисует единую двойную рамку-контур вокруг цели (юнита, клетки или здания 2x2/3x3).
void drawTargetOutline(SDL_Renderer* ren, const Camera& cam,
                       const br::MapData& map, int cx, int cy, int size,
                       bool hostile);

// Рисует тонкую рамку в 1 пиксель при обычном наведении курсора на юнита или здание.
void drawHoverOutline(SDL_Renderer* ren, const Camera& cam,
                      const br::MapData& map, int cx, int cy, int size,
                      SDL_Color color);

void drawBuildPreview(SDL_Renderer* ren, const BuildPreview& preview,
                      const Camera& cam, const br::MapData& map);

// Рисует кадр мира: тайлы, здания, юниты, трупы, туман войны.
//
// Вход: ren; atlas — атлас тайлов; units — атлас спрайтов; catalog — описание
// юнитов; map; sim; selection — выделенные (рамка и полоска здоровья); cam;
// animationMs — время общей анимации тайлов в миллисекундах; ticks — счётчик для шага анимации; rules;
// corpseAtlas/corpseTable — трупы; fog/fogEnabled — туман; blocks/buildingMask
// — здания и занятые ими клетки; hudFont — для номера группы.
// Доля маны для полоски над юнитом: u.mana / maxMana; у типа без маны
// (UnitStats::mana == 0) — 0.
float unitManaFraction(int mana, const br::UnitStats* stats, int maxMana);

// Прямоугольник спрайта юнита на экране. Крупный спрайт (катапульта)
// центрируется по клетке, обычный остаётся прижат к её низу; offsetPercent
// дополнительно сдвигает оба варианта по вертикали (в % размера клетки).
SDL_FRect unitSpriteRect(float px, float py, float scale, bool big,
                         int offsetPercent);

// После выстрела осадного юнита (attackPhase == 2) поза выстрела остаётся
// видимой первые poseTicks тиков восстановления. До вылета снаряда её
// показывает обычное условие attackPhase == 1.
bool unitAttackRecoveryPoseVisible(const br::UnitState& u, int recoverTicks,
                                   int poseTicks);

// Нужно ли рисовать привязанный к юниту эффект заклинания (аура/сфера).
// showUnitSpellEffects=false используется в фоне главного меню: стартовые
// люди там бессмертны технически (invulnTicks=1e9), и сфера была бы
// постоянным побочным рисунком, а не визуалом заклинания.
bool unitSpellEffectVisible(const br::UnitState& unit,
                            bool showUnitSpellEffects);

void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const br::SimState& sim, const std::vector<int>& selection,
               const Camera& cam, std::uint64_t animationMs, int ticks,
               const br::Rules& rules, br::CorpseAtlas* corpseAtlas,
               const br::CorpseTable& corpseTable, const br::FogState* fog,
               bool fogEnabled, const std::vector<br::BuildingBlock>& blocks,
               const std::vector<char>& buildingMask,
               const br::BuildingFrames& buildingFrames, br::FontAtlas* hudFont,
               br::EffectAtlas* effectAtlas = nullptr,
               const br::EffectsData* effects = nullptr,
               const std::vector<int>* unitGroups = nullptr,
               int selectedBuilding = -1,
               bool showUnitStanceBadges = true,
               bool showUnselectedStanceBadges = true,
               bool showUnitHealth = true,
               int hoveredUnitId = -1, int hoveredBuildingId = -1,
               int maxMana = 240, int unitSpriteOffsetYPercent = 0,
               bool showUnitSpellEffects = true);
