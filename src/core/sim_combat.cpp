// core/sim_combat — бой, магия и трупы: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/rules.h, core/tech.h,
//   core/effects.h, core/corpses.h.
#include "core/sim_internal.h"
#include "core/sim_ai.h"
#include "core/group.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <vector>

namespace br {

namespace {

// Скорость юнита: сколько пикселей за тик. Берётся из каталога
// (move_speed 1..4), по умолчанию 2.
int unitSpeedPixels(const Content& content, int type) {
    if (const UnitSprite* sp = content.catalog.byId(type))
        return sp->moveSpeed > 0 ? sp->moveSpeed : 1;
    return 1;
}

int unitDiagSpeedPixels(const Content& content, int type) {
    if (const UnitSprite* sp = content.catalog.byId(type))
        return sp->moveDiag > 0 ? sp->moveDiag
                                : unitSpeedPixels(content, type);
    return 1;
}

// Расстояние между клетками по Чебышёву: диагональ считается за одну.
int cellChebyshev(const UnitState& a, const UnitState& b) {
    const int ax = a.x / kCellUnits;
    const int ay = a.y / kCellUnits;
    const int bx = b.x / kCellUnits;
    const int by = b.y / kCellUnits;
    const int dx = ax > bx ? ax - bx : bx - ax;
    const int dy = ay > by ? ay - by : by - ay;
    return dx > dy ? dx : dy;
}

// --- Проверка пути до позиции атаки --------------------------------------
//
// Авто-преследование не должно уходить в длинный обход. Считаем два пути:
//   dynamic — с занятыми союзниками клетками (как moveOrderInternal);
//   static  — только местность/здания, без юнитов.
// Если dynamic > лимита, а static <= лимита — проход временно перекрыт
// союзниками; это повод подождать, а не сразу бросать цель.

struct AttackPathInfo {
    int dynamicLen = -1;
    int staticLen = -1;
};

AttackPathInfo attackPathToTarget(const SimState& state,
                                  const UnitState& unit, int tx, int ty,
                                  int range, int minRange, int maxLen) {
    AttackPathInfo result;
    if (range <= 0) return result;
    PathGrid dynamicGrid = state.grid;
    PathGrid staticGrid = state.grid;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == unit.id) continue;
        // Идущие союзники не считаются стеной — как в moveOrderInternal.
        if (other.owner == unit.owner &&
            other.action == UnitAction::Move)
            continue;
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (ox < 0 || oy < 0 || ox >= dynamicGrid.width ||
            oy >= dynamicGrid.height)
            continue;
        dynamicGrid.blocked[std::size_t(oy) *
                                std::size_t(dynamicGrid.width) +
                            std::size_t(ox)] = 1;
    }

    const int ux = unit.x / kCellUnits;
    const int uy = unit.y / kCellUnits;

    auto consider = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= dynamicGrid.width ||
            y >= dynamicGrid.height)
            return;
        if (!staticGrid.free(x, y) || !dynamicGrid.free(x, y)) return;
        const std::vector<int> dynPath =
            findPath(dynamicGrid, ux, uy, x, y);
        if (dynPath.empty()) return;
        const int dynLen = int(dynPath.size());
        if (result.dynamicLen < 0 || dynLen < result.dynamicLen)
            result.dynamicLen = dynLen;
        if (dynLen <= maxLen) return;
        // Обход длиннее лимита: проверяем, не перекрыт ли короткий
        // статический проход войсками.
        const std::vector<int> staticPath =
            findPath(staticGrid, ux, uy, x, y);
        if (staticPath.empty()) return;
        const int staticLen = int(staticPath.size());
        if (result.staticLen < 0 || staticLen < result.staticLen)
            result.staticLen = staticLen;
    };

    // Клетки, с которых цель уже в радиусе оружия. Для ближнего боя это
    // соседние клетки; для стрелков — кольцо радиуса оружия.
    for (int dy = -range; dy <= range; ++dy) {
        for (int dx = -range; dx <= range; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int d = std::max(std::abs(dx), std::abs(dy));
            if (d > range || d < minRange) continue;
            consider(tx + dx, ty + dy);
            if (result.dynamicLen >= 0 && result.dynamicLen <= maxLen)
                return result;
        }
    }
    return result;
}

// Есть ли свободная клетка, с которой мечник уже может ударить цель.
bool hasFreeMeleeAttackCell(const SimState& state, const UnitState& unit,
                            const UnitState& target) {
    const int tx = target.x / kCellUnits;
    const int ty = target.y / kCellUnits;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int x = tx + dx;
            const int y = ty + dy;
            if (!state.grid.free(x, y)) continue;
            bool busy = false;
            for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
                 idx = state.nextUnitInCell(idx)) {
                const UnitState& other = state.units[std::size_t(idx)];
                if (other.alive && !other.inside && other.id != unit.id) {
                    busy = true;
                    break;
                }
            }
            if (!busy) return true;
        }
    }
    return false;
}

enum class AutoChaseCheck { Ok, Wait, Stop };

AutoChaseCheck checkAutoChase(const SimState& state, const Content& content,
                              const UnitState& unit, const UnitState& target,
                              int maxLen) {
    if (maxLen <= 0) return AutoChaseCheck::Ok;
    const int range = std::max(1, attackRangeCells(content, unit.type));
    const int ux = unit.x / kCellUnits;
    const int uy = unit.y / kCellUnits;
    const int tx = target.x / kCellUnits;
    const int ty = target.y / kCellUnits;
    const int dist = std::max(std::abs(ux - tx), std::abs(uy - ty));
    // Катапульта не стреляет в мёртвой зоне 0..2.
    const int minRange = isSiegeUnit(content, unit.type) ? 3 : 1;
    if (dist <= range && dist >= minRange) {
        // Стрелок может стрелять с места. Мечнику нужна свободная
        // соседняя клетка; если её нет — считаем обход.
        if (range > 1) return AutoChaseCheck::Ok;
        if (hasFreeMeleeAttackCell(state, unit, target))
            return AutoChaseCheck::Ok;
    }
    const AttackPathInfo info =
        attackPathToTarget(state, unit, tx, ty, range, minRange, maxLen);
    if (info.dynamicLen >= 0 && info.dynamicLen <= maxLen)
        return AutoChaseCheck::Ok;
    // Короткий статический путь, но юниты временно перекрыли проход:
    // подождать и повторить, а не бросать цель навсегда.
    if (info.staticLen >= 0 && info.staticLen <= maxLen)
        return AutoChaseCheck::Wait;
    return AutoChaseCheck::Stop;
}

// Formation-подход: маршрут не должен быть обходом вокруг стены/через
// соседний проход. Сравниваем длину маршрута (сумма шагов между опорными
// клетками) с Chebyshev-дистанцией до цели; небольшой запас — на обычный
// объезд союзника в открытом поле.
bool formationDirectPathOk(SimState& state, const UnitState& u, int gx,
                           int gy) {
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (w <= 0 || h <= 0) return false;
    PathGrid grid = state.grid;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == u.id) continue;
        if (other.owner == u.owner && other.action == UnitAction::Move)
            continue;   // как moveOrderInternal: идущие союзники проходимы
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (ox < 0 || oy < 0 || ox >= w || oy >= h) continue;
        grid.blocked[std::size_t(oy) * std::size_t(w) + std::size_t(ox)] = 1;
    }
    const int sx = u.x / kCellUnits;
    const int sy = u.y / kCellUnits;
    if (sx < 0 || sy < 0 || sx >= w || sy >= h) return false;
    grid.blocked[std::size_t(sy) * std::size_t(w) + std::size_t(sx)] = 0;
    const std::vector<int> path = findPath(grid, sx, sy, gx, gy);
    if (path.empty()) return false;
    int route = 0;
    int px = sx;
    int py = sy;
    for (int cell : path) {
        const int cx = grid.unpackX(cell);
        const int cy = grid.unpackY(cell);
        route += std::max(std::abs(cx - px), std::abs(cy - py));
        px = cx;
        py = cy;
    }
    const int direct = std::max(std::abs(sx - gx), std::abs(sy - gy));
    return route <= direct + 3;
}

// Достижим ли назначенный formation-слот. Свои юниты отряда и идущие
// союзники проходимы; стоящие чужие/враги — нет. Нужна только для случая,
// когда боец уже в радиусе цели: тогда ожидание недостижимого слота не
// должно запрещать атаку из текущей клетки.
bool formationSlotReachable(const SimState& state, const UnitState& u,
                            int gx, int gy) {
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (w <= 0 || h <= 0 || gx < 0 || gy < 0 || gx >= w || gy >= h)
        return false;
    const int sx = u.x / kCellUnits;
    const int sy = u.y / kCellUnits;
    if (sx == gx && sy == gy) return true;
    PathGrid grid = state.grid;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == u.id) continue;
        if (other.owner == u.owner &&
            (other.squadId == u.squadId || other.action == UnitAction::Move))
            continue;
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (ox < 0 || oy < 0 || ox >= w || oy >= h) continue;
        grid.blocked[std::size_t(oy) * std::size_t(w) + std::size_t(ox)] = 1;
    }
    grid.blocked[std::size_t(sy) * std::size_t(w) + std::size_t(sx)] = 0;
    return !findPath(grid, sx, sy, gx, gy).empty();
}

// --- Паника рабочих -------------------------------------------------------
//
// В оригинале (05_БОЙ §3.3, код действия 4) крестьянин вместо атаки
// убегает. Здесь рабочий при появлении вражеского бойца бросает работу и
// уходит за спину ближайшего союзного бойца; если такого нет — прочь от
// врага. Рабочий не втягивается в бой автоматически: явный приказ атаки
// (targetId/targetBuildingId) имеет приоритет.

int chebCells(int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x0 - x1);
    const int dy = std::abs(y0 - y1);
    return dx > dy ? dx : dy;
}

// Ближайший вражеский боец в радиусе: рабочие угрозой не считаются,
// герой — считается, если у него есть удар или выстрел.
int nearestThreatUnit(const SimState& state, const Content& content,
                      const UnitState& worker, int maxDist) {
    int best = -1;
    int bestD = maxDist + 1;
    const int ux = worker.x / kCellUnits;
    const int uy = worker.y / kCellUnits;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.owner == worker.owner ||
            foe.owner == 2)
            continue;
        const std::string role = unitRole(content, foe.type);
        if (role == "worker") continue;
        const UnitStats* st = content.rules.unit(foe.type);
        if (!st || (st->attack <= 0 && st->shotDamage <= 0)) continue;
        const int d = chebCells(ux, uy, foe.x / kCellUnits,
                                foe.y / kCellUnits);
        if (d < bestD) {
            bestD = d;
            best = foe.id;
        }
    }
    return best;
}

bool fleeCellFree(const SimState& state, int x, int y, int ignoreId) {
    if (x < 1 || y < 1 || x >= state.grid.width - 1 ||
        y >= state.grid.height - 1)
        return false;
    if (!state.grid.free(x, y)) return false;
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (other.alive && !other.inside && other.id != ignoreId) return false;
    }
    return true;
}

// Клетка за спиной ближайшего союзного бойца (дальше от врага), иначе —
// подальше от врага по прямой. Возвращает false, если уходить некуда.
bool chooseWorkerFleeCell(const SimState& state, const Content& content,
                          const UnitState& worker, const UnitState& threat,
                          int& outX, int& outY) {
    const int ux = worker.x / kCellUnits;
    const int uy = worker.y / kCellUnits;
    const int tx = threat.x / kCellUnits;
    const int ty = threat.y / kCellUnits;

    const UnitState* ally = nullptr;
    int allyD = 13;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.owner != worker.owner ||
            other.id == worker.id)
            continue;
        const std::string role = unitRole(content, other.type);
        if (role == "worker") continue;
        const UnitStats* st = content.rules.unit(other.type);
        if (!st || (st->attack <= 0 && st->shotDamage <= 0)) continue;
        const int d = chebCells(ux, uy, other.x / kCellUnits,
                                other.y / kCellUnits);
        if (d < allyD) {
            allyD = d;
            ally = &other;
        }
    }

    int bestX = -1;
    int bestY = -1;
    int bestScore = -1;
    auto consider = [&](int x, int y) {
        if (x == ux && y == uy) return;
        if (!fleeCellFree(state, x, y, worker.id)) return;
        const int score = chebCells(x, y, tx, ty) * 16 -
                          chebCells(x, y, ux, uy);
        if (score > bestScore) {
            bestScore = score;
            bestX = x;
            bestY = y;
        }
    };

    if (ally) {
        const int ax = ally->x / kCellUnits;
        const int ay = ally->y / kCellUnits;
        const int dx = (ax > tx) ? 1 : (ax < tx ? -1 : 0);
        const int dy = (ay > ty) ? 1 : (ay < ty ? -1 : 0);
        for (int r = 1; r <= 3; ++r) {
            for (int oy = -r; oy <= r; ++oy) {
                for (int ox = -r; ox <= r; ++ox) {
                    if (std::abs(ox) != r && std::abs(oy) != r) continue;
                    // Клетки «перед» союзником (ближе к врагу) не годятся.
                    if ((dx != 0 || dy != 0) &&
                        (ox * dx + oy * dy) < 0)
                        continue;
                    consider(ax + ox, ay + oy);
                }
            }
        }
    }

    const int dx = (ux > tx) ? 1 : (ux < tx ? -1 : 0);
    const int dy = (uy > ty) ? 1 : (uy < ty ? -1 : 0);
    for (int r = 5; r >= 1; --r)
        consider(ux + dx * r, uy + dy * r);

    if (bestX < 0) return false;
    outX = bestX;
    outY = bestY;
    return true;
}

// Уводит рабочего от угрозы. Явный приказ атаки не перебивает.
bool fleeWorkerFrom(SimState& state, const Content& content, UnitState& worker,
                    int threatId) {
    const UnitState* threat = state.findUnit(threatId);
    if (!threat || !threat->alive || threat->inside) return false;
    if (worker.targetId >= 0 || worker.targetBuildingId >= 0) return false;

    int fx = -1;
    int fy = -1;
    if (!chooseWorkerFleeCell(state, content, worker, *threat, fx, fy)) {
        if (worker.timer <= 0) worker.timer = 15;
        return false;
    }
    worker.retaliateId = -1;
    worker.attackPhase = 0;
    worker.attackTicksLeft = 0;
    // orderMove отменяет добычу/стройку/ремонт, но не сбрасывает груз:
    // рабочий с брёвнами/золотом добежит и сможет сдать его позже.
    if (!orderMove(state, worker.id, fx, fy)) {
        if (worker.timer <= 0) worker.timer = 15;
        return false;
    }
    return true;
}

// Урон удара.
//
// Логика из оригинала (WLIH.A80, gDEFEN): берётся сила удара, затем с
// вероятностью defense/4 она уменьшается вдвое. defense 0..4, поэтому
// при defense = 0 удара не смягчить никогда, при 4 — всегда.
int rollDamage(SimState& state, int force, int defense) {
    if (force <= 0) return 0;
    int damage = force;
    if (defense > 0 && randomBelow(state, 4) < defense)
        damage = (damage + 1) >> 1;   // IMPACT: округление вверх
    return damage > 0 ? damage : 1;
}

// Наносит урон одному юниту с учётом защиты. Возвращает нанесённое.
//
// Побочные эффекты: при смерти юнит становится трупом, при попадании
// запоминает обидчика для ответного удара (или убегает от магии).
int hitUnit(SimState& state, UnitState& target, int force, int byId,
            bool bySpell) {
    if (state.godMode && target.owner == state.playerSide) return 0;
    // «Хрустальная сфера»: цель не может умереть, пока эффект активен.
    if (target.invulnTicks > 0) {
        if (target.hp < 1) target.hp = 1;
        return 0;
    }
    if (target.owner == state.playerSide) {
        state.led[0] = 100;   // тревога
        state.led[3] = 60;    // бой
        state.ledX[0] = state.ledX[3] = target.x / kCellUnits;
        state.ledY[0] = state.ledY[3] = target.y / kCellUnits;
    }
    // Защиту берём из состояния цели: она уже учитывает исследования.
    const int damage = rollDamage(state, force, target.defense);
    if (damage <= 0) return 0;
    target.hp -= damage;
    if (byId >= 0 && target.owner != state.playerSide)
        triggerHelpMe(state, target.owner, target.x / kCellUnits,
                      target.y / kCellUnits, byId, 6, state.aiLevTyp);
    if (target.hp <= 0) {
        if (target.buildType >= 0)
            handoffPrimaryBuilder(
                state, target.id, target.buildId,
                (target.buildSiteX >= 0) ? target.buildSiteX
                                         : target.targetX,
                (target.buildSiteY >= 0) ? target.buildSiteY
                                         : target.targetY);
        target.hp = 0;
        target.alive = false;
        target.action = UnitAction::Dead;
        target.targetId = -1;
        target.targetBuildingId = -1;
        target.attackCellX = -1;
        target.attackCellY = -1;
        target.attackPhase = 0;
        target.attackTicksLeft = 0;
        target.buildType = -1;
        target.buildId = -1;
        target.buildTicksLeft = 0;
        target.repairBuildingId = -1;
        target.harvestX = -1;
        target.harvestY = -1;
        target.inside = false;
        // Труп: вид по типу юнита, время — первая фаза гниения.
        target.corpseView = corpseViewForType(state.corpses, target.type);
        target.corpseTicks = corpsePhaseTicks(state.corpses, target.corpseView);
        if (target.owner != state.playerSide)
            triggerAiRetreat(state, target.owner, target.x / kCellUnits,
                             target.y / kCellUnits);
        state.events.push_back("юнит " + std::to_string(target.id) + " погиб");
        return damage;
    }

    // Ответ: если потерпевший никого не выбрал или его текущая цель далеко,
    // а новый обидчик ударил в упор — переключаемся на него.
    // В режиме «Идти» игрок не разворачивается в контратаку.
    // Явно указанную игроком цель не подменяем: она держится до гибели.
    const bool manualPlayerTarget =
        target.owner == state.playerSide && target.targetId >= 0 &&
        !target.autoTarget;
    if (!manualPlayerTarget && target.stance != UnitStance::MoveOnly) {
        if (target.retaliateId < 0 && target.targetId < 0) {
            target.retaliateId = byId;
        } else if (target.targetId >= 0 && byId >= 0 &&
                   target.targetId != byId) {
            const UnitState* curTarget = state.findUnit(target.targetId);
            const UnitState* newFoe = state.findUnit(byId);
            if (newFoe && newFoe->alive &&
                (!curTarget || !curTarget->alive ||
                 cellChebyshev(target, *curTarget) >
                     cellChebyshev(target, *newFoe))) {
                target.retaliateId = byId;
            }
        }
    }
    // Ответ стороны игрока: все свои в квадрате 3x3 вокруг жертвы
    // немедленно отвечают обидчику (respond/answer в оригинале).
    if (target.owner == state.playerSide) {
        const int tx = target.x / kCellUnits;
        const int ty = target.y / kCellUnits;
        for (UnitState& ally : state.units) {
            if (!ally.alive || ally.id == target.id || ally.owner != target.owner)
                continue;
            if (ally.stance == UnitStance::MoveOnly) continue;
            if (ally.owner == state.playerSide &&
                ally.action == UnitAction::Move &&
                ally.targetId < 0 && ally.targetBuildingId < 0)
                continue;
            const int ax = ally.x / kCellUnits;
            const int ay = ally.y / kCellUnits;
            if (ax < tx - 1 || ax > tx + 1 || ay < ty - 1 || ay > ty + 1)
                continue;
            if (ally.targetId < 0 && ally.retaliateId < 0)
                ally.retaliateId = byId;
        }
    }

    // От заклинания в половине случаев убегают (WLIH.A80, IMPACT: RRCA).
    if (bySpell && randomBelow(state, 2) == 0) {
        if (const UnitState* attacker = state.findUnit(byId)) {
            // Бежим в сторону от обидчика на 4 клетки.
            const int ax = attacker->x / kCellUnits;
            const int ay = attacker->y / kCellUnits;
            const int tx = target.x / kCellUnits;
            const int ty = target.y / kCellUnits;
            const int dx = (tx > ax) ? 1 : (tx < ax ? -1 : 0);
            const int dy = (ty > ay) ? 1 : (ty < ay ? -1 : 0);
            int fx = tx + dx * 4;
            int fy = ty + dy * 4;
            if (!state.grid.free(fx, fy)) {
                fx = tx + dx * 2;
                fy = ty + dy * 2;
            }
            if (state.grid.free(fx, fy)) {
                orderMove(state, target.id, fx, fy);
                target.retaliateId = -1;
            }
        }
    }
    return damage;
}

// Удар по площади: катапульта бьёт по 9 клеткам, в эпицентре втрое.
//
// Логика из оригинала (WLIH.A80): cMPACT обходит 3x3 и вызывает удар по
// каждой клетке, затем по эпицентру бьёт ещё дважды — отсюда «втрое
// больше» из комментария к BFORCE. Бьёт всех, кто не свой.
void hitArea(SimState& state, int owner, int cx, int cy, int force, int byId,
             bool bySpell) {
    (void)owner;
    const std::size_t count = state.units.size();
    for (std::size_t i = 0; i < count; ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.id == byId) continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dx = ux > cx ? ux - cx : cx - ux;
        const int dy = uy > cy ? uy - cy : cy - uy;
        if (dx > 1 || dy > 1) continue;
        const bool center = (dx == 0 && dy == 0);
        // Эпицентр получает три удара, соседние клетки — один.
        hitUnit(state, u, center ? force * 3 : force, byId, bySpell);
    }
}

// Урон частоколу (роль wall): два попадания разрушают секцию.
void damageWallCell(SimState& state, const Content& content, int wx, int wy,
                    int hits) {
    if (wx < 0 || wy < 0 || wx >= content.map.width ||
        wy >= content.map.height)
        return;
    const int tile =
        content.map.tile(std::uint16_t(wx), std::uint16_t(wy));
    const std::vector<int>& walls = content.tileRoles.wall;
    if (std::find(walls.begin(), walls.end(), tile) == walls.end()) return;
    for (const RazedWall& rw : state.razedWalls)
        if (rw.x == wx && rw.y == wy) return;

    const int packed = wy * int(content.map.width) + wx;
    int totalHits = hits;
    bool found = false;
    for (auto& kv : state.wallHits) {
        if (kv.first == packed) {
            kv.second += hits;
            totalHits = kv.second;
            found = true;
            break;
        }
    }
    if (!found) state.wallHits.emplace_back(packed, hits);

    if (totalHits >= 2) {
        for (std::size_t i = 0; i < state.wallHits.size(); ++i) {
            if (state.wallHits[i].first == packed) {
                state.wallHits.erase(state.wallHits.begin() +
                                     std::ptrdiff_t(i));
                break;
            }
        }
        if (!state.grid.blocked.empty() &&
            std::size_t(packed) < state.grid.blocked.size())
            state.grid.blocked[std::size_t(packed)] = 0;
        state.razedWalls.push_back(RazedWall{wx, wy});
        state.events.push_back("частокол разрушен");
    }
}

// Спрайт вспышки на месте попадания по типу снаряда.
int impactSpriteFor(const EffectsData& fx, int projectileType) {
    const char* name = nullptr;
    switch (projectileType) {
        case 6:
        case 10: name = "cat_boom"; break;
        case 11: name = "building_boom"; break;
        case 3:
        case 4:
        case 5:
        case 8: name = "fire_boom_wizard"; break;
        case 9: name = "stars"; break;
        default: break;
    }
    return name ? fx.spriteIndex(name) : -1;
}

int cellDistance(int ax, int ay, int bx, int by) {
    return std::max(std::abs(ax - bx), std::abs(ay - by));
}

bool mageFoeNear(const SimState& state, const UnitState& u, int radius) {
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.owner == u.owner ||
            foe.owner == 2)
            continue;
        if (cellDistance(ux, uy, foe.x / kCellUnits, foe.y / kCellUnits) <=
            radius)
            return true;
    }
    return false;
}

// Изучено ли заклинание по ветке (те же пороги, что в orderSpell).
bool mageSpellResearched(const SimState& state, int side, int spellId) {
    int need = 0;
    int have = 0;
    const SideResearch& rs = state.research[side & 1];
    if (spellId >= 10 && spellId <= 12) {
        need = spellId - 9;
        have = rs.wizard;
    } else if (spellId >= 13 && spellId <= 15) {
        need = spellId - 12;
        have = rs.wizard;
    } else if (spellId >= 16 && spellId <= 18) {
        need = spellId - 15;
        have = rs.cleric;
    } else if (spellId >= 19 && spellId <= 21) {
        need = spellId - 18;
        have = rs.cleric;
    }
    return need <= 0 || have >= need;
}

// Доступно ли AI-магу поддерживающее заклинание. Условия повторяют
// castAiMageSpell, но без броска 1/16: важно, что поддержка возможна.
bool mageSupportAvailable(const SimState& state, const Content& content,
                          const UnitState& u) {
    const int side = u.owner & 1;
    const bool limitsOk = content.limits.valid;
    const SideLimits& lim =
        content.limits.sides[limitsIndexForSide(side, state.playerSide)];
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;

    if (isPriestUnit(content, u.type)) {
        if ((!limitsOk || lim.maxCleric >= 3) && int(u.aiRole) >= 14 &&
            u.mana >= 239 && mageSpellResearched(state, side, 18)) {
            for (const UnitState& ally : state.units) {
                if (!ally.alive || ally.owner != u.owner || ally.id == u.id ||
                    ally.auraTicks > 0)
                    continue;
                const int r = int(ally.aiRole);
                if (r != int(AiRole::Attacker) && (r < 12 || r > 17))
                    continue;
                if (cellDistance(ux, uy, ally.x / kCellUnits,
                                 ally.y / kCellUnits) <= 8)
                    return true;
            }
        }
        if (u.mana >= 60 && mageSpellResearched(state, side, 16)) {
            for (const UnitState& ally : state.units) {
                if (!ally.alive || ally.owner != u.owner) continue;
                const UnitStats* st = content.rules.unit(ally.type);
                if (!st || ally.hp >= st->health - 15) continue;
                if (cellDistance(ux, uy, ally.x / kCellUnits,
                                 ally.y / kCellUnits) <= 8)
                    return true;
            }
        }
        return false;
    }

    if (isWizardUnit(content, u.type)) {
        const bool guard = u.aiRole == AiRole::WizardGuard;
        const bool foeNear = mageFoeNear(state, u, 8);
        if ((!limitsOk || lim.maxWizard >= 3) &&
            (guard || int(u.aiRole) >= 17) && u.mana >= 239 &&
            mageSpellResearched(state, side, u.type == 6 ? 12 : 15))
            return true;
        if ((!limitsOk || lim.maxWizard >= 2) &&
            (guard || int(u.aiRole) >= 16) && foeNear && u.mana >= 120 &&
            mageSpellResearched(state, side, u.type == 6 ? 11 : 14))
            return true;
        if (u.mana >= 60 && (foeNear || u.mana >= 239) &&
            mageSpellResearched(state, side, u.type == 6 ? 10 : 13))
            return true;
    }
    return false;
}

// Нужно ли пропустить авто-сканирование мага в updateCombat.
bool mageSkipsAutoScan(const SimState& state, const Content& content,
                       const UnitState& u) {
    if (u.owner == state.playerSide || !isMageUnit(content, u.type))
        return false;
    switch (state.mageBehavior) {
        case 0: return true;       // A: только поддержка
        case 1:                    // B: поддержка, иначе выстрел
            return mageSupportAvailable(state, content, u);
        case 2:                    // C: стражи поддерживают
            return u.aiRole == AiRole::ClericGuard ||
                   u.aiRole == AiRole::WizardGuard;
        default:
            return mageSupportAvailable(state, content, u);
    }
}

}  // namespace

// Общая точка урона для магии (см. sim_internal.h).
void damageUnit(SimState& state, UnitState& target, int force, int byId,
                bool bySpell) {
    hitUnit(state, target, force, byId, bySpell);
}

void damageArea(SimState& state, int owner, int cx, int cy, int force,
                int byId, bool bySpell) {
    hitArea(state, owner, cx, cy, force, byId, bySpell);
}

// Оживление трупа: приказ магу (WLIH.A80, ZZ19; WWIZARD.A80, itTROO).
//
// Логика:
//   1. Маг должен уметь оживлять (raise_dead в данных).
//   2. Цель должна быть трупом с видом 0..7: создания не поднимаются.
//   3. Маг получает действие Raise и идёт к трупу; применение — в шаге.
//
// Вход: state; casterId — маг; corpseId — труп.
// Выход: true, если приказ принят.
// Отменяет начатое оживление трупа.
//
// Нужно, когда игрок отдал другой приказ: маг перестаёт идти к трупу.
//
// Вход: state; unitId — юнит.
void cancelRaise(SimState& state, int unitId) {
    if (UnitState* u = state.findUnit(unitId)) u->raiseTargetId = -1;
}

bool orderRaise(SimState& state, const Content& content, int casterId,
                int corpseId) {
    UnitState* caster = state.findUnit(casterId);
    UnitState* corpse = state.findUnit(corpseId);
    if (!caster || !corpse) return false;
    if (!caster->alive || corpse->alive) return false;
    if (corpse->corpseView < 0 || corpse->corpseView >= 8) return false;
    // Умеет ли этот тип оживлять вообще (raise_dead в units.json)?
    const UnitStats* st = content.rules.unit(caster->type);
    if (!st || !st->canRaise) return false;

    caster->raiseTargetId = corpseId;
    caster->targetId = -1;
    return true;
}

int attackRangeCells(const Content& content, int type) {    const UnitStats* st = content.rules.unit(type);
    if (!st) return 1;
    // Дальность берётся из данных юнита (attack_range). Значения по
    // умолчанию совпадают с оригиналом: лук 4, осадные 8, магия 5,
    // ближний бой 1.
    if (st->attackRange > 0) return st->attackRange;
    if (st->attackType == "bow") return 4;
    if (st->attackType == "siege") return 8;
    if (st->attackType == "spell") return 5;
    return 1;
}


// Сила удара с учётом исследований стороны.
//
// Логика: воины (мечники, всадники) получают силу из ветки «Клинок»,
// у остальных остаётся значение из данных юнита.
int effectiveForce(const SimState& state, const Content& content,
                   const UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    if (!st) return 0;
    const SideResearch& rs = state.research[u.owner & 1];
    const TechStep blade = techLevelFor(content.tech, "blade", rs.blade);
    const std::string role = unitRole(content, u.type);
    if (role == "hero") {
        if (st->attack <= 0) return 0;
        const int bonus = blade.warriorForce - content.tech.baseWarriorForce;
        return std::max(blade.warriorForce, st->attack + std::max(0, bonus));
    }
    if (role == "warrior" && st->attackType == "melee") {
        const int bonus = blade.warriorForce - content.tech.baseWarriorForce;
        return std::max(blade.warriorForce, st->attack + std::max(0, bonus));
    }
    if (role == "cavalry" || u.type == 17) {
        const int bonus = blade.horsemanForce - content.tech.baseHorsemanForce;
        return std::max(blade.horsemanForce, st->attack + std::max(0, bonus));
    }
    return st->attack;
}

// Сила снаряда с учётом исследований: ветка «Лучники».
int effectiveShot(const SimState& state, const Content& content,
                  const UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    if (!st) return 0;
    // Миссия 114 (W~114.A80): пока враг жив, огонь варлока-босса бьёт на 200.
    if (state.bossPatched && u.type == 15) return 200;
    // Штатный огонь варлока — 2 (BFORCE[4]); в данных shot_damage не задан.
    if (u.type == 15) return 2;
    const SideResearch& rs = state.research[u.owner & 1];
    if (unitRole(content, u.type) == "archer" || st->attackType == "bow") {
        const TechStep arc = techLevelFor(content.tech, "archer", rs.archer);
        const int bonus = arc.shotDamage - content.tech.baseArcherShot;
        return std::max(arc.shotDamage, st->shotDamage + std::max(0, bonus));
    }
    return st->shotDamage;
}

// Защита с учётом исследований: ветка «Щиты» усиливает лучников,
// воинов и конников (как cSHILD в оригинале).
int effectiveDefense(const SimState& state, const Content& content,
                     const UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    if (!st) return 0;
    const SideResearch& rs = state.research[u.owner & 1];
    // DEFENC: все, кого усиливает cSHILD.
    const std::string role = unitRole(content, u.type);
    const bool shielded =
        (role == "archer" || role == "warrior" || role == "cavalry");
    if (!shielded) return st->defense;
    const TechStep sh = techLevelFor(content.tech, "shield", rs.shield);
    return sh.defense > st->defense ? sh.defense : st->defense;
}

// Скорость с учётом исследований стороны («Кони»).
//
// В оригинале (WMISC_6.A80, HvThor) уровни дают скорости 2/3/3/4 (орто)
// и 2/2/3/4 (диагональ). У грюнвера базовая скорость 3, поэтому берём
// максимум между базовой скоростью типа и таблицей технологии.
int effectiveSpeed(const SimState& state, const Content& content,
                   const UnitState& u) {
    const UnitSprite* sp = content.catalog.byId(u.type);
    const int base = unitSpeedPixels(content, u.type);
    const bool rider = (sp && sp->techSpeed) ||
                       (unitRole(content, u.type) == "cavalry" || u.type == 17);
    if (!rider) return base;

    const SideResearch& rs = state.research[u.owner & 1];
    const int lvl = std::clamp(rs.horse, 0, 3);
    if (sp && sp->techSpeed)
        return std::max(base, sp->techSpeedH[lvl]);

    const TechStep horse = techLevelFor(content.tech, "horse", lvl);
    return std::max(base, horse.speed);
}

// Доводит до центра клетки не быстрее maxStep (ограничение скорости шага).
void snapToCellCenterCapped(UnitState& u, int maxStep) {
    const int tx = cellCenter(u.x / kCellUnits);
    const int ty = cellCenter(u.y / kCellUnits);
    u.x += std::clamp(tx - u.x, -maxStep, maxStep);
    u.y += std::clamp(ty - u.y, -maxStep, maxStep);
}

int effectiveDiagSpeed(const SimState& state, const Content& content,
                       const UnitState& u) {    const UnitSprite* sp = content.catalog.byId(u.type);
    const int base = unitDiagSpeedPixels(content, u.type);
    const bool rider = (sp && sp->techSpeed) ||
                       (unitRole(content, u.type) == "cavalry" || u.type == 17);
    if (!rider) return base;

    const SideResearch& rs = state.research[u.owner & 1];
    const int lvl = std::clamp(rs.horse, 0, 3);
    if (sp && sp->techSpeed)
        return std::max(base, sp->techSpeedD[lvl]);

    const TechStep horse = techLevelFor(content.tech, "horse", lvl);
    return std::max(base, horse.speed);
}

bool orderAttack(SimState& state, int attackerId, int targetId, bool force,
                 bool automatic, bool keepFormation) {
    UnitState* attacker = state.findUnit(attackerId);
    UnitState* target = state.findUnit(targetId);
    if (!attacker || !target) return false;
    if (!attacker->alive || !target->alive) return false;
    if (attacker->id == target->id) return false;
    if (!force && attacker->owner == target->owner) return false;

    if (!keepFormation) {
        attacker->groupMove = false;
        attacker->squadId = -1;
        attacker->formationHold = false;
        attacker->formationAnchorX = -1;
        attacker->formationAnchorY = -1;
        attacker->formationSlotX = -1;
        attacker->formationSlotY = -1;
        attacker->formationTargetId = -1;
        clearGroupAttackOrder(*attacker);
        attacker->targetReachTargetId = -1;
        attacker->targetReachState = 0;
    }
    attacker->autoTarget = automatic;
    if (!automatic) {
        // Ручной приказ снимает авто-игнор и счётчик блокировок.
        attacker->autoIgnoreTargetId = -1;
        attacker->autoIgnoreTicks = 0;
        attacker->autoBlockedRetries = 0;
    }

    // Повторный приказ по той же цели не сбрасывает фазу удара: иначе
    // спам кликов обнулял бы перезарядку и ускорял атаку.
    const bool sameTargetAttacking =
        attacker->targetId == targetId &&
        attacker->action == UnitAction::Attack;

    attacker->raiseTargetId = -1;
    attacker->targetId = targetId;
    attacker->targetBuildingId = -1;
    attacker->attackCellX = -1;
    attacker->attackCellY = -1;
    attacker->siegeForced = force;
    if (!sameTargetAttacking) {
        attacker->attackPhase = 0;
        attacker->attackTicksLeft = 0;
    }
    // Если цель далеко — сначала подход; систему боя это не ломает:
    // она сама переключит действие, когда дистанция позволит.
    attacker->action = UnitAction::Attack;
    return true;
}

// Приказ атаковать здание. Описание — в sim.h.
bool orderAttackBuilding(SimState& state, int attackerId, int buildingId,
                         bool keepFormation) {
    UnitState* attacker = state.findUnit(attackerId);
    BuildingState* target = state.findBuilding(buildingId);
    if (!attacker || !target) return false;
    if (!attacker->alive || !target->alive) return false;
    // Шахту нельзя разрушить; свои здания атаковать разрешено (как в оригинале).
    if (target->type == 255) return false;

    // Как и orderAttack: повторный приказ по тому же зданию не сбрасывает
    // фазу удара и перезарядку.
    const bool sameTargetAttacking =
        attacker->targetBuildingId == buildingId &&
        attacker->action == UnitAction::Attack;

    if (!keepFormation) {
        attacker->groupMove = false;
        attacker->squadId = -1;
        attacker->formationHold = false;
        attacker->formationAnchorX = -1;
        attacker->formationAnchorY = -1;
        attacker->formationSlotX = -1;
        attacker->formationSlotY = -1;
        attacker->formationTargetId = -1;
        clearGroupAttackOrder(*attacker);
        attacker->targetReachTargetId = -1;
        attacker->targetReachState = 0;
    }
    attacker->targetId = -1;
    attacker->targetBuildingId = buildingId;
    attacker->attackCellX = -1;
    attacker->attackCellY = -1;
    attacker->siegeForced = false;
    attacker->raiseTargetId = -1;
    attacker->repairBuildingId = -1;
    if (!sameTargetAttacking) {
        attacker->attackPhase = 0;
        attacker->attackTicksLeft = 0;
        attacker->timer = 0;
    }
    attacker->action = UnitAction::Attack;
    return true;
}

// Атака зданий: подход, удары, разрушение.
//
// Урон по зданию — (FORCE + (R & 7)) >> 3 (Глава 05 §3). Каденция — из
// attack_ticks юнита; после удара сбрасывается таймер. Уничтоженное здание
// попадает в razedBuildings: игра уберёт его тайлы с карты, поэтому
// рендер не покажет «мёртвый» дом.
// Эффект и звук разрушения здания.
void spawnBuildingExplosion(SimState& state, const Content& content,
                            const BuildingState& b) {
    state.soundEvents.push_back(2);
    const int si = content.effects.spriteIndex("building_boom");
    if (si < 0) return;
    ShotEffect boom;
    boom.sprite = si;
    const int shift = (b.size == 2) ? 0 : (kCellUnits / 2);
    boom.x0 = boom.x1 = b.cx * kCellUnits + shift;
    boom.y0 = b.cy * kCellUnits + shift;
    // Взрыв плавно поднимается на 18 пикселей и живёт 30 тиков.
    boom.y1 = boom.y0 - 18 * kSubPixel;
    boom.ticks = 0;
    boom.duration = 30;
    boom.frame = 0;
    boom.directional = false;
    boom.isImpact = true;
    state.effects.push_back(boom);
}

// Урон зданию с обработкой разрушения: общий путь для сплеша катапульты.
void damageBuildingById(SimState& state, const Content& content, int id,
                        int dmg) {
    BuildingState* b = state.findBuilding(id);
    if (!b || !b->alive) return;
    if (!(state.godMode && b->owner == state.playerSide)) b->hp -= dmg;
    if (b->owner == state.playerSide) {
        state.led[0] = 100;
        state.led[3] = 60;
        state.ledX[0] = state.ledX[3] = b->cx;
        state.ledY[0] = state.ledY[3] = b->cy;
    }
    if (b->hp > 0) return;
    b->hp = 0;
    b->alive = false;
    if (b->owner == state.playerSide) {
        state.led[2] = 100;
        state.ledX[2] = b->cx;
        state.ledY[2] = b->cy;
    }
    state.razedBuildings.push_back(*b);
    spawnBuildingExplosion(state, content, *b);
    state.events.push_back("здание " + std::to_string(b->id) +
                           " разрушено");
    for (UnitState& other : state.units)
        if (other.targetBuildingId == b->id) {
            other.targetBuildingId = -1;
            if (other.action == UnitAction::Attack)
                other.action = UnitAction::Idle;
            other.attackPhase = 0;
            other.attackTicksLeft = 0;
        }
}

void updateBuildingAttacks(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.targetBuildingId < 0) continue;
        BuildingState* target = state.findBuilding(u.targetBuildingId);
        if (!target || !target->alive) {
            u.targetBuildingId = -1;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            continue;
        }

        const BuildingInfo* targetInfo = content.rules.building(target->type);
        if (target->type == 255 ||
            (targetInfo && targetInfo->key == "mine")) {
            u.targetBuildingId = -1;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            continue;
        }

        const UnitStats* st = content.rules.unit(u.type);
        const int range = std::max(1, attackRangeCells(content, u.type));
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int x0 = target->cx - 1;
        const int y0 = target->cy - 1;
        const int x1 = (target->size >= 3) ? (target->cx + 1) : target->cx;
        const int y1 = (target->size >= 3) ? (target->cy + 1) : target->cy;
        const int dx = (ux < x0) ? (x0 - ux) : (ux > x1 ? (ux - x1) : 0);
        const int dy = (uy < y0) ? (y0 - uy) : (uy > y1 ? (uy - y1) : 0);
        const int dist = std::max(dx, dy);

        // Hold не преследует здание вне радиуса.
        if (u.stance == UnitStance::Hold && dist > range) {
            u.targetBuildingId = -1;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            continue;
        }

        // Катапульта не бьёт в мёртвой зоне 0..2.
        if (isSiegeUnit(content, u.type) && dist <= 2) {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.owner != state.playerSide && u.action != UnitAction::Move) {
                const int tx = target->cx;
                const int ty = target->cy;
                const int rdx = (ux >= tx) ? 1 : -1;
                const int rdy = (uy >= ty) ? 1 : -1;
                const int w = content.map.width > 0 ? content.map.width : 64;
                const int h = content.map.height > 0 ? content.map.height : 64;
                const int rx = std::clamp(ux + rdx * 3, 1, w - 2);
                const int ry = std::clamp(uy + rdy * 3, 1, h - 2);
                const int saved = target->id;
                if (orderMove(state, u.id, rx, ry)) u.targetBuildingId = saved;
            }
            continue;
        }

        if (dist > range) {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.groupMove && u.formationHold) {
                if (u.action == UnitAction::Attack)
                    u.action = UnitAction::Idle;
                continue;
            }
            if (u.action != UnitAction::Move && u.timer <= 0) {
                const int savedBld = target->id;
                const bool keepGroup = u.groupMove;
                const int keepSquad = u.squadId;
                const bool keepHold = u.formationHold;
                const int keepAnchorX = u.formationAnchorX;
                const int keepAnchorY = u.formationAnchorY;
                const int keepSlotX = u.formationSlotX;
                const int keepSlotY = u.formationSlotY;
                const int keepTarget = u.formationTargetId;
                bool ok = true;
                if (u.groupMove &&
                    !formationDirectPathOk(state, u, target->cx, target->cy))
                    ok = false;
                if (ok)
                    ok = moveOrderInternal(state, u.id, target->cx,
                                           target->cy, false);
                if (UnitState* self = state.findUnit(u.id)) {
                    self->groupMove = keepGroup;
                    self->squadId = keepSquad;
                    self->formationHold = keepHold;
                    self->formationAnchorX = keepAnchorX;
                    self->formationAnchorY = keepAnchorY;
                    self->formationSlotX = keepSlotX;
                    self->formationSlotY = keepSlotY;
                    self->formationTargetId = keepTarget;
                }
                if (!ok) {
                    u.timer = 20;
                }
                u.targetBuildingId = savedBld;
            }
            continue;
        }

        if (u.groupMove && !u.formationHold &&
            squadRank(content, u.type) == SquadRank::Front) {
            freezeSquadAtContact(state, u);
        }

        // В ближнем бою доводим до центра клетки плавно, без orderMove:
        // иначе moveOrderInternal мог перенаправить в соседнюю клетку и
        // запустить цикл «подошёл — отшагнул».
        const bool needAlign =
            (u.stance != UnitStance::Hold) &&
            (range == 1 ||
             (u.action == UnitAction::Move && !u.path.empty()));
        if (needAlign && !isExactlyCentered(u) && state.grid.free(ux, uy)) {
            if (u.action == UnitAction::Move) {
                // Сначала останавливаемся в текущей клетке; выравнивание —
                // следующим тиком, без движения и orderMove в том же тике.
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.action = UnitAction::Idle;
                continue;
            }
            snapToCellCenterCapped(u, 2 * kSubPixel);
        }

        if (u.action == UnitAction::Move) {
            // Атака возможна из текущей позиции; snap в центр ломал
            // ограничение скорости шага.
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
        }
        u.action = UnitAction::Attack;

        const int bx = target->cx * kCellUnits + kCellUnits / 2;
        const int by = target->cy * kCellUnits + kCellUnits / 2;
        u.direction = dirBetween(bx - u.x, by - u.y);

        const int strike = (st && st->strikeTicks > 0) ? st->strikeTicks : 1;
        const int baseRecover =
            (st && st->afterStrikeTicks > 0) ? st->afterStrikeTicks : 1;
        const int recover = baseRecover;

        if (u.attackPhase == 0) {
            u.attackPhase = 1;
            u.attackTicksLeft = strike;
        }

        if (u.attackPhase == 1) {
            if (u.attackTicksLeft > 0) {
                --u.attackTicksLeft;
                continue;
            }

            int damage = 0;
            bool delayed = false;
            if (st && st->attackProjectile == 6) {
                const int shot = effectiveShot(state, content, u);
                damage = ((shot + randomBelow(state, 8)) >> 3) +
                         ((shot + randomBelow(state, 8)) >> 3);
                const EffectProjectile* ep = content.effects.projectile(6);
                const int si = ep ? content.effects.spriteIndex(ep->sprite) : -1;
                if (si >= 0) {
                    ShotEffect e;
                    e.sprite = si;
                    e.x0 = u.x;
                    e.y0 = u.y;
                    e.x1 = bx;
                    e.y1 = by;
                    e.duration = 2 * dist + 1;
                    e.direction = u.direction;
                    e.directional = true;
                    e.frame = e.direction & 7;
                    e.impactSprite = impactSpriteFor(content.effects, 6);
                    e.impactBuilding = true;
                    e.impactBuildingId = target->id;
                    e.impactBuildingDamage = damage;
                    // Катапульта бьёт по площади: задевает соседние клетки.
                    e.impactForce = damage;
                    e.impactOwner = u.owner;
                    e.impactArea = true;
                    e.impactBy = u.id;
                    state.effects.push_back(e);
                    delayed = true;
                }
            } else {
                const bool ranged = st && st->attackType != "melee";
                const int force = ranged ? effectiveShot(state, content, u)
                                         : effectiveForce(state, content, u);
                damage = (force + randomBelow(state, 8)) >> 3;
                if (ranged) {
                    if (st && st->soundShot >= 0)
                        state.soundEvents.push_back(st->soundShot);
                } else {
                    const UnitStats* swordSt = content.rules.unit(4);
                    const int swordSnd =
                        (swordSt && swordSt->soundAttack >= 0)
                            ? swordSt->soundAttack
                            : 0;
                    state.soundEvents.push_back(swordSnd);
                }
            }

            u.attackPhase = 2;
            u.attackTicksLeft = recover;
            if (damage <= 0 || delayed) continue;

            if (!(state.godMode && target->owner == state.playerSide)) {
                target->hp -= damage;
            }
            if (target->owner == state.playerSide) {
                state.led[0] = 100;
                state.led[3] = 60;
                state.ledX[0] = state.ledX[3] = target->cx;
                state.ledY[0] = state.ledY[3] = target->cy;
            }
            if (st && st->attackProjectile == 6)
                state.soundEvents.push_back(2);
            if (target->hp <= 0) {
                target->hp = 0;
                target->alive = false;
                if (target->owner == state.playerSide) {
                    state.led[2] = 100;
                    state.ledX[2] = target->cx;
                    state.ledY[2] = target->cy;
                }
                state.razedBuildings.push_back(*target);
                spawnBuildingExplosion(state, content, *target);
                state.events.push_back("здание " +
                                       std::to_string(target->id) +
                                       " разрушено");
                for (UnitState& other : state.units)
                    if (other.targetBuildingId == target->id) {
                        other.targetBuildingId = -1;
                        if (other.action == UnitAction::Attack)
                            other.action = UnitAction::Idle;
                        other.attackPhase = 0;
                        other.attackTicksLeft = 0;
                    }
            }
            continue;
        }

        if (u.attackTicksLeft > 0) --u.attackTicksLeft;
        if (u.attackTicksLeft <= 0) {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
        }
    }
}
// 3.5. Магия: оживление трупов.
//
// Логика оригинала (WLIH.A80, ZZ19): маг подходит к трупу, тратит
// MANA/4 = 60 маны и поднимает скелета (тип 19) на своей стороне.
// Труп исчезает. Создания (вид трупа 8 и выше) не поднимаются.
void updateRaise(SimState& state, const Content& content) {
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.raiseTargetId < 0) continue;
        const UnitStats* st = content.rules.unit(u.type);
        if (!st || !st->canRaise) {
            u.action = UnitAction::Idle;
            u.raiseTargetId = -1;
            continue;
        }

        UnitState* corpse = state.findUnit(u.raiseTargetId);
        if (!corpse || corpse->alive || corpse->corpseView < 0 ||
            corpse->corpseView >= 8) {
            u.action = UnitAction::Idle;
            u.raiseTargetId = -1;
            continue;
        }

        const int dx = std::abs(corpse->x / kCellUnits - u.x / kCellUnits);
        const int dy = std::abs(corpse->y / kCellUnits - u.y / kCellUnits);
        const int dist = dx > dy ? dx : dy;

        if (dist > st->raiseRange || !alignedToCellCenter(u)) {
            // Подходим к трупу. Действие должно остаться Move, иначе
            // система движения не тронет юнита.
            if (u.action != UnitAction::Move)
                orderMove(state, u.id, corpse->x / kCellUnits,
                          corpse->y / kCellUnits);
            continue;
        }
        snapToCellCenter(u);

        if (u.mana < st->raiseMana) {
            state.events.push_back("юнит " + std::to_string(u.id) +
                                   ": мало маны для оживления");
            u.action = UnitAction::Idle;
            u.raiseTargetId = -1;
            continue;
        }

        // Оживляем: тратим ману, убираем труп, ставим скелета.
        u.mana -= st->raiseMana;
        const int cellX = corpse->x / kCellUnits;
        const int cellY = corpse->y / kCellUnits;
        const int owner = u.owner;
        const int corpseId = corpse->id;
        const int casterId = u.id;
        corpse->corpseView = -1;
        corpse->corpseTicks = 0;

        UnitState raised{};
        raised.id = state.nextUnitId++;
        raised.type = 19;                     // скелет (NEWHER с A=19)
        raised.owner = owner;
        raised.x = cellCenter(cellX);
        raised.y = cellCenter(cellY);
        raised.direction = randomBelow(state, 8);
        if (const UnitStats* rs = content.rules.unit(raised.type)) {
            raised.hp = rs->health;
            raised.mana = rs->mana;
            raised.defense = rs->defense;
        }
        raised.alive = true;
        raised.action = UnitAction::Idle;
        state.units.push_back(raised);

        state.events.push_back("труп " + std::to_string(corpseId) +
                               " оживлён: скелет " +
                               std::to_string(raised.id));
        if (UnitState* caster = state.findUnit(casterId)) {
            caster->action = UnitAction::Idle;
            caster->raiseTargetId = -1;
        }
    }
}

// 4. Бой.
//
// Логика:
//   1. Юнит с целью (targetId) — либо идёт к ней, либо бьёт.
//   2. Вне дистанции: один раз отдаём приказ идти к клетке цели и не
//      трогаем его, пока юнит в пути (иначе маршрут пересчитывался бы
//      каждый тик и юнит стоял бы на месте).
//   3. В дистанции: останавливаемся, замах (strike_ticks), удар,
//      восстановление (after_strike_ticks). У стрелков замаха нет.
// Ответный удар: кто получил и никого не выбрал — бьёт обидчика.
// Охрана: свободный юнит сам нападает на врага, который подошёл ближе
// радиуса охраны (ksSCAN). Без этого создания на карте стояли бы
// неподвижно, даже когда к ним подходят вплотную.
// Приказ катапульте бить по площади. Описание — в sim.h.
bool orderAttackArea(SimState& state, const Content& content, int attackerId,
                     int cx, int cy, bool force) {
    if (cx < 0 || cy < 0 || cx >= content.map.width ||
        cy >= content.map.height)
        return false;
    UnitState* attacker = state.findUnit(attackerId);
    if (!attacker || !attacker->alive) return false;
    if (!isSiegeUnit(content, attacker->type)) return false;

    if (attacker->harvestX >= 0) cancelHarvest(state, attackerId);
    attacker->raiseTargetId = -1;
    attacker->targetId = -1;
    attacker->targetBuildingId = -1;
    attacker->attackCellX = cx;
    attacker->attackCellY = cy;
    attacker->siegeForced = force;
    attacker->attackPhase = 0;
    attacker->attackTicksLeft = 0;
    attacker->action = UnitAction::Attack;
    return true;
}

namespace {

// Урон по площади 3x3 в точке (cx, cy), включая частокол.
void strikeArea(SimState& state, const Content& content, int owner, int cx,
                int cy, int force, int byId) {
    hitArea(state, owner, cx, cy, force, byId, false);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            damageWallCell(state, content, cx + dx, cy + dy,
                           (dx == 0 && dy == 0) ? 3 : 1);
}

bool chooseSiegeAim(const SimState& state, const Content& content,
                    const UnitState& attacker, int targetX, int targetY,
                    int& outX, int& outY);

}  // namespace

void updateAreaAttacks(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.attackCellX < 0 || u.attackCellY < 0) continue;
        if (!isSiegeUnit(content, u.type)) {
            u.attackCellX = -1;
            u.attackCellY = -1;
            continue;
        }

        const UnitStats* st = content.rules.unit(u.type);
        const int range = attackRangeCells(content, u.type);
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int dist = std::max(std::abs(ux - u.attackCellX),
                                  std::abs(uy - u.attackCellY));

        if (dist <= 2) {
            if (u.action != UnitAction::Move &&
                u.stance != UnitStance::Hold) {
                const int dx = (ux >= u.attackCellX) ? 1 : -1;
                const int dy = (uy >= u.attackCellY) ? 1 : -1;
                const int rx = std::clamp(ux + dx * 3, 0,
                                          int(content.map.width) - 1);
                const int ry = std::clamp(uy + dy * 3, 0,
                                          int(content.map.height) - 1);
                const int savedX = u.attackCellX;
                const int savedY = u.attackCellY;
                moveOrderInternal(state, u.id, rx, ry, false);
                u.attackCellX = savedX;
                u.attackCellY = savedY;
            }
            continue;
        }

        if (dist > range || !alignedToCellCenter(u)) {
            if (u.action != UnitAction::Move) {
                const int savedX = u.attackCellX;
                const int savedY = u.attackCellY;
                moveOrderInternal(state, u.id, savedX, savedY, false);
                u.attackCellX = savedX;
                u.attackCellY = savedY;
            }
            continue;
        }

        if (u.action == UnitAction::Move) {
            snapToCellCenter(u);
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
        }
        u.action = UnitAction::Attack;

        const int tx = u.attackCellX * kCellUnits + kCellUnits / 2;
        const int ty = u.attackCellY * kCellUnits + kCellUnits / 2;
        u.direction = dirBetween(tx - u.x, ty - u.y);

        const int strike = (st && st->strikeTicks > 0) ? st->strikeTicks : 0;
        const int baseRecover =
            (st && st->afterStrikeTicks > 0) ? st->afterStrikeTicks : 1;
        // Ближний бой: не чаще одного удара примерно в 0.3 с.
        const int recover = (!st || st->attackType == "melee")
                                ? std::max(baseRecover, 14)
                                : baseRecover;

        if (u.attackPhase == 0) {
            u.attackPhase = 1;
            u.attackTicksLeft = strike;
            if (strike > 0) continue;
        }

        if (u.attackPhase == 1) {
            if (u.attackTicksLeft > 0) {
                --u.attackTicksLeft;
                continue;
            }

            int aimX = u.attackCellX;
            int aimY = u.attackCellY;
            if (!chooseSiegeAim(state, content, u, u.attackCellX,
                                u.attackCellY, aimX, aimY)) {
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                continue;
            }
            u.attackCellX = aimX;
            u.attackCellY = aimY;

            const int force = effectiveShot(state, content, u);
            if (st && st->soundShot >= 0)
                state.soundEvents.push_back(st->soundShot);

            const EffectProjectile* ep = content.effects.projectile(6);
            const int si = ep ? content.effects.spriteIndex(ep->sprite) : -1;
            if (si >= 0) {
                ShotEffect e;
                e.sprite = si;
                e.x0 = u.x;
                e.y0 = u.y;
                e.x1 = aimX * kCellUnits + kCellUnits / 2;
                e.y1 = aimY * kCellUnits + kCellUnits / 2;
                e.duration = 2 * dist + 1;
                e.direction = u.direction;
                e.directional = true;
                e.frame = e.direction & 7;
                e.impactSprite = impactSpriteFor(content.effects, 6);
                e.impactArea = true;
                e.impactForce = force;
                e.impactOwner = u.owner;
                e.impactBy = u.id;
                state.effects.push_back(e);
            } else {
                strikeArea(state, content, u.owner, aimX, aimY, force, u.id);
                state.soundEvents.push_back(2);
            }

            u.attackPhase = 2;
            u.attackTicksLeft = recover;
            continue;
        }

        if (u.attackTicksLeft > 0)
            --u.attackTicksLeft;
        else {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
        }
    }
}

namespace {

int formationEngagementRadius(const Content& content, const UnitState& u) {
    const int weapon = std::max(1, attackRangeCells(content, u.type));
    return std::max(weapon + 2, 6);
}

std::vector<int> reachBfs(const PathGrid& grid, int sx, int sy) {
    const int w = grid.width;
    const int h = grid.height;
    std::vector<int> dist(std::size_t(w) * std::size_t(h), -1);
    if (w <= 0 || h <= 0 || sx < 0 || sy < 0 || sx >= w || sy >= h)
        return dist;
    const int start = grid.pack(sx, sy);
    dist[std::size_t(start)] = 0;
    std::vector<int> queue;
    queue.push_back(start);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = grid.unpackX(cur);
        const int cy = grid.unpackY(cur);
        const int d = dist[std::size_t(cur)];
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!grid.free(cx + dirDx(dir), cy) ||
                 !grid.free(cx, cy + dirDy(dir))))
                continue;
            const int next = grid.pack(nx, ny);
            if (dist[std::size_t(next)] >= 0) continue;
            dist[std::size_t(next)] = d + 1;
            queue.push_back(next);
        }
    }
    return dist;
}

bool attackCellOccupied(const SimState& state, int x, int y, int selfId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == selfId) continue;
        if (other.x / kCellUnits == x && other.y / kCellUnits == y) return true;
    }
    return false;
}

// Достижимость общей цели для каждого участника. Базовая сетка — карта и
// враги; динамическая дополнительно содержит стоящих посторонних союзников.
// Постоянные препятствия карты длинный обход не запрещают; ограничение
// kFormationMaxDetourTiles применяется только к дополнительному обходу
// временных союзников.
std::vector<unsigned char> computeSquadReachability(
    const SimState& state, const Content& content, const UnitState& target,
    const std::vector<UnitState*>& members) {
    std::vector<unsigned char> result(members.size(), 3);
    if (members.empty() || state.grid.width <= 0 || state.grid.height <= 0)
        return result;
    const int owner = members.front()->owner;
    std::vector<char> isMember(
        state.nextUnitId > 0 ? std::size_t(state.nextUnitId) : 0, 0);
    for (const UnitState* m : members)
        if (m->id >= 0 && std::size_t(m->id) < isMember.size())
            isMember[std::size_t(m->id)] = 1;
    PathGrid base = state.grid;
    PathGrid dynamic = state.grid;
    const int tx = target.x / kCellUnits;
    const int ty = target.y / kCellUnits;
    auto block = [](PathGrid& g, int x, int y) {
        if (x < 0 || y < 0 || x >= g.width || y >= g.height) return;
        g.blocked[std::size_t(y) * std::size_t(g.width) +
                  std::size_t(x)] = 1;
    };
    block(base, tx, ty);
    block(dynamic, tx, ty);
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == target.id) continue;
        if (other.id >= 0 && std::size_t(other.id) < isMember.size() &&
            isMember[std::size_t(other.id)])
            continue;
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (other.owner != owner) {
            block(base, ox, oy);
            block(dynamic, ox, oy);
        } else if (other.action != UnitAction::Move) {
            block(dynamic, ox, oy);
        }
    }
    for (std::size_t i = 0; i < members.size(); ++i) {
        const UnitState& m = *members[i];
        const int ux = m.x / kCellUnits;
        const int uy = m.y / kCellUnits;
        const std::vector<int> baseDist = reachBfs(base, ux, uy);
        const std::vector<int> dynamicDist = reachBfs(dynamic, ux, uy);
        const int range = std::max(1, attackRangeCells(content, m.type));
        const int minRange = isSiegeUnit(content, m.type) ? 3 : 1;
        bool anyBase = false;
        bool reachable = false;
        for (int dy = -range; dy <= range && !reachable; ++dy) {
            for (int dx = -range; dx <= range; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int d = std::max(std::abs(dx), std::abs(dy));
                if (d < minRange || d > range) continue;
                const int x = tx + dx;
                const int y = ty + dy;
                if (x < 0 || y < 0 || x >= base.width || y >= base.height)
                    continue;
                if (!state.grid.free(x, y)) continue;
                if (attackCellOccupied(state, x, y, m.id)) continue;
                const int idx = y * base.width + x;
                const int bd = baseDist[std::size_t(idx)];
                if (bd < 0) continue;
                anyBase = true;
                const int dd = dynamicDist[std::size_t(idx)];
                if (dd >= 0 && dd - bd <= kFormationMaxDetourTiles) {
                    reachable = true;
                    break;
                }
            }
        }
        result[i] = reachable ? 1 : (anyBase ? 2 : 3);
    }
    return result;
}

// Перевыбор ближайшей цели для formation-юнита, который уже держит строй.
// Не трогаем тех, кто ещё идёт в свой слот, и атакующих здание.
void updateFormationTargets(SimState& state, const Content& content) {
    std::vector<int> squads;
    for (const UnitState& u : state.units) {
        if (!u.alive || !u.groupMove || !u.formationHold ||
            u.squadId < 0 || u.action == UnitAction::Move ||
            u.targetBuildingId >= 0 || u.siegeForced ||
            u.stance == UnitStance::MoveOnly)
            continue;
        if (std::find(squads.begin(), squads.end(), u.squadId) ==
            squads.end())
            squads.push_back(u.squadId);
    }
    for (int squad : squads) {
        std::vector<UnitState*> members;
        int maxRadius = 0;
        int owner = -1;
        for (UnitState& u : state.units) {
            if (!u.alive || !u.groupMove || !u.formationHold ||
                u.squadId != squad || u.action == UnitAction::Move ||
                u.targetBuildingId >= 0 || u.siegeForced ||
                u.stance == UnitStance::MoveOnly)
                continue;
            members.push_back(&u);
            maxRadius = std::max(maxRadius, formationEngagementRadius(content, u));
            owner = u.owner;
        }
        if (members.empty()) continue;
        auto hostile = [&](const UnitState& foe) {
            return foe.alive && !foe.inside && foe.owner != owner &&
                   foe.owner != 2;
        };
        auto distanceToSquadFront = [&](const UnitState& foe) {
            int best = 1 << 30;
            bool haveFront = false;
            for (const UnitState* member : members) {
                if (squadRank(content, member->type) != SquadRank::Front)
                    continue;
                haveFront = true;
                best = std::min(best, cellChebyshev(*member, foe));
            }
            if (!haveFront) {
                for (const UnitState* member : members)
                    best = std::min(best, cellChebyshev(*member, foe));
            }
            return best;
        };
        std::vector<const UnitState*> candidates;
        for (const UnitState& foe : state.units)
            if (hostile(foe)) candidates.push_back(&foe);
        std::sort(candidates.begin(), candidates.end(),
                  [&](const UnitState* a, const UnitState* b) {
                      const int da = distanceToSquadFront(*a);
                      const int db = distanceToSquadFront(*b);
                      if (da != db) return da < db;
                      return a->id < b->id;
                  });
        int preferred = -1;
        for (const UnitState* member : members)
            if (member->formationTargetId >= 0) {
                const UnitState* foe =
                    state.findUnit(member->formationTargetId);
                if (foe && hostile(*foe)) preferred = foe->id;
                break;
            }
        if (preferred < 0) {
            int bestVotes = 0;
            for (const UnitState* member : members) {
                if (member->targetId < 0) continue;
                const UnitState* foe = state.findUnit(member->targetId);
                if (!foe || !hostile(*foe)) continue;
                int votes = 0;
                for (const UnitState* other : members)
                    if (other->targetId == foe->id) ++votes;
                if (votes > bestVotes ||
                    (votes == bestVotes && foe->id < preferred)) {
                    bestVotes = votes;
                    preferred = foe->id;
                }
            }
        }
        auto cacheValid = [&](const UnitState& target) {
            const int tx = target.x / kCellUnits;
            const int ty = target.y / kCellUnits;
            for (const UnitState* member : members) {
                if (member->targetReachTargetId != target.id ||
                    member->targetReachX != tx ||
                    member->targetReachY != ty ||
                    state.tick - member->targetReachTick >= 15)
                    return false;
            }
            return true;
        };
        auto cachedStates = [&]() {
            std::vector<unsigned char> out;
            out.reserve(members.size());
            for (const UnitState* member : members)
                out.push_back(member->targetReachState);
            return out;
        };
        // Возвращает число участников, которые могут атаковать цель.
        // -1 — цель уже мертва/не hostile.
        auto evaluate = [&](int id, std::vector<unsigned char>& out) -> int {
            const UnitState* target = state.findUnit(id);
            if (!target || !hostile(*target)) return -1;
            if (cacheValid(*target)) {
                out = cachedStates();
            } else {
                out = computeSquadReachability(state, content, *target,
                                               members);
            }
            int reachable = 0;
            for (unsigned char s : out)
                if (s == 1) ++reachable;
            return reachable;
        };
        int primary = -1;
        std::vector<unsigned char> primaryStates;
        // Ближайшая достижимая цель в зоне контакта. Именно её раньше
        // выбирал пер-юнитный поиск; центроид больше не участвует.
        int attempted = 0;
        for (const UnitState* candidate : candidates) {
            if (distanceToSquadFront(*candidate) > maxRadius) break;
            std::vector<unsigned char> states;
            const int count = evaluate(candidate->id, states);
            ++attempted;
            if (count > 0) {
                primary = candidate->id;
                primaryStates = states;
                break;
            }
            if (attempted >= 8) break;
        }
        if (primary < 0 && preferred >= 0) {
            // Цель пока недостижима для всех: сохраняем её как ориентир для
            // подхода/ожидания, чтобы отряд не терял приказ.
            std::vector<unsigned char> states;
            evaluate(preferred, states);
            primary = preferred;
            primaryStates = states;
        }
        if (primary < 0) {
            for (const UnitState* candidate : candidates) {
                if (distanceToSquadFront(*candidate) > maxRadius) break;
                std::vector<unsigned char> states;
                evaluate(candidate->id, states);
                primary = candidate->id;
                primaryStates = states;
                break;
            }
        }
        if (primary >= 0) {
            const UnitState* target = state.findUnit(primary);
            if (target) {
                const int tx = target->x / kCellUnits;
                const int ty = target->y / kCellUnits;
                for (std::size_t i = 0; i < members.size(); ++i) {
                    members[i]->formationTargetId = primary;
                    members[i]->targetReachTargetId = primary;
                    members[i]->targetReachX = tx;
                    members[i]->targetReachY = ty;
                    members[i]->targetReachTick = state.tick;
                    members[i]->targetReachState =
                        i < primaryStates.size() ? primaryStates[i] : 3;
                }
            }
        } else {
            for (UnitState* member : members) member->formationTargetId = -1;
        }
        for (UnitState* member : members) {
            const UnitState* current =
                member->targetId >= 0 ? state.findUnit(member->targetId)
                                      : nullptr;
            if (primary < 0) {
                if (current) {
                    member->targetId = -1;
                    member->autoTarget = false;
                    if (member->action == UnitAction::Attack)
                        member->action = UnitAction::Idle;
                    member->attackPhase = 0;
                    member->attackTicksLeft = 0;
                }
                continue;
            }
            int target = primary;
            const UnitState* mainTarget = state.findUnit(primary);
            const std::size_t memberIndex = std::size_t(
                std::find(members.begin(), members.end(), member) -
                members.begin());
            const unsigned char reach =
                memberIndex < primaryStates.size()
                    ? primaryStates[memberIndex]
                    : 3;
            const int weapon =
                std::max(1, attackRangeCells(content, member->type));
            const int minRange = isSiegeUnit(content, member->type) ? 3 : 1;
            auto canAttackNow = [&](const UnitState& foe) {
                const int d = cellChebyshev(*member, foe);
                return d >= minRange && d <= weapon;
            };
            if (reach != 1 && mainTarget) {
                // Заблокированный/дальний юнит временно бьёт доступную
                // другую цель, не меняя общую цель отряда.
                int fallback = -1;
                int fallbackDist = 1 << 30;
                if (current && hostile(*current) && current->id != primary &&
                    canAttackNow(*current)) {
                    fallback = current->id;
                    fallbackDist = cellChebyshev(*member, *current);
                }
                for (const UnitState& foe : state.units) {
                    if (!hostile(foe) || foe.id == primary) continue;
                    if (!canAttackNow(foe)) continue;
                    const int d = cellChebyshev(*member, foe);
                    if (fallback < 0 || d < fallbackDist ||
                        (d == fallbackDist && foe.id < fallback)) {
                        fallback = foe.id;
                        fallbackDist = d;
                    }
                }
                if (fallback >= 0) target = fallback;
            }
            if (target >= 0 && !member->siegeForced &&
                isSiegeUnit(content, member->type) &&
                state.siegeBehavior != 1) {
                const UnitState* aimed = state.findUnit(target);
                int ax = 0;
                int ay = 0;
                if (aimed &&
                    !chooseSiegeAim(state, content, *member,
                                    aimed->x / kCellUnits,
                                    aimed->y / kCellUnits, ax, ay)) {
                    // Исходную цель нельзя обстрелять без риска для своих:
                    // ищем любую другую цель, которой можно навредить.
                    int alt = -1;
                    int altDist = 1 << 30;
                    for (const UnitState& foe : state.units) {
                        if (!hostile(foe) || foe.id == target) continue;
                        if (!chooseSiegeAim(state, content, *member,
                                            foe.x / kCellUnits,
                                            foe.y / kCellUnits, ax, ay))
                            continue;
                        const int d = cellChebyshev(*member, foe);
                        if (alt < 0 || d < altDist ||
                            (d == altDist && foe.id < alt)) {
                            alt = foe.id;
                            altDist = d;
                        }
                    }
                    if (alt >= 0) target = alt;
                }
            }
            if (member->targetId != target) {
                member->targetId = target;
                member->autoTarget = true;
                member->attackPhase = 0;
                member->attackTicksLeft = 0;
                if (member->action == UnitAction::Attack)
                    member->action = UnitAction::Idle;
            }
        }
    }
}

// Можно ли этим юнитом ударить цель уже из текущей клетки.
bool manualAttackInRange(const Content& content, const UnitState& u,
                         const UnitState& foe) {
    const int range = std::max(1, attackRangeCells(content, u.type));
    const int minRange = isSiegeUnit(content, u.type) ? 3 : 1;
    const int d = cellChebyshev(u, foe);
    return d >= minRange && d <= range;
}

bool cellFreeForStand(const SimState& state, const UnitState& u, int x,
                      int y) {
    if (!state.grid.free(x, y)) return false;
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == u.id) continue;
        return false;
    }
    return true;
}

// Ближайшая к точке цели достижимая клетка для ближнего боя.
bool findClosestMeleeApproachCell(const SimState& state, const UnitState& u,
                                  int tx, int ty, int& outX, int& outY) {
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (w <= 0 || h <= 0) return false;
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    const int maxR = std::max(w, h);
    for (int r = 1; r <= maxR; ++r) {
        int bestMove = 1 << 30;
        bool found = false;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                const int x = tx + dx;
                const int y = ty + dy;
                if (!cellFreeForStand(state, u, x, y)) continue;
                bool reserved = false;
                for (const UnitState& other : state.units) {
                    if (!other.alive || other.inside ||
                        other.id == u.id || !other.groupAttackActive)
                        continue;
                    if (other.groupAttackMoveTargetId == u.formationTargetId &&
                        other.groupAttackMoveX == x &&
                        other.groupAttackMoveY == y) {
                        reserved = true;
                        break;
                    }
                }
                if (reserved) continue;
                const int moveDist =
                    std::abs(x - ux) + std::abs(y - uy);
                if (moveDist >= bestMove) continue;
                if (!formationSlotReachable(state, u, x, y)) continue;
                bestMove = moveDist;
                outX = x;
                outY = y;
                found = true;
            }
        }
        if (found) return true;
    }
    return false;
}

// Достижимая клетка в радиусе стрельбы по цели.
bool findRangedFiringCell(const SimState& state, const Content& content,
                          const UnitState& u, const UnitState& target,
                          int& outX, int& outY) {
    const int range = std::max(1, attackRangeCells(content, u.type));
    const int minRange = isSiegeUnit(content, u.type) ? 3 : 1;
    const int tx = target.x / kCellUnits;
    const int ty = target.y / kCellUnits;
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    struct Candidate {
        int x;
        int y;
        int moveDist;
    };
    std::vector<Candidate> candidates;
    for (int dy = -range; dy <= range; ++dy) {
        for (int dx = -range; dx <= range; ++dx) {
            const int d = std::max(std::abs(dx), std::abs(dy));
            if (d < minRange || d > range) continue;
            const int x = tx + dx;
            const int y = ty + dy;
            if (!cellFreeForStand(state, u, x, y)) continue;
            candidates.push_back(
                Candidate{x, y, std::abs(x - ux) + std::abs(y - uy)});
        }
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.moveDist != b.moveDist)
                      return a.moveDist < b.moveDist;
                  if (a.x != b.x) return a.x < b.x;
                  return a.y < b.y;
              });
    for (const Candidate& c : candidates) {
        bool reserved = false;
        for (const UnitState& other : state.units) {
            if (!other.alive || other.inside || other.id == u.id ||
                !other.groupAttackActive)
                continue;
            if (other.groupAttackMoveTargetId == target.id &&
                other.groupAttackMoveX == c.x &&
                other.groupAttackMoveY == c.y) {
                reserved = true;
                break;
            }
        }
        if (reserved) continue;
        if (!formationSlotReachable(state, u, c.x, c.y)) continue;
        outX = c.x;
        outY = c.y;
        return true;
    }
    return false;
}

bool ensureRangedPosition(SimState& state, const Content& content,
                          UnitState& u, const UnitState& target,
                          int& outX, int& outY) {
    const int tx = target.x / kCellUnits;
    const int ty = target.y / kCellUnits;
    if (u.groupAttackMoveTargetId == target.id &&
        u.groupAttackMoveTargetX == tx &&
        u.groupAttackMoveTargetY == ty &&
        state.tick - u.groupAttackMoveTick < 15) {
        if (u.groupAttackMoveX >= 0 && u.groupAttackMoveY >= 0 &&
            cellFreeForStand(state, u, u.groupAttackMoveX,
                             u.groupAttackMoveY)) {
            outX = u.groupAttackMoveX;
            outY = u.groupAttackMoveY;
            return true;
        }
        if (u.groupAttackMoveX < 0) return false;
    }
    int x = -1;
    int y = -1;
    const bool found =
        findRangedFiringCell(state, content, u, target, x, y);
    u.groupAttackMoveTargetId = target.id;
    u.groupAttackMoveTargetX = tx;
    u.groupAttackMoveTargetY = ty;
    u.groupAttackMoveTick = state.tick;
    u.groupAttackMoveX = found ? x : -1;
    u.groupAttackMoveY = found ? y : -1;
    if (found) {
        outX = x;
        outY = y;
    }
    return found;
}

int findNearestAttackableEnemy(const SimState& state, const Content& content,
                               const UnitState& u, int excludeId) {
    int best = -1;
    int bestDist = 1 << 30;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.id == u.id ||
            foe.id == excludeId || foe.owner == u.owner ||
            foe.owner == 2)
            continue;
        if (!manualAttackInRange(content, u, foe)) continue;
        const int d = cellChebyshev(u, foe);
        if (d < bestDist || (d == bestDist && foe.id < best)) {
            bestDist = d;
            best = foe.id;
        }
    }
    return best;
}

int findNearestHostileUnit(const SimState& state, const UnitState& u) {
    int best = -1;
    int bestDist = 1 << 30;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.id == u.id ||
            foe.owner == u.owner || foe.owner == 2)
            continue;
        const int d = cellChebyshev(u, foe);
        if (d < bestDist || (d == bestDist && foe.id < best)) {
            bestDist = d;
            best = foe.id;
        }
    }
    return best;
}

int findNearestRangedFallback(SimState& state, const Content& content,
                              UnitState& u, int excludeId, int& outX,
                              int& outY) {
    struct Candidate {
        int id;
        int dist;
    };
    std::vector<Candidate> candidates;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.id == u.id ||
            foe.id == excludeId || foe.owner == u.owner ||
            foe.owner == 2)
            continue;
        candidates.push_back(
            Candidate{foe.id, cellChebyshev(u, foe)});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.dist != b.dist) return a.dist < b.dist;
                  return a.id < b.id;
              });
    for (const Candidate& c : candidates) {
        const UnitState* foe = state.findUnit(c.id);
        if (!foe) continue;
        if (findRangedFiringCell(state, content, u, *foe, outX, outY))
            return c.id;
    }
    return -1;
}

bool moveGroupAttackTo(SimState& state, UnitState& u, int x, int y) {
    const bool active = u.groupAttackActive;
    const bool atPoint = u.groupAttackAtPoint;
    const int primary = u.formationTargetId;
    const int targetId = u.targetId;
    const bool autoTarget = u.autoTarget;
    const int moveX = u.groupAttackMoveX;
    const int moveY = u.groupAttackMoveY;
    const int moveTargetId = u.groupAttackMoveTargetId;
    const int moveTargetX = u.groupAttackMoveTargetX;
    const int moveTargetY = u.groupAttackMoveTargetY;
    const int moveTick = u.groupAttackMoveTick;
    const bool ok = orderMove(state, u.id, x, y);
    if (UnitState* now = state.findUnit(u.id)) {
        now->groupAttackActive = active;
        now->groupAttackAtPoint = atPoint;
        now->formationTargetId = primary;
        now->targetId = targetId;
        now->autoTarget = autoTarget;
        now->groupAttackMoveX = moveX;
        now->groupAttackMoveY = moveY;
        now->groupAttackMoveTargetId = moveTargetId;
        now->groupAttackMoveTargetX = moveTargetX;
        now->groupAttackMoveTargetY = moveTargetY;
        now->groupAttackMoveTick = moveTick;
    }
    return ok;
}

void waitGroupAttackTarget(UnitState& u) {
    u.action = UnitAction::Idle;
    u.path.clear();
    u.pathIndex = 0;
    u.targetX = -1;
    u.targetY = -1;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.timer = 15;
}

void resetGroupMoveCache(UnitState& u) {
    u.groupAttackMoveX = -1;
    u.groupAttackMoveY = -1;
    u.groupAttackMoveTargetId = -1;
    u.groupAttackMoveTargetX = -1;
    u.groupAttackMoveTargetY = -1;
    u.groupAttackMoveTick = -1000000;
}

void setManualAttackTarget(UnitState& u, int targetId) {
    u.targetId = targetId;
    u.autoTarget = false;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.action = UnitAction::Idle;
    u.path.clear();
    u.pathIndex = 0;
    u.targetX = -1;
    u.targetY = -1;
    u.stuckTicks = 0;
    u.timer = 0;
}

// Групповой приказ атаки по юниту. Сначала боец идёт к точке/позиции
// приоритетной цели. Если цель недостижима, только после подхода бьёт
// доступного соседа. Уже начатый бой мечник добивает до смерти, если
// приказ не был повторён.
void updateManualAttackTargets(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != state.playerSide ||
            !u.groupAttackActive || u.stance == UnitStance::Hold)
            continue;
        const UnitState* primary =
            u.formationTargetId >= 0
                ? state.findUnit(u.formationTargetId)
                : nullptr;
        const bool melee = attackRangeCells(content, u.type) <= 1;
        if (!primary || !primary->alive) {
            const UnitState* current =
                u.targetId >= 0 ? state.findUnit(u.targetId) : nullptr;
            const bool keepFight =
                melee && current && current->alive && !current->inside;
            if (keepFight) {
                // Цель погибла, но мечник ещё добивает текущий бой.
                // После его окончания он тоже возьмёт ближайшего врага.
                u.formationTargetId = -1;
                u.groupAttackAtPoint = false;
                resetGroupMoveCache(u);
                u.autoTarget = false;
                continue;
            }
            // Цель погибла: каждый боец берёт ближайшего противника,
            // независимо от обычного радиуса автоскана.
            const int nearest = findNearestHostileUnit(state, u);
            if (nearest >= 0) {
                u.action = UnitAction::Idle;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.timer = 0;
                u.stuckTicks = 0;
                orderAttack(state, u.id, nearest, false, true, false);
                continue;
            }
            u.groupAttackActive = false;
            u.groupAttackAtPoint = false;
            u.formationTargetId = -1;
            resetGroupMoveCache(u);
            u.targetId = -1;
            u.autoTarget = false;
            u.action = UnitAction::Idle;
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
            u.timer = 0;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            continue;
        }

        UnitState* current =
            u.targetId >= 0 ? state.findUnit(u.targetId) : nullptr;
        if (!current || !current->alive || current->inside) {
            setManualAttackTarget(u, primary->id);
            u.groupAttackAtPoint = false;
        }

        if (melee) {
            // Текущий бой (не приоритетная цель) — добиваем до смерти.
            if (u.targetId != primary->id) continue;
            if (manualAttackInRange(content, u, *primary)) {
                u.groupAttackAtPoint = true;
                u.timer = 0;
                continue;
            }
            const int tx = primary->x / kCellUnits;
            const int ty = primary->y / kCellUnits;
            const bool cacheMatches =
                u.groupAttackMoveTargetId == primary->id &&
                u.groupAttackMoveTargetX == tx &&
                u.groupAttackMoveTargetY == ty &&
                u.groupAttackMoveX >= 0 && u.groupAttackMoveY >= 0 &&
                cellFreeForStand(state, u, u.groupAttackMoveX,
                                 u.groupAttackMoveY);
            if (!cacheMatches) {
                int ax = -1;
                int ay = -1;
                if (!findClosestMeleeApproachCell(state, u, tx, ty, ax,
                                                 ay)) {
                    waitGroupAttackTarget(u);
                    continue;
                }
                u.groupAttackMoveX = ax;
                u.groupAttackMoveY = ay;
                u.groupAttackMoveTargetId = primary->id;
                u.groupAttackMoveTargetX = tx;
                u.groupAttackMoveTargetY = ty;
                u.groupAttackMoveTick = state.tick;
                u.groupAttackAtPoint = false;
            }
            if (u.action == UnitAction::Move &&
                u.targetX == u.groupAttackMoveX &&
                u.targetY == u.groupAttackMoveY)
                continue;
            if (u.x / kCellUnits == u.groupAttackMoveX &&
                u.y / kCellUnits == u.groupAttackMoveY) {
                u.groupAttackAtPoint = true;
            } else {
                if (!moveGroupAttackTo(state, u, u.groupAttackMoveX,
                                       u.groupAttackMoveY)) {
                    resetGroupMoveCache(u);
                    waitGroupAttackTarget(u);
                    continue;
                }
                u.groupAttackAtPoint = false;
                continue;
            }
            // Дошли до ближайшей точки, цель всё ещё недоступна —
            // бьём любого врага, которого можно достать отсюда.
            const int fallback =
                findNearestAttackableEnemy(state, content, u, primary->id);
            if (fallback >= 0) {
                setManualAttackTarget(u, fallback);
                u.groupAttackAtPoint = true;
            } else {
                waitGroupAttackTarget(u);
            }
            continue;
        }

        // Дальний бой: текущий бой не защищает цель от смены.
        if (manualAttackInRange(content, u, *primary)) {
            if (u.targetId != primary->id)
                setManualAttackTarget(u, primary->id);
            u.groupAttackAtPoint = true;
            u.timer = 0;
            continue;
        }
        int px = -1;
        int py = -1;
        if (u.action == UnitAction::Move &&
            u.groupAttackMoveTargetId == primary->id &&
            u.groupAttackMoveTargetX == primary->x / kCellUnits &&
            u.groupAttackMoveTargetY == primary->y / kCellUnits &&
            u.groupAttackMoveX >= 0 && u.groupAttackMoveY >= 0 &&
            u.targetX == u.groupAttackMoveX &&
            u.targetY == u.groupAttackMoveY)
            continue;
        const bool primaryPos =
            ensureRangedPosition(state, content, u, *primary, px, py);
        if (primaryPos) {
            if (u.targetId != primary->id) {
                setManualAttackTarget(u, primary->id);
                u.groupAttackAtPoint = false;
            }
            if (u.action == UnitAction::Move && u.targetX == px &&
                u.targetY == py)
                continue;
            if (u.x / kCellUnits == px && u.y / kCellUnits == py) {
                u.groupAttackAtPoint = true;
                u.timer = 0;
                continue;
            }
            if (!moveGroupAttackTo(state, u, px, py)) {
                resetGroupMoveCache(u);
                waitGroupAttackTarget(u);
                continue;
            }
            u.groupAttackAtPoint = false;
            continue;
        }

        // Позиции для приоритетной цели нет: переходим на ближайшую
        // цель, для которой позиция для стрельбы существует.
        if (u.targetId == primary->id) {
            int fx = -1;
            int fy = -1;
            const int fallback = findNearestRangedFallback(
                state, content, u, primary->id, fx, fy);
            if (fallback < 0) {
                waitGroupAttackTarget(u);
                continue;
            }
            setManualAttackTarget(u, fallback);
            u.groupAttackAtPoint = false;
            continue;
        }
        current = state.findUnit(u.targetId);
        if (!current || !current->alive || current->inside) continue;
        if (manualAttackInRange(content, u, *current)) {
            u.groupAttackAtPoint = true;
            u.timer = 0;
            continue;
        }
        if (u.action == UnitAction::Move &&
            u.groupAttackMoveTargetId == current->id &&
            u.groupAttackMoveTargetX == current->x / kCellUnits &&
            u.groupAttackMoveTargetY == current->y / kCellUnits &&
            u.groupAttackMoveX >= 0 && u.groupAttackMoveY >= 0 &&
            u.targetX == u.groupAttackMoveX &&
            u.targetY == u.groupAttackMoveY)
            continue;
        int fx = -1;
        int fy = -1;
        if (!ensureRangedPosition(state, content, u, *current, fx, fy)) {
            waitGroupAttackTarget(u);
            continue;
        }
        if (u.action == UnitAction::Move && u.targetX == fx &&
            u.targetY == fy)
            continue;
        if (u.x / kCellUnits == fx && u.y / kCellUnits == fy) {
            u.groupAttackAtPoint = true;
            u.timer = 0;
            continue;
        }
        if (!moveGroupAttackTo(state, u, fx, fy)) {
            resetGroupMoveCache(u);
            waitGroupAttackTarget(u);
            continue;
        }
        u.groupAttackAtPoint = false;
    }
}

// Есть ли союзник (кроме самого стрелка) в 3x3 вокруг клетки прицела.
bool siegeAllyInBlast(const SimState& state, const UnitState& attacker,
                      int cx, int cy) {
    for (const UnitState& ally : state.units) {
        if (!ally.alive || ally.owner != attacker.owner ||
            ally.id == attacker.id)
            continue;
        const int ax = ally.x / kCellUnits;
        const int ay = ally.y / kCellUnits;
        if (std::abs(ax - cx) <= 1 && std::abs(ay - cy) <= 1) return true;
    }
    return false;
}

int siegeHostilesInBlast(const SimState& state, int owner, int cx, int cy) {
    int count = 0;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.owner == owner || other.owner == 2)
            continue;
        const int ox = other.x / kCellUnits;
        const int oy = other.y / kCellUnits;
        if (std::abs(ox - cx) <= 1 && std::abs(oy - cy) <= 1) ++count;
    }
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner == owner || b.owner == 2) continue;
        const int x0 = b.cx - 1;
        const int y0 = b.cy - 1;
        const int x1 = (b.size >= 3) ? (b.cx + 1) : b.cx;
        const int y1 = (b.size >= 3) ? (b.cy + 1) : b.cy;
        for (int y = cy - 1; y <= cy + 1; ++y)
            for (int x = cx - 1; x <= cx + 1; ++x)
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
                    ++count;
                    y = cy + 2;
                    break;
                }
    }
    return count;
}

// Выбирает клетку прицела. Режимы: 0 — безопасно рядом, 1 — по своим,
// 2 — не стрелять, если в 3x3 есть свои. Ручной приказ force игнорирует режим.
bool chooseSiegeAim(const SimState& state, const Content& content,
                    const UnitState& attacker, int targetX, int targetY,
                    int& outX, int& outY) {
    const int range = std::max(1, attackRangeCells(content, attacker.type));
    const int ux = attacker.x / kCellUnits;
    const int uy = attacker.y / kCellUnits;
    const int mode = attacker.siegeForced ? 1 : state.siegeBehavior;
    const int w = content.map.width;
    const int h = content.map.height;
    auto validCell = [&](int cx, int cy) {
        if (cx < 0 || cy < 0 || cx >= w || cy >= h) return false;
        const int d = std::max(std::abs(ux - cx), std::abs(uy - cy));
        if (d < 3 || d > range) return false;
        if (mode != 1 && siegeAllyInBlast(state, attacker, cx, cy))
            return false;
        return true;
    };
    if (mode == 1) {
        outX = targetX;
        outY = targetY;
        return true;
    }
    if (mode == 2) {
        if (validCell(targetX, targetY) &&
            !siegeAllyInBlast(state, attacker, targetX, targetY)) {
            outX = targetX;
            outY = targetY;
            return true;
        }
        return false;
    }
    // Игрок/ИИ указал клетку без союзников в зоне: безопасный режим не должен
    // отказываться от выстрела только потому, что в этот момент там нет
    // врагов (например, огонь по местности/частоколу).
    if (validCell(targetX, targetY)) {
        outX = targetX;
        outY = targetY;
        return true;
    }
    int bestX = targetX;
    int bestY = targetY;
    int bestScore = -1;
    for (int oy = -3; oy <= 3; ++oy) {
        for (int ox = -3; ox <= 3; ++ox) {
            const int cx = targetX + ox;
            const int cy = targetY + oy;
            if (!validCell(cx, cy)) continue;
            const int hostiles = siegeHostilesInBlast(state, attacker.owner, cx,
                                                      cy);
            if (hostiles <= 0) continue;
            // Сначала цели, накрывающие исходную цель, затем количество
            // врагов в зоне, затем минимальное смещение прицела.
            const int coversTarget =
                (std::abs(cx - targetX) <= 1 && std::abs(cy - targetY) <= 1)
                    ? 1
                    : 0;
            const int score = coversTarget * 1000 + hostiles * 20 -
                              (std::abs(ox) + std::abs(oy));
            if (score > bestScore) {
                bestScore = score;
                bestX = cx;
                bestY = cy;
            }
        }
    }
    if (bestScore < 0) return false;
    outX = bestX;
    outY = bestY;
    return true;
}

// Охраняющая катапульта может отойти в пределах лимита от поста, чтобы
// найти безопасную позицию для стрельбы. В строю она двигается только
// вместе с отрядом, поэтому данный helper применим лишь к одиночному Guard.
bool trySiegeGuardReposition(SimState& state, const Content& content,
                             UnitState& u, int targetX, int targetY) {
    if (u.owner != state.playerSide || u.stance != UnitStance::Guard ||
        u.groupMove || u.siegeForced || state.siegeBehavior != 0 ||
        !isSiegeUnit(content, u.type))
        return false;
    int tx = 0;
    int ty = 0;
    if (chooseSiegeAim(state, content, u, targetX, targetY, tx, ty))
        return false;   // с текущей позиции стрелять уже безопасно
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    int baseX = u.guardX >= 0 ? u.guardX : ux;
    int baseY = u.guardY >= 0 ? u.guardY : uy;
    if (u.guardX < 0 || u.guardY < 0) {
        u.guardX = baseX;
        u.guardY = baseY;
    }
    const int limit = state.siegeRepositionLimit;
    if (limit <= 0) return false;
    int bestX = -1;
    int bestY = -1;
    int bestDist = 1 << 30;
    for (int dy = -limit; dy <= limit; ++dy) {
        for (int dx = -limit; dx <= limit; ++dx) {
            const int nx = baseX + dx;
            const int ny = baseY + dy;
            if (nx == ux && ny == uy) continue;
            if (!state.grid.free(nx, ny)) continue;
            bool busy = false;
            for (const UnitState& other : state.units) {
                if (!other.alive || other.inside || other.id == u.id) continue;
                if (other.x / kCellUnits == nx &&
                    other.y / kCellUnits == ny) {
                    busy = true;
                    break;
                }
            }
            if (busy) continue;
            UnitState tmp = u;
            tmp.x = nx * kCellUnits + kCellUnits / 2;
            tmp.y = ny * kCellUnits + kCellUnits / 2;
            int ax = 0;
            int ay = 0;
            if (!chooseSiegeAim(state, content, tmp, targetX, targetY, ax, ay))
                continue;
            const int d = std::max(std::abs(nx - ux), std::abs(ny - uy));
            if (d < bestDist) {
                bestDist = d;
                bestX = nx;
                bestY = ny;
            }
        }
    }
    if (bestX < 0) return false;
    const int savedTarget = u.targetId;
    const int savedBuilding = u.targetBuildingId;
    const bool savedAuto = u.autoTarget;
    const int savedCellX = u.attackCellX;
    const int savedCellY = u.attackCellY;
    const bool ok = orderMove(state, u.id, bestX, bestY);
    if (UnitState* now = state.findUnit(u.id)) {
        now->targetId = savedTarget;
        now->targetBuildingId = savedBuilding;
        now->autoTarget = savedAuto;
        now->attackCellX = savedCellX;
        now->attackCellY = savedCellY;
        now->stance = UnitStance::Guard;
    }
    return ok;
}

}  // namespace

void updateCombat(SimState& state, const Content& content) {
    // Паника рабочих: вражеский боец в 5 клетках отменяет текущую работу.
    // Проверяем не каждый тик и не каждого рабочего, чтобы не сканировать
    // всех врагов на большом хозяйстве; прямой удар обрабатывается ниже.
    for (UnitState& u : state.units) {
        if (!u.alive || u.inside) continue;
        if (unitRole(content, u.type) != "worker") continue;
        if (u.targetId >= 0 || u.targetBuildingId >= 0) continue;
        if (u.action == UnitAction::Move || u.timer > 0) continue;
        if (((state.tick + u.id) & 3) != 0) continue;
        const int threat = nearestThreatUnit(state, content, u, 5);
        if (threat >= 0) fleeWorkerFrom(state, content, u, threat);
    }

    updateFormationTargets(state, content);
    updateManualAttackTargets(state, content);

    for (UnitState& u : state.units) {
        if (!u.alive || u.targetId >= 0) continue;
        // Рабочий не ищет цель сам: он убегает (см. панику выше), а бьёт
        // только по явному приказу игрока (targetId задан).
        if (unitRole(content, u.type) == "worker") continue;
        if (u.owner == 2) continue;   // нейтралы/пленные не атакуют первыми
        if (u.stance == UnitStance::MoveOnly) continue;
        // После остановки/временного ожидания не перехватываем цель
        // каждый тик; timer выставляет авто-преследование.
        if (u.timer > 0) continue;
        // Юниты игрока при ручном приказе движения (Move) не отвлекаются на врагов
        // по пути, чтобы можно было отступать; боевые юниты ИИ реагируют и на ходу.
        const bool aiMoving =
            (u.action == UnitAction::Move && u.owner != state.playerSide &&
             u.targetBuildingId < 0 &&
             unitRole(content, u.type) != "worker");
        if (u.action != UnitAction::Idle && !aiMoving) continue;
        const UnitStats* st = content.rules.unit(u.type);
        if (!st || (st->attack <= 0 && st->shotDamage <= 0)) continue;
        // Настройка поведения AI-магов: поддержка/роль/обычный выстрел.
        if (mageSkipsAutoScan(state, content, u)) continue;
        // Радиус обнаружения: у ИИ — ksSCAN типа цели, у игрока — sSCAN.
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int weaponRange =
            std::max(1, attackRangeCells(content, u.type));

        // P4.3 (ARvsKT): на высокой сложности лучник ИИ в 2 клетках от
        // вражеской катапульты выбирает её целью раньше остальных.
        if (u.owner != state.playerSide && state.aiDifficult &&
            st->attackType == "bow") {
            int siege = -1;
            int siegeD = 1 << 30;
            for (const UnitState& foe : state.units) {
                if (!foe.alive || foe.inside || foe.owner == u.owner ||
                    foe.owner == 2)
                    continue;
                if (!isSiegeUnit(content, foe.type)) continue;
                const int d = std::max(std::abs(ux - foe.x / kCellUnits),
                                       std::abs(uy - foe.y / kCellUnits));
                if (d <= 2 && d < siegeD) {
                    siegeD = d;
                    siege = foe.id;
                }
            }
            if (siege >= 0) {
                orderAttack(state, u.id, siege);
                continue;
            }
        }

        int best = -1;
        int bestD = 0;
        for (const UnitState& foe : state.units) {
            if (!foe.alive || foe.inside || foe.owner == u.owner ||
                foe.owner == 2)
                continue;
            // У ИИ радиус зависит от роли: охрана — ksSCAN типа цели,
            // атакующие — 9, маги — 11 (P2.3).
            int reach = st->scan > 0 ? st->scan : 2;
            if (u.stance == UnitStance::Hold) reach = weaponRange;
            if (u.groupMove && u.formationHold)
                reach = formationEngagementRadius(content, u);
            if (u.owner != state.playerSide) {
                const UnitStats* foeSt = content.rules.unit(foe.type);
                if (isMageUnit(content, u.type))
                    reach = 11;
                else if (u.aiRole == AiRole::Attacker ||
                         int(u.aiRole) >= 12)
                    reach = 9;
                else {
                    const int rawScan = (foeSt && foeSt->guardScan > 0)
                                            ? foeSt->guardScan
                                            : 4;
                    // Патрули замечают рабочих на дорогах и подходах к
                    // рудникам: минимум 6 клеток вместо 4.
                    reach = std::max(6, rawScan);
                }
            }
            const int fx = foe.x / kCellUnits;
            const int fy = foe.y / kCellUnits;
            const int dx = ux > fx ? ux - fx : fx - ux;
            const int dy = uy > fy ? uy - fy : fy - uy;
            const int d = dx > dy ? dx : dy;
            if (d > reach) continue;
            // После длинного обхода цель на короткое время игнорируется.
            // Если она снова в радиусе оружия — можно стрелять.
            if (foe.id == u.autoIgnoreTargetId && u.autoIgnoreTicks > 0 &&
                d > weaponRange)
                continue;
            if (best < 0 || d < bestD) {
                best = foe.id;
                bestD = d;
            }
        }
        if (best >= 0 && u.owner == state.playerSide &&
            state.attackerLimitAutoChase) {
            const UnitState* target = state.findUnit(best);
            if (target) {
                const AutoChaseCheck check = checkAutoChase(
                    state, content, u, *target, state.attackerAutoChaseLimit);
                if (check == AutoChaseCheck::Wait) {
                    ++u.autoBlockedRetries;
                    u.timer = 15;
                    if (u.autoBlockedRetries >= 3) {
                        u.autoIgnoreTargetId = best;
                        u.autoIgnoreTicks = 60;
                        u.autoBlockedRetries = 0;
                    } else {
                        u.autoIgnoreTargetId = best;
                        u.autoIgnoreTicks = 15;
                    }
                    continue;
                }
                if (check == AutoChaseCheck::Stop) {
                    u.autoIgnoreTargetId = best;
                    u.autoIgnoreTicks = 60;
                    u.autoBlockedRetries = 0;
                    continue;
                }
                u.autoBlockedRetries = 0;
            }
        }
        if (best >= 0)
            orderAttack(state, u.id, best, false,
                        u.owner == state.playerSide, u.groupMove);
    }

    for (UnitState& u : state.units) {
        if (!u.alive || u.retaliateId < 0) continue;
        const int foe = u.retaliateId;
        u.retaliateId = -1;
        // Явно указанную игроком цель держим до гибели: ответный удар
        // не должен переключать бойца на другого врага.
        if (u.owner == state.playerSide && u.targetId >= 0 &&
            !u.autoTarget)
            continue;
        // Рабочий не отвечает ударом, а убегает; явный приказ атаки
        // (targetId/targetBuildingId) остаётся в силе.
        if (unitRole(content, u.type) == "worker") {
            if (u.targetId < 0 && u.targetBuildingId < 0 &&
                u.stance != UnitStance::MoveOnly)
                fleeWorkerFrom(state, content, u, foe);
            continue;
        }
        if (u.stance == UnitStance::MoveOnly) continue;
        if (u.stance == UnitStance::Hold) {
            const UnitState* f = state.findUnit(foe);
            const int weaponRange =
                std::max(1, attackRangeCells(content, u.type));
            if (!f || !f->alive || cellChebyshev(u, *f) > weaponRange)
                continue;
        }
        if (u.owner == state.playerSide && u.action == UnitAction::Move &&
            u.targetId < 0 && u.targetBuildingId < 0)
            continue;
        if (u.targetId == foe) continue;
        orderAttack(state, u.id, foe, false, false, u.groupMove);
    }

    for (UnitState& u : state.units) {
        if (!u.alive || u.targetId < 0) continue;

        UnitState* target = state.findUnit(u.targetId);
        // Для ИИ цель, ушедшая в рудник, становится недоступной; игрок
        // сохраняет прежнее поведение (катапульта может бить по клетке).
        if (!target || !target->alive ||
            (target->inside && u.owner != state.playerSide)) {
            u.targetId = -1;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            // Рабочий спрятался в шахте: охрана не разворачивается мгновенно,
            // а ждёт выхода/следующую цель. Старый маршрут к цели сбрасываем,
            // иначе охранник продолжит идти в её сторону.
            if (u.owner != state.playerSide && u.aiRole == AiRole::Guard) {
                u.timer = 45;
                u.action = UnitAction::Idle;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
            }
            if (u.owner == state.playerSide && !u.autoTarget) {
                // Явная цель погибла: сбрасываем старый маршрут к ней,
                // чтобы на следующем тике можно было выбрать новую цель.
                u.action = UnitAction::Idle;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
            }
            continue;
        }

        // Охрана не уходит далеко от своей клетки: если цель убежала
        // больше чем на 8 клеток, бой прекращается и начинается возврат.
        if (u.stance == UnitStance::Guard && u.guardX >= 0 &&
            u.guardY >= 0) {
            const int gx = u.guardX;
            const int gy = u.guardY;
            const int tx = target->x / kCellUnits;
            const int ty = target->y / kCellUnits;
            const int gd = std::max(std::abs(gx - tx), std::abs(gy - ty));
            if (gd > 8) {
                u.targetId = -1;
                u.targetBuildingId = -1;
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.action = UnitAction::Idle;
                continue;
            }
        }

        if (u.autoTarget && u.owner == state.playerSide &&
            state.attackerLimitAutoChase) {
            const int rangeNow =
                std::max(1, attackRangeCells(content, u.type));
            const int ux = u.x / kCellUnits;
            const int uy = u.y / kCellUnits;
            const int tx = target->x / kCellUnits;
            const int ty = target->y / kCellUnits;
            const int dist = std::max(std::abs(ux - tx), std::abs(uy - ty));
            if (u.timer > 0 && dist > rangeNow) {
                // Ждём, пока освободится позиция атаки.
                continue;
            }
            const AutoChaseCheck chase = checkAutoChase(
                state, content, u, *target, state.attackerAutoChaseLimit);
            if (chase == AutoChaseCheck::Wait) {
                ++u.autoBlockedRetries;
                u.timer = 15;
                u.action = UnitAction::Idle;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                if (u.autoBlockedRetries >= 3) {
                    u.autoIgnoreTargetId = u.targetId;
                    u.autoIgnoreTicks = 60;
                    u.autoBlockedRetries = 0;
                    u.targetId = -1;
                    u.autoTarget = false;
                }
                continue;
            }
            if (chase == AutoChaseCheck::Stop) {
                u.autoIgnoreTargetId = u.targetId;
                u.autoIgnoreTicks = 60;
                u.autoBlockedRetries = 0;
                u.targetId = -1;
                u.autoTarget = false;
                u.action = UnitAction::Idle;
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                continue;
            }
            u.autoBlockedRetries = 0;
        }

        const UnitStats* st = content.rules.unit(u.type);
        int range = attackRangeCells(content, u.type);
        // KATrng (Глава 08 §7): на высокой сложности дальность катапульты ИИ = 6.
        if (u.owner != state.playerSide && state.aiDifficult &&
            isSiegeUnit(content, u.type) && range > 6) {
            range = 6;
        }
        int dist = cellChebyshev(u, *target);
        const int tx = target->x / kCellUnits;
        const int ty = target->y / kCellUnits;
        if (trySiegeGuardReposition(state, content, u, tx, ty)) continue;

        // Свободная и не зарезервированная союзниками клетка у врага.
        auto pickAttackCell = [&](int enemyCx, int enemyCy, int& outX,
                                  int& outY) -> bool {
            int bestDist = 1 << 30;
            const int ux = u.x / kCellUnits;
            const int uy = u.y / kCellUnits;
            bool found = false;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = enemyCx + dx;
                    const int ny = enemyCy + dy;
                    if (!state.grid.free(nx, ny)) continue;

                    bool busy = false;
                    for (const UnitState& other : state.units) {
                        if (!other.alive || other.inside || other.id == u.id)
                            continue;
                        if (other.x / kCellUnits == nx &&
                            other.y / kCellUnits == ny) {
                            busy = true;
                            break;
                        }
                        if (other.owner == u.owner &&
                            other.action == UnitAction::Move &&
                            other.targetX == nx && other.targetY == ny) {
                            busy = true;
                            break;
                        }
                    }
                    if (busy) continue;
                    if (!formationSlotReachable(state, u, nx, ny))
                        continue;

                    const int d = std::abs(nx - ux) + std::abs(ny - uy);
                    if (d < bestDist) {
                        bestDist = d;
                        outX = nx;
                        outY = ny;
                        found = true;
                    }
                }
            }
            return found;
        };

        const bool manualPlayerTarget =
            u.owner == state.playerSide && u.targetId >= 0 &&
            !u.autoTarget;
        if (dist > range && range == 1 && !manualPlayerTarget) {
            int dummyX = 0;
            int dummyY = 0;
            const bool targetHasSlot =
                pickAttackCell(tx, ty, dummyX, dummyY);
            int altEnemy = -1;
            int altDist = 1 << 30;

            for (const UnitState& nearFoe : state.units) {
                if (!nearFoe.alive || nearFoe.inside ||
                    nearFoe.owner == u.owner || nearFoe.owner == 2)
                    continue;
                const int nd = cellChebyshev(u, nearFoe);
                if (nd <= range) {
                    u.targetId = nearFoe.id;
                    target = state.findUnit(u.targetId);
                    dist = nd;
                    altEnemy = -1;
                    break;
                }
                if (!u.groupMove && (!targetHasSlot || u.stuckTicks > 6) &&
                    nearFoe.id != target->id && nd <= 6 && nd < altDist) {
                    int ax = 0;
                    int ay = 0;
                    if (pickAttackCell(nearFoe.x / kCellUnits,
                                       nearFoe.y / kCellUnits, ax, ay)) {
                        altDist = nd;
                        altEnemy = nearFoe.id;
                    }
                }
            }
            if (altEnemy >= 0) {
                u.targetId = altEnemy;
                target = state.findUnit(u.targetId);
                dist = cellChebyshev(u, *target);
                u.stuckTicks = 0;
                u.path.clear();
                u.pathIndex = 0;
                if (u.action == UnitAction::Move)
                    u.action = UnitAction::Idle;
            }
        }

        // Катапульта (7, 16): мёртвая зона 0..2 клетки.
        if (isSiegeUnit(content, u.type) && dist <= 2) {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.owner != state.playerSide && u.action != UnitAction::Move) {
                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                const int tx = target->x / kCellUnits;
                const int ty = target->y / kCellUnits;
                const int dx = (ux >= tx) ? 1 : -1;
                const int dy = (uy >= ty) ? 1 : -1;
                const int w = content.map.width > 0 ? content.map.width : 64;
                const int h = content.map.height > 0 ? content.map.height : 64;
                const int rx = std::clamp(ux + dx * 3, 1, w - 2);
                const int ry = std::clamp(uy + dy * 3, 1, h - 2);
                const int saved = target->id;
                if (orderMove(state, u.id, rx, ry)) u.targetId = saved;
            }
            continue;
        }

        const bool isMeleeRange = (range == 1);
        const bool isHold = (u.stance == UnitStance::Hold);

        // Hold не преследует цель за пределами радиуса оружия.
        if (isHold && dist > range) {
            u.targetId = -1;
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            continue;
        }
        if (dist > range) {
            // Formation-юнит после прибытия/контакта держит строй: не
            // подходит к цели самостоятельно, но идущий в свой слот не
            // останавливаем и цель не сбрасываем.
            if (u.groupMove && u.formationHold) {
                // Передний formation-боец может сделать короткий дошаг,
                // если цель отошла на 1–2 клетки и путь к ней прямой.
                // formationHold при этом не снимаем: отряд остаётся в
                // строю, а задний не получает свободное преследование.
                // За идущей целью не гонимся: ждём, пока она остановится
                // недалеко от якоря.
                const int targetX = target->x / kCellUnits;
                const int targetY = target->y / kCellUnits;
                const bool targetLeftAnchor =
                    u.formationAnchorX >= 0 &&
                    u.formationAnchorY >= 0 &&
                    (u.formationAnchorX != targetX ||
                     u.formationAnchorY != targetY);
                const bool anchorNearTarget =
                    u.formationAnchorX >= 0 &&
                    u.formationAnchorY >= 0 &&
                    std::max(std::abs(u.formationAnchorX - targetX),
                             std::abs(u.formationAnchorY - targetY)) <=
                        range + 2;
                const bool frontShortStep =
                    u.action == UnitAction::Attack &&
                    target->action != UnitAction::Move &&
                    targetLeftAnchor && anchorNearTarget &&
                    u.formationSlotX >= 0 && u.formationSlotY >= 0 &&
                    u.x / kCellUnits == u.formationSlotX &&
                    u.y / kCellUnits == u.formationSlotY &&
                    squadRank(content, u.type) == SquadRank::Front &&
                    dist <= range + 2 &&
                    formationDirectPathOk(state, u, targetX, targetY);
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                if (u.action == UnitAction::Attack)
                    u.action = UnitAction::Idle;
                if (!frontShortStep) continue;
            }
            // Подход: приказ отдаётся один раз; после застревания в заторе
            // ждём u.timer, чтобы не дёргаться каждые 7 тиков.
            if (u.action != UnitAction::Move && u.timer <= 0) {
                const int curTx = target->x / kCellUnits;
                const int curTy = target->y / kCellUnits;
                int goalX = curTx;
                int goalY = curTy;
                if (isMeleeRange) {
                    if (!pickAttackCell(curTx, curTy, goalX, goalY)) {
                        if (dist <= 2) {
                            // Рядом с целью, но все клетки удара заняты или
                            // недостижимы: ждём, а не остаёмся в Attack.
                            u.action = UnitAction::Idle;
                            u.timer = 15;
                            u.path.clear();
                            u.pathIndex = 0;
                            u.targetX = -1;
                            u.targetY = -1;
                            continue;
                        }
                    }
                }
                auto orderExact = [&](int gx, int gy) -> bool {
                    const bool keepGroup = u.groupMove;
                    const int keepSquad = u.squadId;
                    const bool keepHold = u.formationHold;
                    const int keepAnchorX = u.formationAnchorX;
                    const int keepAnchorY = u.formationAnchorY;
                    const int keepSlotX = u.formationSlotX;
                    const int keepSlotY = u.formationSlotY;
                    const int keepTarget = u.formationTargetId;
                    const bool keepGroupAttack = u.groupAttackActive;
                    const bool keepAtPoint = u.groupAttackAtPoint;
                    const int keepMoveX = u.groupAttackMoveX;
                    const int keepMoveY = u.groupAttackMoveY;
                    const int keepMoveTargetId = u.groupAttackMoveTargetId;
                    const int keepMoveTargetX = u.groupAttackMoveTargetX;
                    const int keepMoveTargetY = u.groupAttackMoveTargetY;
                    const int keepMoveTick = u.groupAttackMoveTick;
                    const bool ok = orderMove(state, u.id, gx, gy);
                    if (UnitState* self = state.findUnit(u.id)) {
                        self->groupMove = keepGroup;
                        self->squadId = keepSquad;
                        self->formationHold = keepHold;
                        self->formationAnchorX = keepAnchorX;
                        self->formationAnchorY = keepAnchorY;
                        self->formationSlotX = keepSlotX;
                        self->formationSlotY = keepSlotY;
                        self->formationTargetId = keepTarget;
                        self->groupAttackActive = keepGroupAttack;
                        self->groupAttackAtPoint = keepAtPoint;
                        self->groupAttackMoveX = keepMoveX;
                        self->groupAttackMoveY = keepMoveY;
                        self->groupAttackMoveTargetId = keepMoveTargetId;
                        self->groupAttackMoveTargetX = keepMoveTargetX;
                        self->groupAttackMoveTargetY = keepMoveTargetY;
                        self->groupAttackMoveTick = keepMoveTick;
                    }
                    if (!ok) return false;
                    const UnitState* self = state.findUnit(u.id);
                    // orderMove мог подменить свободную цель дальней
                    // клеткой через fallback r=1..6 — это не подход к
                    // цели, а уход в тупик.
                    return self && self->targetX == gx &&
                           self->targetY == gy;
                };
                bool moved = false;
                if (u.groupMove) {
                    if (formationDirectPathOk(state, u, goalX, goalY)) {
                        moved = orderExact(goalX, goalY);
                    } else if (goalX != curTx || goalY != curTy) {
                        if (formationDirectPathOk(state, u, curTx, curTy))
                            moved = orderExact(curTx, curTy);
                    }
                    if (!moved) u.timer = 15;
                } else {
                    moved = orderExact(goalX, goalY);
                    if (!moved && (goalX != curTx || goalY != curTy)) {
                        moved = orderExact(curTx, curTy);
                    }
                }
                if (!moved) {
                    u.action = UnitAction::Idle;
                    u.path.clear();
                    u.pathIndex = 0;
                    u.targetX = -1;
                    u.targetY = -1;
                    u.timer = 15;
                }
                u.targetId = target->id;
            }
            continue;
        }

        // Передний formation-боец вошёл в радиус — отряд Contact: все
        // остальные фиксируются, дальние перестают искать сближение/обход.
        if (u.groupMove && !u.formationHold &&
            squadRank(content, u.type) == SquadRank::Front) {
            freezeSquadAtContact(state, u);
        }
        if (u.groupMove && u.formationHold &&
            u.action == UnitAction::Move) {
            const bool slotOk =
                u.formationSlotX < 0 || u.formationSlotY < 0 ||
                formationSlotReachable(state, u, u.formationSlotX,
                                       u.formationSlotY);
            // Пересборка после потерь ведёт юнита именно в новый слот.
            // Не останавливаем его на полпути только из-за того, что цель
            // уже в радиусе: иначе несколько бойцов замирают в проходе
            // друг на друге.
            const bool movingToSlot =
                u.targetX == u.formationSlotX &&
                u.targetY == u.formationSlotY;
            if (slotOk || movingToSlot) continue;
            // Слот недостижим, но цель уже в радиусе — бьём из текущей
            // клетки, не ожидая недостижимого слота.
        }

        // В радиусе: доводим до центра плавно, без orderMove (он мог
        // перенаправить на соседнюю клетку и вызвать дёрганье вдоль стены).
        const bool needAlign =
            !isHold &&
            (isMeleeRange ||
             (u.action == UnitAction::Move && !u.path.empty()));
        if (needAlign && !isExactlyCentered(u) &&
            state.grid.free(u.x / kCellUnits, u.y / kCellUnits)) {
            if (u.action == UnitAction::Move) {
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.action = UnitAction::Idle;
                continue;
            }
            snapToCellCenterCapped(u, 2 * kSubPixel);
        }

        if (u.action == UnitAction::Move) {
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
        }
        u.action = UnitAction::Attack;

        // Направление на цель.
        u.direction = dirBetween(target->x - u.x, target->y - u.y);

        const bool isMelee = (!st || st->attackType == "melee");
        const int rawStrike = (st && st->strikeTicks > 0) ? st->strikeTicks : 0;
        const int strike = isMelee ? std::max(2, rawStrike) : rawStrike;
        const int recover = (st && st->afterStrikeTicks > 0) ? st->afterStrikeTicks : 1;

        if (u.attackPhase == 0) {
            // Начало замаха. У стрелков замах нулевой — бьём в этом же тике.
            u.attackPhase = 1;
            u.attackTicksLeft = strike;
        }

        if (u.attackPhase == 1) {
            if (u.attackTicksLeft > 0) {
                --u.attackTicksLeft;
                continue;
            }

            // Цель могла выйти из радиуса за время замаха.
            //
            // Проверяем по клеткам, а не по субпиксельной дистанции: юнит
            // может стоять у дальнего края своей клетки (например, стрелок
            // остановился на границе, войдя в радиус), и прежний порог
            // 1.35 клетки ошибочно отменял удар по соседней клетке —
            // цель становилась неуязвимой для ближнего боя.
            const bool outOfRange = (cellChebyshev(u, *target) > range);
            if (outOfRange) {
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                u.action = UnitAction::Idle;
                continue;
            }

            // Маги (священник, волшебник, некромант, варлок) тратят 3 маны
            // за каждый обычный выстрел.
            const bool isMagicShot = isMageUnit(content, u.type);
            if (isMagicShot) {
                if (u.mana < 3) {
                    u.attackPhase = 0;
                    u.attackTicksLeft = 0;
                    u.targetId = -1;
                    u.action = UnitAction::Idle;
                    continue;
                }
                u.mana -= 3;
            }

            int siegeAimX = target->x / kCellUnits;
            int siegeAimY = target->y / kCellUnits;
            if (st && st->attackProjectile == 6) {
                if (!chooseSiegeAim(state, content, u, siegeAimX, siegeAimY,
                                    siegeAimX, siegeAimY)) {
                    u.attackPhase = 0;
                    u.attackTicksLeft = 0;
                    continue;
                }
            }

            // Визуальный снаряд: летит от стрелка к цели.
            bool shotCreated = false;
            if (st && st->attackType != "melee") {
                const EffectProjectile* ep =
                    content.effects.projectile(st->attackProjectile);
                const int si = ep ? content.effects.spriteIndex(ep->sprite) : -1;
                if (si >= 0) {
                    const EffectSprite* sp =
                        ep ? content.effects.sprite(ep->sprite) : nullptr;
                    ShotEffect e;
                    e.sprite = si;
                    e.x0 = u.x;
                    e.y0 = u.y;
                    e.x1 = (st && st->attackProjectile == 6)
                               ? siegeAimX * kCellUnits + kCellUnits / 2
                               : target->x;
                    e.y1 = (st && st->attackProjectile == 6)
                               ? siegeAimY * kCellUnits + kCellUnits / 2
                               : target->y;
                    const bool slowProj =
                        (st->attackProjectile == 3 ||
                         st->attackProjectile == 5 ||
                         st->attackProjectile == 6);
                    e.duration =
                        std::max(1, slowProj ? (2 * dist + 1) : (dist + 1));
                    e.direction = u.direction;
                    // Стрелы (4 направления) и камень (8) выбирают кадр
                    // по направлению полёта; остальные анимируются.
                    if (sp && sp->directional) {
                        e.directional = true;
                        e.frame = (sp->directions == 4)
                                      ? (e.direction & 3)
                                      : (e.direction % sp->directions);
                    }
                    e.impactSprite = impactSpriteFor(content.effects,
                                                    st->attackProjectile);
                    state.effects.push_back(e);
                    shotCreated = true;
                }
            }

            // Удар. Ближний бой: 1/8 промахов (IMPACT в оригинале),
            // сила FORCE. Снаряд: сила BFORCE, без промаха; у катапульты
            // (снаряд 6) урон идёт по площади 3x3, в эпицентре втрое.
            const bool melee = !st || st->attackType == "melee";
            const int forceBonus = melee ? effectiveForce(state, content, u)
                                         : effectiveShot(state, content, u);
            const bool spell = (st && st->attackType == "spell");

            // Звук удара/выстрела: id эффекта из units.json.
            if (melee) {
                if (st && st->soundAttack >= 0)
                    state.soundEvents.push_back(st->soundAttack);
            } else if (st && st->soundShot >= 0) {
                state.soundEvents.push_back(st->soundShot);
            }
            if (melee) {
                if (randomBelow(state, 8) == 0) {
                    // промах
                } else {
                    hitUnit(state, *target, forceBonus, u.id, false);
                }
            } else if (st && st->attackProjectile == 6) {
                if (shotCreated) {
                    // Урон и звук взрыва — при прилёте ядра.
                    ShotEffect& e = state.effects.back();
                    e.impactArea = true;
                    e.impactForce = forceBonus;
                    e.impactOwner = u.owner;
                    e.impactBy = u.id;
                } else {
                    const int cx = siegeAimX;
                    const int cy = siegeAimY;
                    hitArea(state, u.owner, cx, cy, forceBonus, u.id, false);
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            damageWallCell(state, content, cx + dx, cy + dy,
                                           (dx == 0 && dy == 0) ? 3 : 1);
                    state.soundEvents.push_back(2);   // взрыв катапульты
                }
            } else {
                if (shotCreated) {
                    // Стрелы, огонь магов и плевок: урон при прилёте.
                    ShotEffect& e = state.effects.back();
                    e.impactUnit = true;
                    e.targetUnitId = target->id;
                    e.impactForce = forceBonus;
                    e.impactBy = u.id;
                    e.impactSpell = spell;
                    if (st && !st->soundImpact.empty())
                        e.impactSound = st->soundImpact.front();
                } else {
                    hitUnit(state, *target, forceBonus, u.id, spell);
                }
            }
            u.attackPhase = 2;
            u.attackTicksLeft = recover;
            continue;
        }

        // Фаза восстановления.
        if (u.attackTicksLeft > 0) --u.attackTicksLeft;
        if (u.attackTicksLeft <= 0) {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
        }
    }

    updateAreaAttacks(state, content);
}

// 6. Уборка: труп гниёт по фазам, последняя исчезает.
void updateGuardReturn(SimState& state) {
    if (state.outcome != MissionOutcome::None) return;
    auto cellBusy = [&](int x, int y, int ignoreId) {
        if (!state.grid.free(x, y)) return true;
        for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
             idx = state.nextUnitInCell(idx)) {
            const UnitState& other = state.units[std::size_t(idx)];
            if (other.alive && !other.inside && other.id != ignoreId)
                return true;
        }
        return false;
    };
    for (UnitState& u : state.units) {
        if (!u.alive || u.inside || u.stance != UnitStance::Guard)
            continue;
        if (u.targetId >= 0 || u.targetBuildingId >= 0 ||
            u.retaliateId >= 0 || u.action == UnitAction::Attack)
            continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        if (u.guardX < 0 || u.guardY < 0) {
            u.guardX = ux;
            u.guardY = uy;
        }
        // Уже дома: выравниваемся в центр клетки.
        if (ux == u.guardX && uy == u.guardY) {
            // Доводим до ТОЧНОГО центра: шаг по-прежнему ограничен
            // (2 px за тик), но останавливаться на допуске isCellCentered()
            // нельзя — юнит навсегда замирал бы в 2 px от центра и значок
            // стойки «отрывался» бы от спрайта.
            if (!isExactlyCentered(u) && state.grid.free(ux, uy)) {
                snapToCellCenterCapped(u, 2 * kSubPixel);
            }
            if (isExactlyCentered(u)) {
                u.guardReturnTries = 0;
                u.guardWaitTicks = 0;
                if (u.action == UnitAction::Move) {
                    u.path.clear();
                    u.pathIndex = 0;
                    u.targetX = -1;
                    u.targetY = -1;
                    u.action = UnitAction::Idle;
                }
            }
            continue;
        }
        if (u.action == UnitAction::Move) {
            // Возврат уже в пути; если это другой маршрут, не мешаем.
            if (u.targetX == u.guardX && u.targetY == u.guardY)
                continue;
        }
        if (u.guardWaitTicks > 0) {
            --u.guardWaitTicks;
            continue;
        }
        const bool busy = cellBusy(u.guardX, u.guardY, u.id);
        const bool moved =
            !busy && orderMove(state, u.id, u.guardX, u.guardY);
        if (moved) {
            u.guardReturnTries = 0;
            continue;
        }
        // Место занято или путь не построен: ждём и повторяем.
        ++u.guardReturnTries;
        u.guardWaitTicks = 15;
        if (u.guardReturnTries >= 3) {
            u.guardX = ux;
            u.guardY = uy;
            u.guardReturnTries = 0;
            u.guardWaitTicks = 0;
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
            u.action = UnitAction::Idle;
        }
    }
}

void updateCorpses(SimState& state) {
    for (UnitState& u : state.units) {
        if (u.alive) continue;
        if (u.action != UnitAction::Dead) u.action = UnitAction::Dead;

        if (u.corpseTicks > 0) {
            --u.corpseTicks;
        } else {
            const int next = corpseNextView(state.corpses, u.corpseView);
            if (next < 0) {
                u.corpseTicks = 0;
                u.corpseView = -1;   // исчез
            } else {
                u.corpseView = next;
                u.corpseTicks = corpsePhaseTicks(state.corpses, next);
            }
        }
    }
    for (std::size_t i = 0; i < state.units.size();) {
        const UnitState& u = state.units[i];
        if (!u.alive && u.corpseTicks == 0 && u.corpseView < 0) {
            state.units.erase(state.units.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
}

// 6.5. Визуальные снаряды: тикают и исчезают, когда долетели.
void updateEffects(SimState& state, const Content& content) {
    std::vector<ShotEffect> booms;
    for (std::size_t i = 0; i < state.effects.size();) {
        ShotEffect& e = state.effects[i];
        ++e.ticks;

        // Самонаведение: пока цель жива и не спряталась, летим к ней.
        if (e.impactUnit && e.targetUnitId >= 0) {
            if (const UnitState* t = state.findUnit(e.targetUnitId)) {
                if (t->alive && !t->inside) {
                    e.x1 = t->x;
                    e.y1 = t->y;
                }
            }
        }
        // Взрыв здания: 10 шагов анимации на 3 кадра.
        if (e.isImpact && e.duration > 0) {
            const int step = (e.ticks * 10) / e.duration;
            static const int kBoomSeq[10] = {0, 1, 0, 1, 2, 1, 2, 2, 2, 2};
            e.frame = kBoomSeq[std::clamp(step, 0, 9)];
        } else if (!e.directional) {
            e.frame = e.ticks / 3;
        }
        if (e.ticks >= e.duration) {
            // Капля огненного дождя: приземлилась в клетку (x1, y1).
            if (e.impactRain) {
                const int gx = e.x1 / kCellUnits;
                const int gy = e.y1 / kCellUnits;
                const std::size_t uCount = state.units.size();
                for (std::size_t ui = 0; ui < uCount; ++ui) {
                    UnitState& t = state.units[ui];
                    if (!t.alive || t.inside) continue;
                    if (t.x / kCellUnits == gx && t.y / kCellUnits == gy)
                        hitUnit(state, t, e.impactForce, e.impactBy, true);
                }
                if (e.impactSound >= 0)
                    state.soundEvents.push_back(e.impactSound);
            }
            // Одиночный снаряд: урон в момент прилёта.
            if (e.impactUnit && e.targetUnitId >= 0) {
                if (UnitState* t = state.findUnit(e.targetUnitId)) {
                    if (t->alive && !t->inside) {
                        hitUnit(state, *t, e.impactForce, e.impactBy,
                                e.impactSpell);
                        if (e.impactSound >= 0)
                            state.soundEvents.push_back(e.impactSound);
                    }
                }
            }
            // Ядро катапульты: урон по зданию только по прилёте.
            if (e.impactBuilding) {
                if (BuildingState* b = state.findBuilding(e.impactBuildingId);
                    b && b->alive) {
                    if (!(state.godMode && b->owner == state.playerSide)) {
                        b->hp -= e.impactBuildingDamage;
                    }
                    if (b->owner == state.playerSide) {
                        state.led[0] = 100;
                        state.ledX[0] = b->cx;
                        state.ledY[0] = b->cy;
                    }
                    if (b->hp <= 0) {
                        b->hp = 0;
                        b->alive = false;
                        if (b->owner == state.playerSide) {
                            state.led[2] = 100;
                            state.ledX[2] = b->cx;
                            state.ledY[2] = b->cy;
                        }
                        state.razedBuildings.push_back(*b);
                        spawnBuildingExplosion(state, content, *b);
                        state.events.push_back("здание " +
                                               std::to_string(b->id) +
                                               " разрушено");
                        for (UnitState& other : state.units)
                            if (other.targetBuildingId == b->id) {
                                other.targetBuildingId = -1;
                                if (other.action == UnitAction::Attack)
                                    other.action = UnitAction::Idle;
                                other.attackPhase = 0;
                                other.attackTicksLeft = 0;
                            }
                    }
                }
                state.soundEvents.push_back(2);
            }
            // Ядро катапульты по юнитам: урон и звук взрыва только по прилёте.
            if (e.impactArea) {
                const int cx = e.x1 / kCellUnits;
                const int cy = e.y1 / kCellUnits;
                hitArea(state, e.impactOwner, cx, cy, e.impactForce,
                        e.impactBy, false);
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        damageWallCell(state, content, cx + dx, cy + dy,
                                       (dx == 0 && dy == 0) ? 3 : 1);
                // Осколки задевают и соседние здания. Основную цель
                // пропускаем: её урон уже нанесён ветвью impactBuilding.
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        int bcx = 0;
                        int bcy = 0;
                        if (!buildingCenterAt(content.map, cx + dx, cy + dy,
                                              &bcx, &bcy))
                            continue;
                        for (const BuildingState& b : state.buildings) {
                            if (!b.alive || b.cx != bcx || b.cy != bcy)
                                continue;
                            if (e.impactBuilding &&
                                b.id == e.impactBuildingId)
                                continue;
                            damageBuildingById(state, content, b.id,
                                               e.impactForce);
                        }
                    }
                }
                state.soundEvents.push_back(2);
            }
            // На месте попадания — вспышка (если задана), но не цепочкой.
            if (!e.isImpact && e.impactSprite >= 0) {
                ShotEffect boom;
                boom.sprite = e.impactSprite;
                boom.x0 = e.x1;
                boom.y0 = e.y1;
                boom.x1 = e.x1;
                boom.y1 = e.y1;
                boom.duration = 12;
                boom.isImpact = true;
                booms.push_back(boom);
            }
            state.effects.erase(state.effects.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
    for (const ShotEffect& b : booms) state.effects.push_back(b);
}

}  // namespace br
