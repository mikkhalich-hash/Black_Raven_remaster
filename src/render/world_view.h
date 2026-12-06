// render/world_view — отрисовка игрового мира: сцена, предпросмотр стройки,
// применение построенных зданий.
//
// Сюда вынесены функции, которые раньше жили в game/main.cpp и отвечали за
// картинку мира, а не за логику ввода: drawScene рисует тайлы, здания,
// юнитов и туман войны; drawBuildPreview — полупрозрачную подсветку места
// будущего здания; applyNewBuildings переносит готовые здания из симуляции
// в карту и пересобирает блоки.
//
// Зависимости: game/camera.h, core (map, sim, content, rules, fog, terrain,
// tileset, units, sprites), render (atlas, units, corpses, font, scene).
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/map.h"
#include "core/rules.h"
#include "core/sim.h"
#include "game/camera.h"
#include "render/atlas.h"
#include "render/effects.h"
#include "render/corpses.h"
#include "render/font.h"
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

// Переносит построенные здания из симуляции в карту.
//
// Логика: симуляция только сообщает, что здание готово (newBuildings);
// карта и готовые блоки — достояние игры, поэтому обновление здесь.
//
// Вход: sim — состояние; content — данные (карта меняется).
// Ставит пни на месте срубленных деревьев.
//
// Логика: тайл клетки становится 6 (пень), блокировка пути снимается —
// в оригинале после срубки по пню можно ходить (wlih.asm, deTREE).
//
// Вход: sim — очередь felledTrees (очищается); content — карта меняется.
void applyFelledTrees(br::SimState& sim, br::Content& content);

// Записывает построенные дороги (SimState::builtTiles) в карту.
void applyBuiltTiles(br::SimState& sim, br::Content& content);

// Убирает разрушенные секции частокола (SimState::razedWalls) с карты.
void applyRazedWalls(br::SimState& sim, br::Content& content);

void applyNewBuildings(br::SimState& sim, br::Content& content);

// Убирает с карты разрушенные здания (SimState::razedBuildings).
//
// Логика: клетки блока (центр и кайма) заменяются руинами 17..25
// (3×3) или их углами 19/21/25/23 (2×2), затем блоки зданий и маска
// пересобираются. Без этого рендер продолжал бы рисовать «мёртвый» дом,
// потому что карта хранит здание тайлами.
void applyDestroyedBuildings(br::SimState& sim, br::Content& content);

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
// waterPhase — кадр анимации воды; ticks — счётчик для шага анимации; rules;
// corpseAtlas/corpseTable — трупы; fog/fogEnabled — туман; blocks/buildingMask
// — здания и занятые ими клетки; hudFont — для номера группы.
void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const br::SimState& sim, const std::vector<int>& selection,
               const Camera& cam, int waterPhase, int ticks,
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
               int hoveredUnitId = -1, int hoveredBuildingId = -1);
