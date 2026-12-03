// core/sim_internal — внутренние объявления симуляции.
//
// Не публичный API: включать только из core/sim*.cpp.
// Публичные типы, приказы и stepSim остаются в core/sim.h.
//
// Зависимости: core/content.h, core/path.h, core/sim.h.
// Потокобезопасность: не потокобезопасно; один поток симуляции.
#pragma once

#include "core/content.h"
#include "core/path.h"
#include "core/sim.h"

namespace br {

// --- общие геометрические помощники (inline, без отдельного .cpp) ---

// Центр клетки в единицах 1/256 пикселя.
inline int cellCenter(int cell) {
    return cell * kCellUnits + kCellUnits / 2;
}

// Клетка, в которой стоит юнит (по его центру).
inline int cellOf(int units) { return units / kCellUnits; }

// Направление из точки в точку (0 — юг, дальше по часовой).
inline int dirBetween(int dx, int dy) {
    const int sx = (dx > 0) ? 1 : (dx < 0 ? -1 : 0);
    const int sy = (dy > 0) ? 1 : (dy < 0 ? -1 : 0);
    for (int d = 0; d < kDirCount; ++d)
        if (dirDx(d) == sx && dirDy(d) == sy) return d;
    return 0;
}

// Стоит ли юнит достаточно близко к клетке.
//
// need — допуск в клетках: 1 для отдельной клетки (дерево), больше для
// центра здания: у дома 3x3 кайма непроходима, поэтому рабочий реально
// может встать только в 2 клетках от центра.
inline bool nearCell(const UnitState& u, int cx, int cy, int need = 1) {
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    const int dx = ux > cx ? ux - cx : cx - ux;
    const int dy = uy > cy ? uy - cy : cy - uy;
    return dx <= need && dy <= need;
}

// --- приказ движения, общий для move/economy/production ---
bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                       bool keepHarvest);

// --- шаги подсистем; stepSim вызывает их строго в этом порядке ---
void updateIdleLook(SimState& state);
void updateMovement(SimState& state, const Content& content);
void updateRaise(SimState& state, const Content& content);
void updateCombat(SimState& state, const Content& content);
void updateBuildingAttacks(SimState& state, const Content& content);
void updateHarvest(SimState& state, const Content& content);
void updateBuild(SimState& state, const Content& content);
void updateRepair(SimState& state, const Content& content);
void updateProduce(SimState& state, const Content& content);
void updateResearch(SimState& state);
void updateCorpses(SimState& state);
void updateEffects(SimState& state);
void updateSpells(SimState& state, const Content& content);

// Наносит урон юниту (общая точка для боя и магии): смерть, труп,
// ответный удар и проверка «хрустальной сферы» — в одном месте.
void damageUnit(SimState& state, UnitState& target, int force, int byId,
                bool bySpell);

// Урон по площади 3x3 (катапульта, дождь): центр получает force*3.
void damageArea(SimState& state, int owner, int cx, int cy, int force,
                int byId, bool bySpell);

// --- условия конца миссии ---
void checkTriggers(SimState& state);
void checkLevelEnd(SimState& state, const Content& content);

}  // namespace br
