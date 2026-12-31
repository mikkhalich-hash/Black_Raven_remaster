// core/sim_magic — заклинания: реализация.
//
// 12 заклинаний из spells.json. Мгновенные эффекты применяются сразу,
// площадные (дождь, смерч) живут в SimState::spellFields и тикают в
// updateSpells. Мана и TTL призывов обновляются там же.
#include "core/sim_internal.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

#include "core/rules.h"
#include "core/spells.h"

namespace br {

namespace {

// Кто может применять заклинание. Школы людей и кунгов не смешиваются:
// 10..12 — волшебник (6), 13..15 — варлок (15), 16..18 — священник (5),
// 19..21 — некромант (14) (docs/original/07_МАГИЯ.md:60-62).
bool casterAllows(const Content& content, int casterType, int spellId) {
    (void)content;
    if (spellId >= 10 && spellId <= 12) return casterType == 6;
    if (spellId >= 13 && spellId <= 15) return casterType == 15;
    if (spellId >= 16 && spellId <= 18) return casterType == 5;
    if (spellId >= 19 && spellId <= 21) return casterType == 14;
    return false;
}

int distCells(const UnitState& u, int cx, int cy) {
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    const int dx = ux > cx ? ux - cx : cx - ux;
    const int dy = uy > cy ? uy - cy : cy - uy;
    return dx > dy ? dx : dy;
}

// Клетка по абсолютной субпиксельной координате (floor, в том числе для
// отрицательных значений). Нужна для смерча, который движется по пикселям.
int cellFromSubPixel(int value) {
    int q = value / kCellUnits;
    if (value % kCellUnits < 0) --q;
    return q;
}

// Свободная клетка рядом с магом для призыва.
bool freeCellNear(const SimState& state, int cx, int cy, int& ox, int& oy) {
    for (int r = 1; r <= 5; ++r) {
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int x = cx + dx;
                const int y = cy + dy;
                if (!state.grid.free(x, y)) continue;
                bool busy = false;
                for (const UnitState& u : state.units)
                    if (u.alive && u.x / kCellUnits == x && u.y / kCellUnits == y)
                        busy = true;
                if (busy) continue;
                ox = x;
                oy = y;
                return true;
            }
    }
    return false;
}

// Общие проверки начала заклинания: тип кастера, книга, мана и изученность
// ветки. Дальность и сама цель проверяются вызывающим кодом.
bool spellStartAllowed(const SimState& state, const Content& content,
                       const UnitState& caster, int spellId,
                       const SpellDef*& outSpell, std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (!caster.alive) return fail("маг не найден");
    if (!casterAllows(content, caster.type, spellId))
        return fail("этот маг так не умеет");
    const SpellDef* spell = content.spells.find(spellId);
    if (!spell) return fail("заклинание не найдено");
    if (caster.mana < spell->minMana) return fail("мало маны");
    if (caster.mana < spell->mana) return fail("мало маны");

    // Заклинание открывается по уровню ветки: 1..3 — это min_mana
    // 60/120/239 в spells.json.
    int need = 0;
    int have = 0;
    const SideResearch& rs = state.research[caster.owner & 1];
    if (spellId >= 10 && spellId <= 12) {
        need = spellId - 9;
        have = rs.wizard;
    } else if (spellId >= 13 && spellId <= 15) {
        need = spellId - 12;
        have = rs.wizard;   // варлок использует ветку волшебника
    } else if (spellId >= 16 && spellId <= 18) {
        need = spellId - 15;
        have = rs.cleric;
    } else if (spellId >= 19 && spellId <= 21) {
        need = spellId - 18;
        have = rs.cleric;   // некромант — ветка священника
    }
    if (need > 0 && have < need) return fail("заклинание не изучено");
    outSpell = spell;
    return true;
}

// Можно ли принять ручной приказ по цели. Для лечения сразу отбрасываем
// здоровую цель и нехватку маны, чтобы маг не шёл к ней впустую.
bool manualSpellTargetAllowed(const SimState& state, const Content& content,
                              const UnitState& caster, const SpellDef& spell,
                              const UnitState* target, int tx, int ty,
                              std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (spell.target == "unit") {
        if (!target || !target->alive || target->owner != caster.owner) {
            if (spell.effect == SpellEffect::Heal)
                return fail("нет союзной цели лечения");
            return fail("нет союзной цели");
        }
        if (spell.effect == SpellEffect::Heal) {
            const UnitStats* targetStats = content.rules.unit(target->type);
            const int maxHp = (targetStats && targetStats->health > 0)
                                  ? targetStats->health
                                  : target->hp;
            const int missing = maxHp - target->hp;
            if (missing <= 0) return fail("цель здорова");
            if (spell.healMax <= 0)
                return fail("некорректный лимит лечения");
            if (spell.healCostPerHp <= 0)
                return fail("некорректная цена лечения");
            int heal = std::min(missing, spell.healMax);
            const int affordable = caster.mana / spell.healCostPerHp;
            if (heal > affordable) heal = affordable;
            if (heal <= 0) return fail("мало маны");
        }
        return true;
    }
    if (spell.target == "point") {
        const int w = content.map.width > 0 ? int(content.map.width)
                                            : state.grid.width;
        const int h = content.map.height > 0 ? int(content.map.height)
                                             : state.grid.height;
        if (tx < 0 || ty < 0 || tx >= w || ty >= h)
            return fail("цель вне карты");
        return true;
    }
    return fail("неподдерживаемая цель заклинания");
}

// Останавливает текущее действие перед ручным кастом, сохраняя стойку и
// место охраны: сам приказ заклинания не должен сбрасывать Guard/Hold.
void stopForSpell(SimState& state, int unitId) {
    UnitState* before = state.findUnit(unitId);
    if (!before) return;
    const UnitStance stance = before->stance;
    const int guardX = before->guardX;
    const int guardY = before->guardY;
    const int guardReturnTries = before->guardReturnTries;
    const int guardWaitTicks = before->guardWaitTicks;
    orderStop(state, unitId);
    UnitState* now = state.findUnit(unitId);
    if (!now) return;
    now->stance = stance;
    now->guardX = guardX;
    now->guardY = guardY;
    now->guardReturnTries = guardReturnTries;
    now->guardWaitTicks = guardWaitTicks;
}

}  // namespace

void cancelPendingSpell(UnitState& u) {
    u.pendingSpellId = -1;
    u.pendingSpellTargetId = -1;
    u.pendingSpellX = -1;
    u.pendingSpellY = -1;
}

bool orderSpell(SimState& state, const Content& content, int casterId,
                int spellId, int targetUnitId, int tx, int ty,
                std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    UnitState* caster = state.findUnit(casterId);
    if (!caster || !caster->alive) return fail("маг не найден");
    const SpellDef* spell = nullptr;
    if (!spellStartAllowed(state, content, *caster, spellId, spell, reason))
        return false;

    caster->queuedMove = false;
    const int cx = caster->x / kCellUnits;
    const int cy = caster->y / kCellUnits;

    UnitState* target =
        (targetUnitId >= 0) ? state.findUnit(targetUnitId) : nullptr;

    // Дальность проверяем для point/unit-целей.
    if (spell->target != "self") {
        const int px = target ? target->x / kCellUnits : tx;
        const int py = target ? target->y / kCellUnits : ty;
        if (distCells(*caster, px, py) > (spell->range > 0 ? spell->range : 1))
            return fail("цель слишком далеко");
    }

    switch (spell->effect) {
        case SpellEffect::Summon: {
            if (spell->summonType < 0) return fail("нечего призывать");
            int sx = 0;
            int sy = 0;
            if (!freeCellNear(state, cx, cy, sx, sy)) return fail("нет места");
            UnitState u;
            u.id = state.nextUnitId++;
            u.type = spell->summonType;
            u.owner = caster->owner;
            u.x = sx * kCellUnits + kCellUnits / 2;
            u.y = sy * kCellUnits + kCellUnits / 2;
            u.hp = spell->summonHp > 0 ? spell->summonHp : 50;
            u.mana = spell->summonTtl;
            u.summoned = true;
            if (u.owner != state.playerSide)
                u.aiRole = AiRole::Attacker;
            if (const UnitStats* rs = content.rules.unit(u.type))
                u.defense = rs->defense;
            u.action = UnitAction::Idle;
            // Мана списывается ДО push_back: вектор может перевыделиться,
            // и указатель caster станет висячим (проверено тестом).
            caster->mana -= spell->mana;
            addSpellImpact(state, content, u.x, u.y);
            addSpellCastSound(state);
            state.units.push_back(u);
            state.events.push_back("призван юнит " + std::to_string(u.id) +
                                   " (" + spell->name + ")");
            return true;
        }

        case SpellEffect::Rain: {
            const int drops = spell->dropCount > 0 ? spell->dropCount : 4;
            const int rad = spell->radius > 0 ? spell->radius : 4;
            const int rainSprite = content.effects.spriteIndex("rain");
            const int boomSprite =
                content.effects.spriteIndex("fire_boom_wizard");
            const int w = state.grid.width > 0 ? state.grid.width : 64;
            const int h = state.grid.height > 0 ? state.grid.height : 64;

            for (int d = 0; d < drops; ++d) {
                int ox = randomBelow(state, rad * 2 + 1) - rad;
                int oy = randomBelow(state, rad * 2 + 1) - rad;
                if (ox == 0 && oy == 0) ox = 1;
                const int gx = tx + ox;
                const int gy = ty + oy;
                if (gx < 0 || gy < 0 || gx >= w || gy >= h) continue;

                int force = spell->damage > 0 ? spell->damage : 30;
                if (spell->damageRandom > 0)
                    force += randomBelow(state, spell->damageRandom + 1);

                if (rainSprite >= 0) {
                    ShotEffect drop;
                    drop.sprite = rainSprite;
                    drop.x0 = drop.x1 = gx * kCellUnits + kCellUnits / 2;
                    drop.y0 = gy * kCellUnits - 4 * kCellUnits;
                    drop.y1 = gy * kCellUnits + kCellUnits / 2;
                    drop.duration = 7;
                    drop.impactRain = true;
                    drop.impactForce = force;
                    drop.impactBy = caster->id;
                    drop.impactSprite = boomSprite;
                    drop.impactSound = 8;
                    state.effects.push_back(drop);
                } else {
                    for (UnitState& u : state.units) {
                        if (!u.alive || u.inside) continue;
                        if (u.x / kCellUnits == gx && u.y / kCellUnits == gy)
                            damageUnit(state, u, force, caster->id, true);
                    }
                    state.soundEvents.push_back(8);
                }
            }
            caster->mana -= spell->mana;
            addSpellCastSound(state);
            state.events.push_back("заклинание: " + spell->name);
            return true;
        }

        case SpellEffect::Tornado: {
            SpellField field;
            field.x = tx;
            field.y = ty;
            field.px = tx * kCellUnits + kCellUnits / 2;
            field.py = ty * kCellUnits + kCellUnits / 2;
            field.radius = spell->radius > 0 ? spell->radius : 4;
            field.damage = spell->damage;
            field.damageRandom = spell->damageRandom;
            field.period = spell->period > 0 ? spell->period : 3;
            field.ticks = 64 + randomBelow(state, 64);
            field.owner = caster->owner;
            field.spell = spell->id;
            field.drops = spell->dropCount > 0 ? spell->dropCount : 4;
            // Оригинальный дрейф: независимо по осям −2…+2 px за шаг фазы.
            field.pvx = (randomBelow(state, 5) - 2) * kSubPixel;
            field.pvy = (randomBelow(state, 5) - 2) * kSubPixel;
            field.phase = 0;
            state.spellFields.push_back(field);
            caster->mana -= spell->mana;
            addSpellCastSound(state);
            state.events.push_back("заклинание: " + spell->name);
            return true;
        }

        case SpellEffect::Heal: {
            if (!target || !target->alive || target->owner != caster->owner)
                return fail("нет союзной цели лечения");
            // heal_max — максимум лечения ЗА КАСТ, а не потолок здоровья
            // цели. Нехватку считаем от её видового максимума, иначе
            // союзники с health > 64 (например, 120) при hp >= 64
            // ошибочно считались здоровыми, а hp < 64 перелечивался выше max.
            const UnitStats* targetStats =
                content.rules.unit(target->type);
            const int maxHp = (targetStats && targetStats->health > 0)
                                  ? targetStats->health
                                  : target->hp;
            const int missing = maxHp - target->hp;
            if (missing <= 0) return fail("цель здорова");
            if (spell->healMax <= 0) return fail("некорректный лимит лечения");
            if (spell->healCostPerHp <= 0)
                return fail("некорректная цена лечения");
            int heal = std::min(missing, spell->healMax);
            const int affordable = caster->mana / spell->healCostPerHp;
            if (heal > affordable) heal = affordable;
            if (heal <= 0) return fail("мало маны");
            target->hp += heal;
            caster->mana -= heal * spell->healCostPerHp;
            state.events.push_back("лечение: +" + std::to_string(heal) + " HP");
            const int starSprite = content.effects.spriteIndex("stars");
            if (starSprite >= 0) {
                ShotEffect stars;
                stars.sprite = starSprite;
                stars.x0 = stars.x1 = target->x;
                stars.y0 = stars.y1 = target->y;
                stars.duration = 12;
                stars.isImpact = true;
                state.effects.push_back(stars);
            }
            state.soundEvents.push_back(5);
            return true;
        }

        case SpellEffect::Aura:
            if (!target || !target->alive || target->owner != caster->owner)
                return fail("нет союзной цели");
            target->auraTicks = spell->duration > 0 ? spell->duration : 150;
            target->auraOwner = caster->owner;
            caster->mana -= spell->mana;
            addSpellImpact(state, content, target->x, target->y);
            addSpellCastSound(state);
            state.events.push_back("заклинание: огненный пояс");
            return true;

        case SpellEffect::Crystal:
            if (!target || !target->alive || target->owner != caster->owner)
                return fail("нет союзной цели");
            target->invulnTicks = spell->duration > 0 ? spell->duration : 150;
            caster->mana -= spell->mana;
            addSpellImpact(state, content, target->x, target->y);
            addSpellCastSound(state);
            state.events.push_back("заклинание: хрустальная сфера");
            return true;

        case SpellEffect::Reveal: {
            state.revealX = tx;
            state.revealY = ty;
            state.revealRadius = spell->revealRadius > 0 ? spell->revealRadius : 2;
            state.revealTicks = 50;
            caster->mana -= spell->mana;
            // Четыре звезды по сторонам точки — видимый маркер зрения.
            const int w = state.grid.width > 0 ? state.grid.width : 64;
            const int h = state.grid.height > 0 ? state.grid.height : 64;
            const int ox[4] = {0, 1, 0, -1};
            const int oy[4] = {-1, 0, 1, 0};
            for (int i = 0; i < 4; ++i) {
                const int sx = tx + ox[i];
                const int sy = ty + oy[i];
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                addSpellImpact(state, content,
                               sx * kCellUnits + kCellUnits / 2,
                               sy * kCellUnits + kCellUnits / 2);
            }
            addSpellCastSound(state);
            state.events.push_back("заклинание: " + spell->name);
            return true;
        }

        case SpellEffect::Raise: {
            int raised = 0;
            const int cost = spell->manaPerSkeleton > 0 ? spell->manaPerSkeleton
                                                        : spell->mana;
            const int owner = caster->owner;
            // Сначала собираем id трупов: ниже создаются новые юниты через
            // push_back, который может перевыделить state.units, поэтому
            // ссылки/итераторы на элементы между итерациями не держим.
            std::vector<int> corpseIds;
            for (const UnitState& u : state.units) {
                if (u.alive) continue;
                if (u.corpseView < 0 || u.corpseView > 7) continue;
                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                const int dx = ux > tx ? ux - tx : tx - ux;
                const int dy = uy > ty ? uy - ty : ty - uy;
                if ((dx > dy ? dx : dy) > (spell->radius > 0 ? spell->radius : 3))
                    continue;
                corpseIds.push_back(u.id);
            }
            for (int corpseId : corpseIds) {
                UnitState* casterNow = state.findUnit(casterId);
                if (!casterNow || casterNow->mana < cost) break;
                UnitState* corpse = state.findUnit(corpseId);
                if (!corpse || corpse->alive || corpse->corpseView < 0 ||
                    corpse->corpseView > 7)
                    continue;
                const int px = corpse->x;
                const int py = corpse->y;
                // Труп исчезает, скелет — новый юнит с новым id. Иначе
                // targetId/groupTargetId других юнитов (воин, добивавший
                // врага) указывали бы на уже своего скелета, и бой
                // продолжался бы против союзника.
                corpse->corpseView = -1;
                corpse->corpseTicks = 0;
                corpse->invulnTicks = 0;
                corpse->auraTicks = 0;
                corpse->targetId = -1;
                casterNow->mana -= cost;
                UnitState n;
                n.id = state.nextUnitId++;
                n.type = spell->summonType > 0 ? spell->summonType : 19;
                n.owner = owner;
                n.x = px;
                n.y = py;
                n.direction = randomBelow(state, 8);
                n.hp = spell->summonHp > 0 ? spell->summonHp : 38;
                n.mana = spell->summonTtl;
                n.summoned = true;
                n.action = UnitAction::Idle;
                if (owner != state.playerSide)
                    n.aiRole = AiRole::Attacker;
                if (const UnitStats* rs = content.rules.unit(n.type))
                    n.defense = rs->defense;
                state.units.push_back(n);
                addSpellImpact(state, content, px, py);
                ++raised;
            }
            if (raised == 0) return fail("рядом нет трупов");
            addSpellCastSound(state);
            state.events.push_back("поднято скелетов: " + std::to_string(raised));
            return true;
        }

        default:
            return fail("заклинание не реализовано");
    }
}

bool orderSpellManual(SimState& state, const Content& content, int casterId,
                      int spellId, int targetUnitId, int tx, int ty,
                      std::string* reason) {
    auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    UnitState* caster = state.findUnit(casterId);
    if (!caster || !caster->alive) return fail("маг не найден");
    const SpellDef* spell = nullptr;
    if (!spellStartAllowed(state, content, *caster, spellId, spell, reason))
        return false;

    // Призывы на себя и поднятие скелетов не требуют подхода. Ручное
    // «Поднять скелетов» идёт через orderRaise, но прямой вызов тоже
    // должен сохранить прежнее мгновенное поведение.
    if (spell->target == "self" || spell->effect == SpellEffect::Raise) {
        if (caster->pendingSpellId >= 0) {
            caster->raiseTargetId = -1;
            cancelPendingSpell(*caster);
            stopForSpell(state, casterId);
            caster = state.findUnit(casterId);
            if (!caster) return fail("маг не найден");
            if (!spellStartAllowed(state, content, *caster, spellId, spell,
                                   reason))
                return false;
        }
        if (!orderSpell(state, content, casterId, spellId, targetUnitId, tx,
                        ty, reason))
            return false;
        if (UnitState* now = state.findUnit(casterId))
            cancelPendingSpell(*now);
        return true;
    }

    UnitState* target =
        targetUnitId >= 0 ? state.findUnit(targetUnitId) : nullptr;
    if (!manualSpellTargetAllowed(state, content, *caster, *spell, target, tx,
                                  ty, reason))
        return false;
    const int targetId = target ? target->id : -1;

    // Новый ручной каст заменяет прежнее действие мага. Текущий подъём
    // трупа тоже снимаем: иначе updateRaise продолжил бы старый приказ.
    caster->raiseTargetId = -1;
    cancelPendingSpell(*caster);
    stopForSpell(state, casterId);
    caster = state.findUnit(casterId);
    if (!caster) return fail("маг не найден");

    int px = tx;
    int py = ty;
    if (spell->target == "unit") {
        target = state.findUnit(targetId);
        if (!manualSpellTargetAllowed(state, content, *caster, *spell, target,
                                      0, 0, reason))
            return false;
        px = target->x / kCellUnits;
        py = target->y / kCellUnits;
    }

    const int range = spell->range > 0 ? spell->range : 1;
    if (distCells(*caster, px, py) <= range) {
        // Оригинал ждёт такт TIC & 7 перед созданием смерча. Если приказ
        // уже в радиусе, оставляем его отложенным до разрешённого такта.
        if (spellId == 14 && (state.tick & 7) != 0) {
            caster->pendingSpellId = spellId;
            caster->pendingSpellTargetId = targetId;
            caster->pendingSpellX = px;
            caster->pendingSpellY = py;
            return true;
        }
        if (!orderSpell(state, content, casterId, spellId, targetId, tx, ty,
                        reason))
            return false;
        if (UnitState* now = state.findUnit(casterId))
            cancelPendingSpell(*now);
        return true;
    }

    // Идём обычным маршрутом. playerOrder=false обязателен: внешний
    // приказ движения снимает отложенный каст, а этот маршрут — его часть.
    if (!orderMove(state, casterId, px, py, false, &content))
        return fail("цель недостижима");
    caster = state.findUnit(casterId);
    if (!caster || caster->action != UnitAction::Move) {
        stopForSpell(state, casterId);
        return fail("цель недостижима");
    }
    caster->pendingSpellId = spellId;
    caster->pendingSpellTargetId = targetId;
    caster->pendingSpellX = px;
    caster->pendingSpellY = py;
    return true;
}

bool tryPlayerAutoSupport(SimState& state, const Content& content,
                          UnitState& u) {
    if (!u.alive || u.owner != state.playerSide || !u.autoSupport) return false;
    // Ручной дальний каст важнее автоподдержки: пока он идёт, не начинаем
    // ещё одно заклинание и не сбиваем маршрут.
    if (u.pendingSpellId >= 0) return false;
    // Ручной приказ движения не перебиваем: режим работает на месте/в бою.
    if (u.action == UnitAction::Move) return false;

    if (u.type == 5) {
        const SpellDef* spell = content.spells.find(16);
        if (!spell || u.mana < spell->minMana) return false;
        int bestId = -1;
        int bestMissing = 0;
        int bestDist = 1 << 30;
        for (const UnitState& ally : state.units) {
            if (!ally.alive || ally.inside || ally.owner != u.owner) continue;
            const UnitStats* st = content.rules.unit(ally.type);
            if (!st) continue;
            const int missing = st->health - ally.hp;
            if (missing <= 0) continue;
            const int d = distCells(
                u, ally.x / kCellUnits, ally.y / kCellUnits);
            if (d > spell->range) continue;
            if (missing > bestMissing ||
                (missing == bestMissing && d < bestDist)) {
                bestMissing = missing;
                bestDist = d;
                bestId = ally.id;
            }
        }
        return bestId >= 0 &&
               orderSpell(state, content, u.id, 16, bestId, 0, 0);
    }

    if (u.type == 14) {
        const SpellDef* spell = content.spells.find(19);
        if (!spell || u.mana < spell->minMana) return false;
        std::vector<std::pair<int, int>> coords;
        for (const UnitState& corpse : state.units) {
            if (corpse.alive || corpse.inside || corpse.corpseView < 0 ||
                corpse.corpseView > 7)
                continue;
            const int cx = corpse.x / kCellUnits;
            const int cy = corpse.y / kCellUnits;
            if (distCells(u, cx, cy) > spell->range) continue;
            coords.emplace_back(cx, cy);
        }
        std::sort(coords.begin(), coords.end(),
                  [&](const std::pair<int, int>& a,
                      const std::pair<int, int>& b) {
                      const int da = distCells(u, a.first, a.second);
                      const int db = distCells(u, b.first, b.second);
                      if (da != db) return da < db;
                      return a < b;
                  });
        coords.erase(std::unique(coords.begin(), coords.end()), coords.end());
        for (const auto& p : coords)
            if (orderSpell(state, content, u.id, 19, -1, p.first, p.second))
                return true;
        return false;
    }
    return false;
}

// Отложенные дальние заклинания (ручные и ИИ-смерч): ведём мага к цели,
// пока она вне радиуса, и применяем заклинание при входе в радиус; для
// смерча дополнительно ждём такт TIC & 7. Мана до этого не тратится.
void updateManualSpells(SimState& state, const Content& content) {
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        const int unitId = state.units[i].id;
        if (!state.units[i].alive || state.units[i].pendingSpellId < 0)
            continue;
        UnitState* u = state.findUnit(unitId);
        if (!u) continue;
        const int spellId = u->pendingSpellId;
        const SpellDef* spell = nullptr;
        std::string why;
        if (!spellStartAllowed(state, content, *u, spellId, spell, &why)) {
            cancelPendingSpell(*u);
            stopForSpell(state, unitId);
            if (!why.empty())
                state.events.push_back("заклинание отменено: " + why);
            continue;
        }
        if (spell->target == "self" || spell->effect == SpellEffect::Raise) {
            // В отложенных приказах таких заклинаний быть не должно; если
            // пришли из повреждённого сейва — снимаем приказ без каста.
            cancelPendingSpell(*u);
            stopForSpell(state, unitId);
            state.events.push_back(
                "заклинание отменено: некорректный отложенный приказ");
            continue;
        }

        UnitState* target =
            (spell->target == "unit")
                ? state.findUnit(u->pendingSpellTargetId)
                : nullptr;
        int tx = u->pendingSpellX;
        int ty = u->pendingSpellY;
        if (spell->target == "unit" && target) {
            tx = target->x / kCellUnits;
            ty = target->y / kCellUnits;
        }
        if (!manualSpellTargetAllowed(state, content, *u, *spell, target, tx,
                                      ty, &why)) {
            cancelPendingSpell(*u);
            stopForSpell(state, unitId);
            if (!why.empty())
                state.events.push_back("заклинание отменено: " + why);
            continue;
        }

        bool targetMoved = false;
        if (spell->target == "unit" &&
            (u->pendingSpellX != tx || u->pendingSpellY != ty)) {
            // Цель-юнит сместилась: запоминаем новую клетку, чтобы
            // пересчитать маршрут, а не идти в старую точку.
            u->pendingSpellX = tx;
            u->pendingSpellY = ty;
            targetMoved = true;
        }

        const int range = spell->range > 0 ? spell->range : 1;
        if (distCells(*u, tx, ty) <= range) {
            if (spellId == 14 && (state.tick & 7) != 0) {
                // Ждём разрешённый такт на месте: если подход ещё шёл,
                // останавливаем его, сохранив отложенный приказ.
                if (u->action != UnitAction::Idle || !u->path.empty()) {
                    const int targetId = target ? target->id : -1;
                    cancelPendingSpell(*u);
                    stopForSpell(state, unitId);
                    if (UnitState* now = state.findUnit(unitId)) {
                        now->pendingSpellId = spellId;
                        now->pendingSpellTargetId = targetId;
                        now->pendingSpellX = tx;
                        now->pendingSpellY = ty;
                    }
                }
                continue;
            }
            if (orderSpell(state, content, unitId, spellId,
                           target ? target->id : -1, tx, ty, &why)) {
                if (UnitState* now = state.findUnit(unitId)) {
                    cancelPendingSpell(*now);
                    stopForSpell(state, unitId);
                }
            } else {
                if (UnitState* now = state.findUnit(unitId))
                    cancelPendingSpell(*now);
                stopForSpell(state, unitId);
                if (!why.empty())
                    state.events.push_back("заклинание отменено: " + why);
            }
            continue;
        }

        // Вне радиуса: продолжаем подход. Если цель сместилась или
        // движение прервалось, пересчитываем маршрут.
        if (targetMoved || u->action != UnitAction::Move) {
            if (!orderMove(state, unitId, tx, ty, false, &content)) {
                if (UnitState* now = state.findUnit(unitId))
                    cancelPendingSpell(*now);
                stopForSpell(state, unitId);
                state.events.push_back(
                    "заклинание отменено: цель недостижима");
                continue;
            }
            UnitState* now = state.findUnit(unitId);
            if (!now || now->action != UnitAction::Move) {
                if (now) cancelPendingSpell(*now);
                stopForSpell(state, unitId);
                state.events.push_back(
                    "заклинание отменено: цель недостижима");
            }
        }
    }
}

void updateSpells(SimState& state, const Content& content) {
    // 1. Регенерация маны магов: +1 раз в regenPeriod тиков.
    const int period = content.spells.regenPeriod > 0
                           ? content.spells.regenPeriod
                           : 6;
    if ((state.tick % period) == 0) {
        for (UnitState& u : state.units) {
            if (!u.alive || u.summoned) continue;
            if (!isMageUnit(content, u.type)) continue;
            if (u.mana < content.spells.maxMana) ++u.mana;
        }
    }

    // 2. TTL призванных: мана тает, по нулю существо теряет HP.
    if ((state.tick % period) == 0) {
        for (UnitState& u : state.units) {
            if (!u.alive || !u.summoned) continue;
            if (u.mana > 0) --u.mana;
            else damageUnit(state, u, 6, -1, false);
        }
    }

    // 3. Площадные заклинания. Смерч идёт по оригинальной схеме: раз в
    // period тиков проверяет бордюр клетки попадания, наносит 15 урона и
    // только затем сдвигается на ±2 px по каждой оси. Между шагами фазы
    // он остаётся на месте; кадр при этом продолжает анимацию.
    const int mapW = content.map.width > 0 ? int(content.map.width)
                                           : state.grid.width;
    const int mapH = content.map.height > 0 ? int(content.map.height)
                                            : state.grid.height;
    for (std::size_t i = 0; i < state.spellFields.size();) {
        SpellField& f = state.spellFields[i];
        if (f.ticks <= 0) {
            state.spellFields.erase(state.spellFields.begin() + std::ptrdiff_t(i));
            continue;
        }
        if (f.spell == 14) {
            // Старые сейвы/тестовые поля без px/py: центр клетки, без
            // дрейфа, фаза с нуля. Новые поля эти координаты уже имеют.
            if (f.px < 0 || f.py < 0) {
                f.px = f.x * kCellUnits + kCellUnits / 2;
                f.py = f.y * kCellUnits + kCellUnits / 2;
                f.pvx = 0;
                f.pvy = 0;
                f.phase = 0;
            }
            // Оригинал: time--; if (!time) die — на последнем тике смерч
            // исчезает до проверки клетки и урона.
            --f.ticks;
            if (f.ticks <= 0) {
                state.spellFields.erase(state.spellFields.begin() +
                                        std::ptrdiff_t(i));
                continue;
            }
            const int period = f.period > 0 ? f.period : 3;
            f.phase = (f.phase + 1) % period;
            if (f.phase != 0) {
                ++i;
                continue;
            }

            const int cx = cellFromSubPixel(f.px);
            const int cy = cellFromSubPixel(f.py);
            const int tx = cx + 1;
            const int ty = cy - 1;
            const bool border =
                cx < 0 || cy < 0 || cx >= mapW || cy >= mapH ||
                tx < 0 || ty < 0 || tx >= mapW || ty >= mapH ||
                resolveTile(content.map, tx, ty) == 0;
            if (border) {
                state.spellFields.erase(state.spellFields.begin() +
                                        std::ptrdiff_t(i));
                continue;
            }
            for (UnitState& u : state.units) {
                if (!u.alive) continue;
                if (u.x / kCellUnits != tx || u.y / kCellUnits != ty)
                    continue;
                const int force = f.damage > 0 ? f.damage : 15;
                damageUnit(state, u, force, -1, true);
            }
            // Сдвиг после удара — как в оригинале (`hit(cell, 15);
            // pos += vel`). Следующая проверка бордюра будет через period.
            f.px += f.pvx;
            f.py += f.pvy;
            f.x = cellFromSubPixel(f.px);
            f.y = cellFromSubPixel(f.py);
            ++i;
            continue;
        }
        --f.ticks;
        if ((f.ticks % (f.period > 0 ? f.period : 1)) == 0) {
            for (UnitState& u : state.units) {
                if (!u.alive || u.owner == f.owner) continue;
                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                const int dx = ux > f.x ? ux - f.x : f.x - ux;
                const int dy = uy > f.y ? uy - f.y : f.y - uy;
                if ((dx > dy ? dx : dy) > f.radius) continue;
                int force = f.damage;
                if (f.damageRandom > 0)
                    force += randomBelow(state, f.damageRandom + 1);
                damageUnit(state, u, force, -1, true);
            }
        }
        ++i;
    }

    // 4. Огненный пояс: 5 урона всем вокруг носителя каждый тик, включая своих.
    for (UnitState& u : state.units) {
        if (!u.alive || u.auraTicks <= 0) continue;
        --u.auraTicks;
        for (UnitState& other : state.units) {
            if (!other.alive || other.inside || other.id == u.id) continue;
            const int dx = std::abs(other.x / kCellUnits - u.x / kCellUnits);
            const int dy = std::abs(other.y / kCellUnits - u.y / kCellUnits);
            if (dx == 0 && dy == 0) continue;
            if (dx <= 1 && dy <= 1) damageUnit(state, other, 5, u.id, true);
        }
    }

    // 5. Бессмертие тикает вниз; «дальнее зрение» живёт revealTicks.
    for (UnitState& u : state.units)
        if (u.alive && u.invulnTicks > 0) --u.invulnTicks;
    if (state.revealTicks > 0) --state.revealTicks;
}

}  // namespace br
