// core/sim_combat — бой, магия и трупы: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/rules.h, core/tech.h,
//   core/effects.h, core/corpses.h.
#include "core/sim_internal.h"
#include "core/sim_ai.h"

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
    if (target.stance != UnitStance::MoveOnly) {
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
    const std::size_t count = state.units.size();
    for (std::size_t i = 0; i < count; ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.owner == owner) continue;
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

bool orderRaise(SimState& state, int casterId, int corpseId) {
    UnitState* caster = state.findUnit(casterId);
    UnitState* corpse = state.findUnit(corpseId);
    if (!caster || !corpse) return false;
    if (!caster->alive || corpse->alive) return false;
    if (corpse->corpseView < 0 || corpse->corpseView >= 8) return false;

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

bool orderAttack(SimState& state, int attackerId, int targetId, bool force) {
    UnitState* attacker = state.findUnit(attackerId);
    UnitState* target = state.findUnit(targetId);
    if (!attacker || !target) return false;
    if (!attacker->alive || !target->alive) return false;
    if (attacker->id == target->id) return false;
    if (!force && attacker->owner == target->owner) return false;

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
bool orderAttackBuilding(SimState& state, int attackerId, int buildingId) {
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

    attacker->targetId = -1;
    attacker->targetBuildingId = buildingId;
    attacker->attackCellX = -1;
    attacker->attackCellY = -1;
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
            if (u.action != UnitAction::Move && u.timer <= 0) {
                const int savedBld = target->id;
                if (!moveOrderInternal(state, u.id, target->cx,
                                       target->cy, false)) {
                    u.timer = 20;
                }
                u.targetBuildingId = savedBld;
            }
            continue;
        }

        // В ближнем бою доводим до центра клетки плавно, без orderMove:
        // иначе moveOrderInternal мог перенаправить в соседнюю клетку и
        // запустить цикл «подошёл — отшагнул».
        const bool needAlign =
            (u.stance != UnitStance::Hold) &&
            (range == 1 ||
             (u.action == UnitAction::Move && !u.path.empty()));
        if (needAlign && !isCellCentered(u) && state.grid.free(ux, uy)) {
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
                     int cx, int cy) {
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
            if (u.action != UnitAction::Move) {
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

            bool friendlyInBlast = false;
            for (const UnitState& ally : state.units) {
                if (!ally.alive || ally.owner != u.owner ||
                    ally.id == u.id)
                    continue;
                const int ax = ally.x / kCellUnits;
                const int ay = ally.y / kCellUnits;
                if (std::abs(ax - u.attackCellX) <= 1 &&
                    std::abs(ay - u.attackCellY) <= 1) {
                    friendlyInBlast = true;
                    break;
                }
            }
            if (friendlyInBlast) {
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                continue;
            }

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
                e.x1 = tx;
                e.y1 = ty;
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
                strikeArea(state, content, u.owner, u.attackCellX,
                           u.attackCellY, force, u.id);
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

void updateCombat(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.targetId >= 0) continue;
        if (u.owner == 2) continue;   // нейтралы/пленные не атакуют первыми
        if (u.stance == UnitStance::MoveOnly) continue;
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
            if (best < 0 || d < bestD) {
                best = foe.id;
                bestD = d;
            }
        }
        if (best >= 0) orderAttack(state, u.id, best);
    }

    for (UnitState& u : state.units) {
        if (!u.alive || u.retaliateId < 0) continue;
        const int foe = u.retaliateId;
        u.retaliateId = -1;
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
        orderAttack(state, u.id, foe);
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
            continue;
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

        if (dist > range && range == 1) {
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
                if ((!targetHasSlot || u.stuckTicks > 6) &&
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
            // Подход: приказ отдаётся один раз; после застревания в заторе
            // ждём u.timer, чтобы не дёргаться каждые 7 тиков.
            if (u.action != UnitAction::Move && u.timer <= 0) {
                const int curTx = target->x / kCellUnits;
                const int curTy = target->y / kCellUnits;
                int goalX = curTx;
                int goalY = curTy;
                if (isMeleeRange) {
                    if (!pickAttackCell(curTx, curTy, goalX, goalY)) {
                        if (dist <= 2) continue;
                    }
                }
                auto orderExact = [&](int gx, int gy) -> bool {
                    if (!orderMove(state, u.id, gx, gy)) return false;
                    const UnitState* self = state.findUnit(u.id);
                    // orderMove мог подменить свободную цель дальней
                    // клеткой через fallback r=1..6 — это не подход к
                    // цели, а уход в тупик.
                    return self && self->targetX == gx &&
                           self->targetY == gy;
                };
                bool moved = orderExact(goalX, goalY);
                if (!moved && (goalX != curTx || goalY != curTy)) {
                    moved = orderExact(curTx, curTy);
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

        // В радиусе: доводим до центра плавно, без orderMove (он мог
        // перенаправить на соседнюю клетку и вызвать дёрганье вдоль стены).
        const bool needAlign =
            !isHold &&
            (isMeleeRange ||
             (u.action == UnitAction::Move && !u.path.empty()));
        if (needAlign && !isCellCentered(u) &&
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
            bool outOfRange = false;
            if (isMeleeRange) {
                const int maxSubDist =
                    kCellUnits + (kCellUnits * 35) / 100;
                const int sdx = std::abs(u.x - target->x);
                const int sdy = std::abs(u.y - target->y);
                outOfRange = (std::max(sdx, sdy) > maxSubDist);
            } else {
                outOfRange = (cellChebyshev(u, *target) > range);
            }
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

            // Катапульта не стреляет, если в 3x3 вокруг цели есть свои.
            if (st && st->attackProjectile == 6) {
                const int cx = target->x / kCellUnits;
                const int cy = target->y / kCellUnits;
                bool friendlyInBlast = false;
                for (const UnitState& ally : state.units) {
                    if (!ally.alive || ally.owner != u.owner ||
                        ally.id == u.id)
                        continue;
                    const int ax = ally.x / kCellUnits;
                    const int ay = ally.y / kCellUnits;
                    if (std::abs(ax - cx) <= 1 && std::abs(ay - cy) <= 1) {
                        friendlyInBlast = true;
                        break;
                    }
                }
                if (friendlyInBlast) {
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
                    e.x1 = target->x;
                    e.y1 = target->y;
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
                    const int cx = target->x / kCellUnits;
                    const int cy = target->y / kCellUnits;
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
