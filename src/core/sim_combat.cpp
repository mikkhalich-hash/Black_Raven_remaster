// core/sim_combat — бой, магия и трупы: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/rules.h, core/tech.h,
//   core/effects.h, core/corpses.h.
#include "core/sim_internal.h"
#include "core/sim_ai.h"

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
    // «Хрустальная сфера»: цель не может умереть, пока эффект активен.
    if (target.invulnTicks > 0) {
        if (target.hp < 1) target.hp = 1;
        return 0;
    }
    // Защиту берём из состояния цели: она уже учитывает исследования.
    const int damage = rollDamage(state, force, target.defense);
    if (damage <= 0) return 0;
    target.hp -= damage;
    if (byId >= 0 && target.owner != state.playerSide)
        triggerHelpMe(state, target.owner, target.x / kCellUnits,
                      target.y / kCellUnits, byId, 6);
    if (target.hp <= 0) {
        target.hp = 0;
        target.alive = false;
        target.action = UnitAction::Dead;
        target.targetId = -1;
        // Труп: вид по типу юнита, время — первая фаза гниения.
        target.corpseView = corpseViewForType(state.corpses, target.type);
        target.corpseTicks = corpsePhaseTicks(state.corpses, target.corpseView);
        state.events.push_back("юнит " + std::to_string(target.id) + " погиб");
        return damage;
    }

    // Ответ: если потерпевший ещё никого не выбрал — запоминает обидчика.
    if (target.retaliateId < 0 && target.targetId < 0) {
        target.retaliateId = byId;
    }
    // Ответ стороны игрока: все свои в квадрате 3x3 вокруг жертвы
    // немедленно отвечают обидчику (respond/answer в оригинале).
    if (target.owner == state.playerSide) {
        const int tx = target.x / kCellUnits;
        const int ty = target.y / kCellUnits;
        for (UnitState& ally : state.units) {
            if (!ally.alive || ally.id == target.id || ally.owner != target.owner)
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
        UnitState* attacker = nullptr;
        for (UnitState& a : state.units)
            if (a.id == byId) attacker = &a;
        if (attacker) {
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
    for (UnitState& u : state.units) {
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
    for (UnitState& u : state.units)
        if (u.id == unitId) u.raiseTargetId = -1;
}

bool orderRaise(SimState& state, int casterId, int corpseId) {
    UnitState* caster = nullptr;
    UnitState* corpse = nullptr;
    for (UnitState& u : state.units) {
        if (u.id == casterId) caster = &u;
        if (u.id == corpseId) corpse = &u;
    }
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
    if (u.type == 4 || u.type == 13) return blade.warriorForce;
    if (u.type == 8 || u.type == 17) return blade.horsemanForce;
    return st->attack;
}

// Сила снаряда с учётом исследований: ветка «Лучники».
int effectiveShot(const SimState& state, const Content& content,
                  const UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    if (!st) return 0;
    // Миссия 114 (W~114.A80): пока враг жив, огонь варлока-босса бьёт на 200.
    if (state.bossPatched && u.type == 15) return 200;
    const SideResearch& rs = state.research[u.owner & 1];
    if (u.type == 3 || u.type == 12) {
        const TechStep arc = techLevelFor(content.tech, "archer", rs.archer);
        return arc.shotDamage;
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
    // DEFENC[3/4/8/12/13/17] — все, кого усиливает cSHILD.
    const bool shielded = (u.type == 3 || u.type == 4 || u.type == 8 ||
                           u.type == 12 || u.type == 13 || u.type == 17);
    if (!shielded) return st->defense;
    const TechStep sh = techLevelFor(content.tech, "shield", rs.shield);
    return sh.defense > st->defense ? sh.defense : st->defense;
}

// Скорость с учётом исследований стороны («Кони»).
//
// Логика: у конников скорость берётся из ветки «Кони» пропорционально
// базовой. В оригинале (WMISC_6.A80, HvThor) уровни дают скорости
// 2/3/3/4; здесь базовое значение ветки (tech.json, base.horse_speed)
// считается единицей, поэтому множитель = techSpeed / baseSpeed.
//
// Вход: state; content; u — юнит.
// Выход: пикселей за тик, не меньше 1.
int effectiveSpeed(const SimState& state, const Content& content,
                   const UnitState& u) {
    const int base = unitSpeedPixels(content, u.type);
    const bool rider = (u.type == 8 || u.type == 17);   // всадник, грюнвер
    if (!rider) return base;

    const SideResearch& rs = state.research[u.owner & 1];
    const TechStep horse = techLevelFor(content.tech, "horse", rs.horse);
    const int baseSpeed = content.tech.baseHorseSpeed > 0
                              ? content.tech.baseHorseSpeed
                              : 2;
    if (horse.speed <= baseSpeed) return base;

    const int scaled = (base * horse.speed + baseSpeed - 1) / baseSpeed;
    return scaled > base ? scaled : base;
}

bool orderAttack(SimState& state, int attackerId, int targetId) {
    UnitState* attacker = nullptr;
    UnitState* target = nullptr;
    for (UnitState& u : state.units) {
        if (u.id == attackerId) attacker = &u;
        if (u.id == targetId) target = &u;
    }
    if (!attacker || !target) return false;
    if (!attacker->alive || !target->alive) return false;
    if (attacker->owner == target->owner) return false;

    attacker->raiseTargetId = -1;
    attacker->targetId = targetId;
    attacker->targetBuildingId = -1;
    attacker->attackPhase = 0;
    attacker->attackTicksLeft = 0;
    // Если цель далеко — сначала подход; систему боя это не ломает:
    // она сама переключит действие, когда дистанция позволит.
    attacker->action = UnitAction::Attack;
    return true;
}

// Приказ атаковать здание. Описание — в sim.h.
bool orderAttackBuilding(SimState& state, int attackerId, int buildingId) {
    UnitState* attacker = nullptr;
    BuildingState* target = nullptr;
    for (UnitState& u : state.units)
        if (u.id == attackerId) attacker = &u;
    for (BuildingState& b : state.buildings)
        if (b.id == buildingId) target = &b;
    if (!attacker || !target) return false;
    if (!attacker->alive || !target->alive) return false;
    if (attacker->owner == target->owner) return false;

    attacker->targetId = -1;
    attacker->targetBuildingId = buildingId;
    attacker->raiseTargetId = -1;
    attacker->attackPhase = 0;
    attacker->attackTicksLeft = 0;
    attacker->timer = 0;
    // Движение к зданию: центр блока непроходим, orderMove сам подберёт
    // ближайшую достижимую клетку. Приказ на здание не сбрасывается.
    moveOrderInternal(state, attackerId, target->cx, target->cy, false);
    attacker->targetBuildingId = buildingId;
    return true;
}

// Атака зданий: подход, удары, разрушение.
//
// Урон по зданию — (FORCE + (R & 7)) >> 3 (Глава 05 §3). Каденция — из
// attack_ticks юнита; после удара сбрасывается таймер. Уничтоженное здание
// попадает в razedBuildings: игра уберёт его тайлы с карты, поэтому
// рендер не покажет «мёртвый» дом.
void updateBuildingAttacks(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.targetBuildingId < 0) continue;
        BuildingState* target = nullptr;
        for (BuildingState& b : state.buildings)
            if (b.id == u.targetBuildingId) target = &b;
        if (!target || !target->alive) {
            u.targetBuildingId = -1;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            continue;
        }

        const UnitStats* st = content.rules.unit(u.type);
        const int range = attackRangeCells(content, u.type);
        const int need = target->size / 2 + (range > 1 ? range : 1);
        const int bx = target->cx * kCellUnits + kCellUnits / 2;
        const int by = target->cy * kCellUnits + kCellUnits / 2;
        const int dx = std::abs(u.x - bx) / kCellUnits;
        const int dy = std::abs(u.y - by) / kCellUnits;
        const int dist = dx > dy ? dx : dy;

        if (dist > need) {
            // Подход: приказ отдаётся один раз, дальше ведёт движение.
            if (u.action != UnitAction::Move) {
                moveOrderInternal(state, u.id, target->cx, target->cy, false);
                u.targetBuildingId = target->id;
            }
            continue;
        }

        if (u.action == UnitAction::Move) {
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
        }
        u.action = UnitAction::Attack;
        u.direction = dirBetween(bx - u.x, by - u.y);

        // Таймер атаки тикает в начале шага; 0 — можно бить.
        if (u.timer > 0) continue;
        int damage = 0;
        bool delayed = false;
        if (st && st->attackProjectile == 6) {
            // Оригинал (WLIH.A80, cMPACT): по зданию катапульта бьёт в центр
            // дважды силой снаряда (BFORCE = 73) без урона по площади 3x3.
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
                state.effects.push_back(e);
                delayed = true;
            }
        } else {
            const bool ranged = st && st->attackType != "melee";
            const int force = ranged ? effectiveShot(state, content, u)
                                     : effectiveForce(state, content, u);
            damage = (force + randomBelow(state, 8)) >> 3;
            if (ranged && st && st->soundShot >= 0)
                state.soundEvents.push_back(st->soundShot);
            else if (!ranged && st && st->soundAttack >= 0)
                state.soundEvents.push_back(st->soundAttack);
        }

        if (damage < 1) damage = 1;
        u.timer = (st && st->attackTicks > 0) ? st->attackTicks : 10;
        if (delayed) continue;

        target->hp -= damage;
        if (st && st->attackProjectile == 6)
            state.soundEvents.push_back(2);   // взрыв ядра
        if (target->hp <= 0) {
            target->hp = 0;
            target->alive = false;
            state.razedBuildings.push_back(*target);
            state.events.push_back("здание " + std::to_string(target->id) +
                                   " разрушено");
            for (UnitState& other : state.units)
                if (other.targetBuildingId == target->id)
                    other.targetBuildingId = -1;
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

        UnitState* corpse = nullptr;
        for (UnitState& c : state.units)
            if (c.id == u.raiseTargetId) corpse = &c;
        if (!corpse || corpse->alive || corpse->corpseView < 0 ||
            corpse->corpseView >= 8) {
            u.action = UnitAction::Idle;
            u.raiseTargetId = -1;
            continue;
        }

        const int dx = std::abs(corpse->x / kCellUnits - u.x / kCellUnits);
        const int dy = std::abs(corpse->y / kCellUnits - u.y / kCellUnits);
        const int dist = dx > dy ? dx : dy;

        if (dist > st->raiseRange) {
            // Подходим к трупу. Действие должно остаться Move, иначе
            // система движения не тронет юнита.
            if (u.action != UnitAction::Move)
                orderMove(state, u.id, corpse->x / kCellUnits,
                          corpse->y / kCellUnits);
            continue;
        }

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
        u.action = UnitAction::Idle;
        u.raiseTargetId = -1;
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
void updateCombat(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.targetId >= 0) continue;
        // Рабочие не бросают добычу: охрана — только для стоящих без дела.
        if (u.action != UnitAction::Idle) continue;
        const UnitStats* st = content.rules.unit(u.type);
        if (!st || st->attack <= 0) continue;
        // Радиус — «заметность» (sSCAN), а не охрана поста (ksSCAN):
        // иначе создания нападают с четырёх клеток и выкашивают отряд,
        // который ещё не успел подойти.
        const int reach = st->scan > 0 ? st->scan : 2;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        int best = -1;
        int bestD = 0;
        for (const UnitState& foe : state.units) {
            if (!foe.alive || foe.owner == u.owner) continue;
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
        if (u.targetId >= 0) continue;      // уже занят своим боем
        orderAttack(state, u.id, foe);
    }

    for (UnitState& u : state.units) {
        if (!u.alive || u.targetId < 0) continue;

        UnitState* target = nullptr;
        for (UnitState& t : state.units)
            if (t.id == u.targetId) target = &t;
        if (!target || !target->alive || target->owner == u.owner) {
            u.targetId = -1;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
            u.attackPhase = 0;
            continue;
        }

        const UnitStats* st = content.rules.unit(u.type);
        const int range = attackRangeCells(content, u.type);
        const int dist = cellChebyshev(u, *target);

        if (dist > range) {
            // Подход: приказ отдаётся один раз.
            if (u.action != UnitAction::Move) {
                const int tx = target->x / kCellUnits;
                const int ty = target->y / kCellUnits;
                orderMove(state, u.id, tx, ty);
                u.targetId = target->id;   // orderMove сбрасывает только цель движения
            }
            continue;
        }

        // В дистанции: если ещё шли — останавливаемся и начинаем бой.
        if (u.action == UnitAction::Move) {
            u.path.clear();
            u.pathIndex = 0;
            u.targetX = -1;
            u.targetY = -1;
        }
        u.action = UnitAction::Attack;

        // Направление на цель.
        u.direction = dirBetween(target->x - u.x, target->y - u.y);

        const int strike = (st && st->strikeTicks > 0) ? st->strikeTicks : 0;
        const int recover = (st && st->afterStrikeTicks > 0) ? st->afterStrikeTicks : 1;

        if (u.attackPhase == 0) {
            // Начало замаха. У стрелков замах нулевой — бьём в этом же тике.
            u.attackPhase = 1;
            u.attackTicksLeft = strike;
            if (strike > 0) continue;
        }

        if (u.attackPhase == 1) {
            if (u.attackTicksLeft > 0) {
                --u.attackTicksLeft;
                continue;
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
                    e.duration = 8;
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
                    // Ядро катапульты летит 2*dist+1 тиков.
                    if (st->attackProjectile == 6)
                        e.duration = 2 * dist + 1;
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
                    hitArea(state, u.owner, target->x / kCellUnits,
                            target->y / kCellUnits, forceBonus, u.id, false);
                    state.soundEvents.push_back(2);   // взрыв катапульты
                }
            } else {
                hitUnit(state, *target, forceBonus, u.id, spell);
            }
            u.attackPhase = 2;
            u.attackTicksLeft = recover;
            continue;
        }

        // Фаза восстановления.
        if (u.attackTicksLeft > 0) {
            --u.attackTicksLeft;
        } else {
            u.attackPhase = 0;
            u.attackTicksLeft = 0;
        }
    }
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
void updateEffects(SimState& state) {
    std::vector<ShotEffect> booms;
    for (std::size_t i = 0; i < state.effects.size();) {
        ShotEffect& e = state.effects[i];
        ++e.ticks;
        // У направляемых снарядов кадр зафиксирован при выстреле.
        if (!e.directional) e.frame = e.ticks / 3;
        if (e.ticks >= e.duration) {
            // Ядро катапульты: урон по зданию только по прилёте.
            if (e.impactBuilding) {
                for (BuildingState& b : state.buildings) {
                    if (b.id != e.impactBuildingId || !b.alive) continue;
                    b.hp -= e.impactBuildingDamage;
                    if (b.hp <= 0) {
                        b.hp = 0;
                        b.alive = false;
                        state.razedBuildings.push_back(b);
                        state.events.push_back("здание " +
                                               std::to_string(b.id) +
                                               " разрушено");
                        for (UnitState& other : state.units)
                            if (other.targetBuildingId == b.id)
                                other.targetBuildingId = -1;
                    }
                    break;
                }
                state.soundEvents.push_back(2);
            }
            // Ядро катапульты по юнитам: урон и звук взрыва только по прилёте.
            if (e.impactArea) {
                hitArea(state, e.impactOwner, e.x1 / kCellUnits,
                        e.y1 / kCellUnits, e.impactForce, e.impactBy, false);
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
