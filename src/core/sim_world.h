// core/sim_world — синхронизация событий симуляции с картой и сеткой пути.
//
// Вынесено из render/world_view: изменение MapData и SimState::grid является
// частью логики мира (core), а не отрисовки (render).
#pragma once

#include "core/content.h"
#include "core/sim.h"

namespace br {

// Ставит пни на месте срубленных деревьев (SimState::felledTrees).
void applyFelledTrees(br::SimState& sim, br::Content& content);

// Записывает построенные дороги (SimState::builtTiles) в карту.
void applyBuiltTiles(br::SimState& sim, br::Content& content);

// Убирает разрушенные секции частокола (SimState::razedWalls) с карты.
void applyRazedWalls(br::SimState& sim, br::Content& content);

// Переносит построенные и строящиеся здания (SimState::newBuildings) в карту.
void applyNewBuildings(br::SimState& sim, br::Content& content);

// Убирает с карты разрушенные или отменённые здания (SimState::razedBuildings).
void applyDestroyedBuildings(br::SimState& sim, br::Content& content);

}  // namespace br
