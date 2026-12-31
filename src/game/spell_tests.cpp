// game/spell_tests — проверка книги заклинаний и эффектов.
#include "game/spell_tests.h"

#include <cstdio>
#include <string>

#include "core/sim.h"
#include "core/content_validate.h"

namespace br {

namespace {

UnitState* findUnit(SimState& sim, int id) {
    for (UnitState& u : sim.units)
        if (u.id == id) return &u;
    return nullptr;
}

// Отпечаток состояния для проверки детерминизма: явное перечисление полей,
// чтобы забытое поле не пряталось за memcmp (паддинг, ABI).
std::string simFingerprint(const SimState& sim) {
    std::string s;
    char buf[512];

    for (const UnitState& u : sim.units) {
        std::snprintf(
            buf, sizeof buf,
            "U %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %zu %zu\n",
            u.id, u.type, u.owner, u.x, u.y, u.hp, u.mana, u.defense,
            int(u.alive), int(u.action), int(u.stance), u.direction, u.timer,
            u.targetId, u.attackPhase, u.attackTicksLeft, u.corpseView,
            u.corpseTicks, u.invulnTicks, int(u.summoned), u.pendingSpellId,
            u.pendingSpellTargetId, u.pendingSpellX, u.pendingSpellY,
            u.path.size(), u.waypoints.size());
        s += buf;
    }
    for (const BuildingState& b : sim.buildings) {
        std::snprintf(buf, sizeof buf,
                      "B %d %d %d %d %d %d %d %d %d %d %zu\n", b.id, b.type,
                      b.owner, b.cx, b.cy, b.hp, int(b.alive), b.buildProgress,
                      b.stock, b.produceType, b.queue.size());
        s += buf;
    }
    for (const ShotEffect& e : sim.effects) {
        std::snprintf(buf, sizeof buf,
                      "E %d %d %d %d %d %d %d %d %d %d\n", e.sprite, e.frame,
                      e.x0, e.y0, e.x1, e.y1, e.ticks, e.duration, e.direction,
                      int(e.directional));
        s += buf;
    }
    for (const SpellField& f : sim.spellFields) {
        std::snprintf(buf, sizeof buf,
                      "F %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
                      f.x, f.y, f.radius, f.damage, f.damageRandom, f.period,
                      f.ticks, f.owner, f.spell, f.drops, f.vx, f.vy, f.px,
                      f.py, f.pvx, f.pvy, f.phase);
        s += buf;
    }
    std::snprintf(buf, sizeof buf, "R %d %d %d %d T %d RPG %u N %d %d\n",
                  sim.revealX, sim.revealY, sim.revealRadius, sim.revealTicks,
                  sim.tick, sim.rng, sim.nextUnitId, sim.nextBuildingId);
    s += buf;
    return s;
}

}  // namespace

int runSpellTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    check("в книге 12 заклинаний", content.spells.spells.size() == 12);
    check("цены маны заданы", content.spells.maxMana == 240);
    check("контент проходит validateContent", validateContent(content, true));

    SimState sim = initSim(content, simSeed);
    // Тест проверяет сами эффекты; исследования открываем заранее.
    sim.research[0].wizard = 3;
    sim.research[0].cleric = 3;
    int casterId = -1;
    int allyId = -1;
    int foeId = -1;
    for (const UnitState& u : sim.units) {
        if (!u.alive) continue;
        if (u.owner == 0 && casterId < 0) casterId = u.id;
        else if (u.owner == 0 && allyId < 0) allyId = u.id;
        else if (u.owner == 1 && foeId < 0) foeId = u.id;
    }
    if (casterId < 0 || foeId < 0) {
        std::printf("магия: нет юнитов на карте\n");
        return 1;
    }
    UnitState* caster = findUnit(sim, casterId);

    // 0. Классы магов не пересекаются: 10..12 — волшебник, 13..15 — варлок.
    {
        std::string why;
        caster->type = 6;
        check("волшебник не кастует заклинание варлока",
              !orderSpell(sim, content, casterId, 13, -1, 0, 0, &why));
        caster->type = 15;
        check("варлок не кастует заклинание волшебника",
              !orderSpell(sim, content, casterId, 10, -1, 0, 0, &why));
        caster->type = 6;
    }

    // 1. Призыв скорпиона (10) — новый юнит типа 20.
    caster->type = 6;   // волшебник
    caster->mana = 240;
    const std::size_t before = sim.units.size();
    std::string why;
    const bool summoned =
        orderSpell(sim, content, casterId, 10, -1, 0, 0, &why);
    if (!summoned) std::printf("  причина: %s\n", why.c_str());
    check("призыв скорпиона", summoned);
    check("скорпион появился", sim.units.size() == before + 1);
    caster = findUnit(sim, casterId);   // push_back мог перевыделить вектор
    check("мана списана", caster->mana == 180);

    // 2. Огненный дождь (11) по врагу рядом.
    UnitState* foe = findUnit(sim, foeId);
    foe->x = caster->x + 3 * kCellUnits;
    foe->y = caster->y;
    const int hpBefore = foe->hp;
    const bool rained = orderSpell(sim, content, casterId, 11, -1,
                                   foe->x / kCellUnits, foe->y / kCellUnits,
                                   &why);
    if (!rained) std::printf("  причина: %s\n", why.c_str());
    check("огненный дождь", rained);
    // Дождь падает в случайные клетки: привязываем цель к первой капле,
    // чтобы проверить именно отложенный урон при приземлении.
    int dropX = -1;
    int dropY = -1;
    for (const ShotEffect& e : sim.effects)
        if (e.impactRain) {
            dropX = e.x1;
            dropY = e.y1;
            break;
        }
    if (dropX >= 0) {
        foe->x = dropX;
        foe->y = dropY;
    }
    for (int t = 0; t < 30; ++t) stepSim(sim, content);
    foe = findUnit(sim, foeId);
    check("дождь нанёс урон",
          dropX >= 0 && foe && (!foe->alive || foe->hp < hpBefore));

    // 3. Лечение (16) союзника. Дождь теперь бьёт и по своим — возвращаем
    // участников в строй, иначе тест проверял бы мёртвого союзника.
    caster = findUnit(sim, casterId);
    UnitState* ally = allyId >= 0 ? findUnit(sim, allyId) : nullptr;
    if (!ally) ally = caster;
    if (caster) {
        caster->alive = true;
        caster->hp = 100;
        caster->corpseView = -1;
        caster->action = UnitAction::Idle;
    }
    if (ally) {
        ally->alive = true;
        ally->hp = 10;
        ally->corpseView = -1;
        ally->action = UnitAction::Idle;
    }
    caster->type = 5;   // священник
    caster->mana = 240;
    caster->x = (foe ? foe->x : caster->x) - kCellUnits;
    caster->y = foe ? foe->y : caster->y;
    ally->x = caster->x;
    ally->y = caster->y + kCellUnits;
    const int allyHp = ally->hp;
    check("лечение", orderSpell(sim, content, casterId, 16, ally->id, 0, 0, &why));
    check("HP выросло", ally->hp > allyHp);

    // 4. Хрустальная сфера (21) — берём некроманта.
    caster->type = 14;
    caster->mana = 240;
    check("хрустальная сфера",
          orderSpell(sim, content, casterId, 21, ally->id, 0, 0, &why));
    check("бессмертие включено", ally->invulnTicks > 0);

    // 5. Поднятие скелетов (19) из трупа рядом.
    int corpseId = -1;
    for (UnitState& u : sim.units) {
        if (!u.alive && u.corpseView >= 0) {
            corpseId = u.id;
            u.x = caster->x + kCellUnits;
            u.y = caster->y;
            break;
        }
    }
    if (corpseId < 0) {
        // Своего трупа нет — делаем из дальнего врага.
        UnitState* victim = findUnit(sim, foeId);
        if (victim) {
            victim->alive = false;
            victim->hp = 0;
            victim->action = UnitAction::Dead;
            victim->corpseView = 7;
            corpseId = victim->id;
        }
    }
    if (corpseId >= 0) {
        caster->mana = 240;
        check("поднятие скелетов",
              orderSpell(sim, content, casterId, 19, -1, caster->x / kCellUnits,
                         caster->y / kCellUnits, &why));
        int skeletons = 0;
        for (const UnitState& u : sim.units)
            if (u.alive && u.type == 19 && u.owner == 0) ++skeletons;
        check("скелет появился", skeletons >= 1);
    }

    // 5б. «Оживление трупов»: эффект Raise ставит заказ на труп.
    {
        const SpellDef* raise = content.spells.find(19);
        check("заклинание 19 — SpellEffect::Raise",
              raise && raise->effect == SpellEffect::Raise);

        SimState rsim = initSim(content, simSeed);
        int raiserId = -1;
        for (UnitState& u : rsim.units) {
            if (!u.alive || u.owner != 0) continue;
            u.type = 14;
            u.mana = 240;
            raiserId = u.id;
            break;
        }
        UnitState corpse{};
        corpse.id = rsim.nextUnitId++;
        corpse.type = 4;
        corpse.owner = 1;
        corpse.x = 10 * kCellUnits + kCellUnits / 2;
        corpse.y = 10 * kCellUnits + kCellUnits / 2;
        corpse.alive = false;
        corpse.action = UnitAction::Dead;
        corpse.corpseView = 7;
        corpse.corpseTicks = 40;
        const int corpseId = corpse.id;
        rsim.units.push_back(corpse);
        check("orderRaise без заклинания 19 отклонён",
              raiserId >= 0 &&
                  !orderRaise(rsim, content, raiserId, corpseId));
        if (UnitState* raiser = findUnit(rsim, raiserId)) raiser->type = 6;
        rsim.research[0].cleric = 1;
        check("orderRaise волшебником отклонён",
              raiserId >= 0 &&
                  !orderRaise(rsim, content, raiserId, corpseId));
        if (UnitState* raiser = findUnit(rsim, raiserId)) raiser->type = 14;
        check("orderRaise по трупу отдаёт приказ",
              raiserId >= 0 &&
                  orderRaise(rsim, content, raiserId, corpseId));
        int nonRaiserId = -1;
        for (UnitState& u : rsim.units) {
            if (!u.alive || u.owner != 0 || u.id == raiserId) continue;
            u.type = 4;   // мечник: raise_dead нет
            nonRaiserId = u.id;
            break;
        }
        check("orderRaise не-магом отклонён",
              nonRaiserId >= 0 &&
                  !orderRaise(rsim, content, nonRaiserId, corpseId));
    }

    // 6. Обычный выстрел мага тратит 3 маны.
    {
        SimState msim = initSim(content, simSeed);
        int wizId = -1;
        int targetId = -1;
        for (UnitState& u : msim.units) {
            if (!u.alive) continue;
            if (u.owner == 0 && wizId < 0) {
                u.type = 6;
                u.mana = 10;
                wizId = u.id;
            } else if (u.owner == 1 && targetId < 0) {
                u.hp = 200;
                targetId = u.id;
            }
        }
        if (wizId >= 0 && targetId >= 0) {
            UnitState* w = findUnit(msim, wizId);
            UnitState* t = findUnit(msim, targetId);
            t->x = w->x + 2 * kCellUnits;
            t->y = w->y;
            orderAttack(msim, wizId, targetId);
            for (int i = 0; i < 6; ++i) stepSim(msim, content);
            w = findUnit(msim, wizId);
            check("обычный выстрел волшебника тратит 3 маны",
                  w && w->mana <= 8);
        }
    }

    // 7. Лечение врага отклонено.
    {
        caster = findUnit(sim, casterId);
        UnitState* enemy = findUnit(sim, foeId);
        if (caster && enemy) {
            caster->type = 5;
            caster->mana = 240;
            enemy->alive = true;
            enemy->owner = 1;   // после возможного поднятия скелета снова враг
            enemy->hp = 10;
            enemy->corpseView = -1;
            enemy->x = caster->x + kCellUnits;
            enemy->y = caster->y;
            check("лечение врага отклонено",
                  !orderSpell(sim, content, casterId, 16, enemy->id, 0, 0,
                              &why));
        }
    }

    // 8. Смерч исчезает при выходе за границу карты.
    {
        SimState tsim = initSim(content, simSeed);
        SpellField tornado;
        tornado.spell = 14;
        tornado.x = 0;
        tornado.y = 0;
        tornado.vx = -1;
        tornado.vy = -1;
        tornado.ticks = 50;
        tsim.spellFields.push_back(tornado);
        for (int t = 0; t < 10; ++t) stepSim(tsim, content);
        check("смерч исчезает за краем карты", tsim.spellFields.empty());
    }

    // 9. Все призывы и сгорание по TTL.
    {
        struct SummonCase {
            int spellId;
            int casterType;
            int expectedUnitType;
        };
        const SummonCase cases[] = {
            {10, 6, 20},
            {12, 6, 26},
            {13, 15, 18},
            {15, 15, 25},
        };
        for (const SummonCase& sc : cases) {
            SimState ssim = initSim(content, simSeed);
            ssim.research[0].wizard = 3;
            int wiz = -1;
            for (UnitState& u : ssim.units) {
                if (u.alive && u.owner == 0) {
                    u.type = sc.casterType;
                    u.mana = 240;
                    wiz = u.id;
                    break;
                }
            }
            std::string err;
            const bool ok = wiz >= 0 &&
                orderSpell(ssim, content, wiz, sc.spellId, -1, 0, 0, &err);
            int spawnedId = -1;
            for (const UnitState& u : ssim.units) {
                if (u.alive && u.summoned && u.type == sc.expectedUnitType)
                    spawnedId = u.id;
            }
            check("призыв: заклинание создало нужный тип существа",
                  ok && spawnedId >= 0);
            bool castSound = false;
            bool castFx = false;
            for (int sid : ssim.soundEvents)
                if (sid == 5) castSound = true;
            for (const ShotEffect& fx : ssim.effects)
                if (fx.sprite == content.effects.spriteIndex("stars"))
                    castFx = true;
            check("призыв: успешный каст дал звук и эффект",
                  ok && castSound && castFx);

            if (spawnedId >= 0) {
                if (UnitState* su = findUnit(ssim, spawnedId)) {
                    su->mana = 1;
                    su->hp = 1;
                }
                for (int t = 0; t < 120; ++t) stepSim(ssim, content);
                const UnitState* suAfter = findUnit(ssim, spawnedId);
                check("призыв: существо погибло после истечения TTL",
                      !suAfter || !suAfter->alive);
            }
        }
    }

    // 10. Огненный пояс (18).
    {
        SimState asim = initSim(content, simSeed);
        asim.research[0].cleric = 3;
        asim.units.clear();

        UnitState priest{};
        priest.id = asim.nextUnitId++;
        priest.type = 5;
        priest.owner = 0;
        priest.mana = 240;
        priest.hp = 100;
        priest.x = 10 * kCellUnits + kCellUnits / 2;
        priest.y = 10 * kCellUnits + kCellUnits / 2;
        priest.alive = true;

        UnitState target{};
        target.id = asim.nextUnitId++;
        target.type = 4;
        target.owner = 0;
        target.hp = 100;
        target.x = 11 * kCellUnits + kCellUnits / 2;
        target.y = 10 * kCellUnits + kCellUnits / 2;
        target.alive = true;

        UnitState foe{};
        foe.id = asim.nextUnitId++;
        foe.type = 13;
        foe.owner = 1;
        foe.hp = 100;
        foe.defense = 0;
        foe.x = 12 * kCellUnits + kCellUnits / 2;
        foe.y = 10 * kCellUnits + kCellUnits / 2;
        foe.alive = true;

        asim.units.push_back(priest);
        asim.units.push_back(target);
        asim.units.push_back(foe);
        asim.rebuildOccupancy();

        std::string err;
        const bool ok =
            orderSpell(asim, content, priest.id, 18, target.id, 0, 0, &err);
        stepSim(asim, content);
        const UnitState* fAfter = findUnit(asim, foe.id);
        check("огненный пояс (18): наносит урон соседнему врагу",
              ok && fAfter && fAfter->hp == 95);
    }

    // 11. Хрустальная сфера (21).
    {
        SimState csim = initSim(content, simSeed);
        csim.research[0].cleric = 3;
        csim.units.clear();

        UnitState necro{};
        necro.id = csim.nextUnitId++;
        necro.type = 14;
        necro.owner = 0;
        necro.mana = 240;
        necro.hp = 100;
        necro.x = 8 * kCellUnits + kCellUnits / 2;
        necro.y = 8 * kCellUnits + kCellUnits / 2;
        necro.alive = true;

        UnitState shielded{};
        shielded.id = csim.nextUnitId++;
        shielded.type = 4;
        shielded.owner = 0;
        shielded.hp = 40;
        shielded.defense = 0;
        shielded.x = 9 * kCellUnits + kCellUnits / 2;
        shielded.y = 8 * kCellUnits + kCellUnits / 2;
        shielded.alive = true;

        UnitState attacker{};
        attacker.id = csim.nextUnitId++;
        attacker.type = 13;
        attacker.owner = 1;
        attacker.hp = 100;
        attacker.x = 10 * kCellUnits + kCellUnits / 2;
        attacker.y = 8 * kCellUnits + kCellUnits / 2;
        attacker.alive = true;

        csim.units.push_back(necro);
        csim.units.push_back(shielded);
        csim.units.push_back(attacker);
        csim.rebuildOccupancy();

        std::string err;
        const bool ok =
            orderSpell(csim, content, necro.id, 21, shielded.id, 0, 0, &err);
        orderAttack(csim, attacker.id, shielded.id);
        for (int t = 0; t < 25; ++t) stepSim(csim, content);
        const UnitState* sAfter = findUnit(csim, shielded.id);
        check("хрустальная сфера (21): полностью блокирует урон",
              ok && sAfter && sAfter->alive && sAfter->hp == 40);
    }

    // 12. Дальнее зрение (17).
    {
        SimState rsim = initSim(content, simSeed);
        rsim.research[0].cleric = 3;
        rsim.units.clear();

        UnitState priest{};
        priest.id = rsim.nextUnitId++;
        priest.type = 5;
        priest.owner = 0;
        priest.mana = 240;
        priest.hp = 100;
        priest.x = 10 * kCellUnits + kCellUnits / 2;
        priest.y = 10 * kCellUnits + kCellUnits / 2;
        priest.alive = true;
        rsim.units.push_back(priest);

        std::string err;
        const bool ok =
            orderSpell(rsim, content, priest.id, 17, -1, 14, 14, &err);
        check("дальнее зрение (17): выставляет revealTicks и координаты",
              ok && rsim.revealTicks == 50 && rsim.revealX == 14 &&
                  rsim.revealY == 14);
        for (int t = 0; t < 50; ++t) stepSim(rsim, content);
        check("дальнее зрение (17): таймер обнуляется через 50 тиков",
              rsim.revealTicks == 0);
    }

    // 13. Смерч (14).
    {
        SimState tsim = initSim(content, simSeed);
        tsim.research[0].wizard = 3;
        tsim.units.clear();

        UnitState warlock{};
        warlock.id = tsim.nextUnitId++;
        warlock.type = 15;
        warlock.owner = 0;
        warlock.mana = 240;
        warlock.hp = 100;
        warlock.x = 10 * kCellUnits + kCellUnits / 2;
        warlock.y = 10 * kCellUnits + kCellUnits / 2;
        warlock.alive = true;

        UnitState victim{};
        victim.id = tsim.nextUnitId++;
        victim.type = 13;
        victim.owner = 1;
        victim.hp = 100;
        victim.defense = 0;
        victim.x = 13 * kCellUnits + kCellUnits / 2;
        victim.y = 9 * kCellUnits + kCellUnits / 2;
        victim.alive = true;

        tsim.units.push_back(warlock);
        tsim.units.push_back(victim);
        tsim.rebuildOccupancy();

        std::string err;
        const bool ok =
            orderSpell(tsim, content, warlock.id, 14, -1, 12, 10, &err);
        const SpellField* created =
            tsim.spellFields.empty() ? nullptr : &tsim.spellFields.back();
        check("смерч (14): пиксельный центр и скорость в пределах ±2 px",
              created &&
                  created->px == 12 * kCellUnits + kCellUnits / 2 &&
                  created->py == 10 * kCellUnits + kCellUnits / 2 &&
                  created->pvx >= -2 * kSubPixel &&
                  created->pvx <= 2 * kSubPixel &&
                  created->pvy >= -2 * kSubPixel &&
                  created->pvy <= 2 * kSubPixel);
        if (!tsim.spellFields.empty()) {
            tsim.spellFields.back().pvx = 0;
            tsim.spellFields.back().pvy = 0;
        }
        for (int t = 0; t < 5; ++t) stepSim(tsim, content);
        const UnitState* vAfter = findUnit(tsim, victim.id);
        check("смерч (14): наносит урон врагу в зоне действия",
              ok && vAfter && vAfter->hp < 100);
    }

    // 14. «Чёрное зрение» (20): заклинание-разведка по точке.
    // «Чёрное зрение» — школа некроманта (14), не священника (5).
    {
        SimState nsim = initSim(content, simSeed);
        nsim.research[0].cleric = 3;
        nsim.units.clear();

        UnitState priest{};
        priest.id = nsim.nextUnitId++;
        priest.type = 14;
        priest.owner = 0;
        priest.x = 10 * kCellUnits + kCellUnits / 2;
        priest.y = 10 * kCellUnits + kCellUnits / 2;
        priest.hp = 100;
        priest.alive = true;
        priest.mana = content.spells.maxMana;
        nsim.units.push_back(priest);

        const SpellDef* sp = content.spells.find(20);
        check("заклинание 20 есть в книге", sp != nullptr);
        if (sp) {
            check("заклинание 20 — SpellEffect::Reveal",
                  sp->effect == SpellEffect::Reveal);
            std::string err;
            const bool ok = orderSpell(nsim, content, priest.id, 20, -1, 12,
                                       10, &err);
            if (!ok) std::printf("  заклинание 20: %s\n", err.c_str());
            check("чёрное зрение (20): кастуется и задаёт область",
                  ok && nsim.revealTicks == 50 && nsim.revealX == 12 &&
                      nsim.revealY == 10 && nsim.revealRadius == 2);
            if (ok) {
                for (int t = 0; t < 50; ++t) stepSim(nsim, content);
                check("чёрное зрение (20): таймер гаснет через 50 тиков",
                      nsim.revealTicks == 0);
            }
        }
    }

    // 16. Успешное заклинание даёт звук каста и видимый эффект.
    {
        auto fresh = [&]() {
            SimState s = initSim(content, simSeed);
            s.units.clear();
            s.buildings.clear();
            s.effects.clear();
            s.soundEvents.clear();
            s.spellFields.clear();
            s.aiEnabled = 0;
            s.research[0].wizard = 3;
            s.research[0].cleric = 3;
            return s;
        };
        auto addUnit = [&](SimState& s, int type, int owner, int x, int y,
                           int hp, int mana) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            s.units.push_back(u);
            return u.id;
        };
        auto hasSound = [](const SimState& s, int id) {
            for (int sid : s.soundEvents)
                if (sid == id) return true;
            return false;
        };
        const int starSprite = content.effects.spriteIndex("stars");
        auto starCount = [&](const SimState& s) {
            int n = 0;
            for (const ShotEffect& fx : s.effects)
                if (fx.sprite == starSprite) ++n;
            return n;
        };
        std::string why;

        {
            SimState s = fresh();
            const int wiz = addUnit(s, 6, 0, 5, 5, 50, 240);
            const bool ok = orderSpell(s, content, wiz, 10, -1, 0, 0, &why);
            check("каст 10: звук и эффект призыва",
                  ok && hasSound(s, 5) && starCount(s) > 0);
        }
        {
            SimState s = fresh();
            const int wiz = addUnit(s, 6, 0, 5, 5, 50, 240);
            const bool ok = orderSpell(s, content, wiz, 11, -1, 8, 5, &why);
            check("каст 11: звук каста и видимые капли",
                  ok && hasSound(s, 5) && !s.effects.empty());
        }
        {
            SimState s = fresh();
            const int lock = addUnit(s, 15, 0, 5, 5, 60, 240);
            const bool ok = orderSpell(s, content, lock, 14, -1, 8, 5, &why);
            check("каст 14: звук и поле смерча",
                  ok && hasSound(s, 5) && !s.spellFields.empty());
        }
        {
            SimState s = fresh();
            const int priest = addUnit(s, 5, 0, 5, 5, 60, 240);
            const bool ok =
                orderSpell(s, content, priest, 17, -1, 8, 5, &why);
            check("каст 17: звук и четыре звезды",
                  ok && hasSound(s, 5) && starCount(s) == 4);
        }
        {
            SimState s = fresh();
            const int priest = addUnit(s, 5, 0, 5, 5, 60, 240);
            const int ally = addUnit(s, 4, 0, 6, 5, 100, 0);
            const bool ok =
                orderSpell(s, content, priest, 18, ally, 0, 0, &why);
            const UnitState* t = findUnit(s, ally);
            check("каст 18: звук, вспышка и пояс на цели",
                  ok && hasSound(s, 5) && starCount(s) > 0 && t &&
                      t->auraTicks > 0);
        }
        {
            SimState s = fresh();
            const int necro = addUnit(s, 14, 0, 5, 5, 60, 240);
            const int ally = addUnit(s, 4, 0, 6, 5, 100, 0);
            const bool ok =
                orderSpell(s, content, necro, 21, ally, 0, 0, &why);
            const UnitState* t = findUnit(s, ally);
            check("каст 21: звук, вспышка и сфера на цели",
                  ok && hasSound(s, 5) && starCount(s) > 0 && t &&
                      t->invulnTicks > 0);
        }
        {
            SimState s = fresh();
            const int necro = addUnit(s, 14, 0, 5, 5, 60, 240);
            const int corpse = addUnit(s, 4, 1, 6, 5, 0, 0);
            UnitState* c = findUnit(s, corpse);
            c->alive = false;
            c->action = UnitAction::Dead;
            c->corpseView = 7;
            c->corpseTicks = 100;
            s.rebuildOccupancy();
            const bool ok =
                orderSpell(s, content, necro, 19, -1, 5, 5, &why);
            const UnitState* skeleton = nullptr;
            for (const UnitState& u : s.units)
                if (u.alive && u.type == 19 && u.owner == 0)
                    skeleton = &u;
            check("каст 19: звук, эффект и скелет-призыв",
                  ok && hasSound(s, 5) && starCount(s) > 0 && skeleton &&
                      skeleton->summoned);
        }
        {
            SimState s = fresh();
            const int wiz = addUnit(s, 6, 0, 5, 5, 50, 240);
            const int ally = addUnit(s, 4, 0, 6, 5, 10, 0);
            const bool bad =
                orderSpell(s, content, wiz, 16, ally, 0, 0, &why);
            check("неудачный каст: без звука и эффекта",
                  !bad && s.soundEvents.empty() && s.effects.empty());
        }
    }

    // 15. Ручные дальние заклинания: маг подходит к цели и кастует в радиусе.
    {
        Content flat = content;
        flat.map.width = 24;
        flat.map.height = 16;
        flat.map.tiles.assign(24 * 16, 1);
        flat.map.units.clear();
        flat.buildings.clear();
        flat.map.triggers.clear();
        flat.map.zones.clear();

        auto fresh = [&](std::uint32_t salt) {
            SimState s = initSim(flat, simSeed + salt);
            s.units.clear();
            s.buildings.clear();
            s.triggers.clear();
            s.zones.clear();
            s.aiEnabled = 0;
            s.playerSide = 0;
            s.outcome = MissionOutcome::None;
            s.research[0].wizard = 3;
            s.research[0].cleric = 3;
            return s;
        };
        auto addUnit = [](SimState& s, int type, int owner, int x, int y,
                          int hp, int mana) {
            UnitState u;
            u.id = s.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = x * kCellUnits + kCellUnits / 2;
            u.y = y * kCellUnits + kCellUnits / 2;
            u.hp = hp;
            u.mana = mana;
            u.alive = true;
            s.units.push_back(u);
            s.rebuildOccupancy();
            return u.id;
        };
        auto runUntilCast = [&](SimState& s, int casterId) {
            for (int t = 0; t < 500; ++t) {
                UnitState* c = findUnit(s, casterId);
                if (!c || c->pendingSpellId < 0) return c;
                stepSim(s, flat);
            }
            return findUnit(s, casterId);
        };
        std::string why;

        {
            SimState s = fresh(101u);
            const int wiz = addUnit(s, 6, 0, 5, 5, 100, 240);
            const bool accepted = orderSpellManual(
                s, flat, wiz, 11, -1, 15, 5, &why);
            UnitState* c = findUnit(s, wiz);
            check("ручной каст 11: волшебник идёт к цели",
                  accepted && c && c->pendingSpellId == 11 &&
                      c->mana == 240 && c->action == UnitAction::Move);
            c = runUntilCast(s, wiz);
            check("ручной каст 11: огненный дождь после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 &&
                      !s.effects.empty());
        }
        {
            SimState s = fresh(102u);
            const int lock = addUnit(s, 15, 0, 5, 5, 100, 240);
            const bool accepted = orderSpellManual(
                s, flat, lock, 14, -1, 15, 5, &why);
            UnitState* c = findUnit(s, lock);
            check("ручной каст 14: варлок идёт к цели",
                  accepted && c && c->pendingSpellId == 14 &&
                      c->mana == 240 && c->action == UnitAction::Move);
            c = runUntilCast(s, lock);
            check("ручной каст 14: смерч после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 &&
                      !s.spellFields.empty());
        }
        {
            SimState s = fresh(103u);
            const int priest = addUnit(s, 5, 0, 5, 5, 100, 240);
            const int ally = addUnit(s, 4, 0, 15, 5, 10, 0);
            const bool accepted = orderSpellManual(
                s, flat, priest, 16, ally, 0, 0, &why);
            UnitState* c = findUnit(s, priest);
            check("ручной каст 16: священник идёт к раненому",
                  accepted && c && c->pendingSpellId == 16 &&
                      c->mana == 240 && c->action == UnitAction::Move);
            c = runUntilCast(s, priest);
            const UnitState* healed = findUnit(s, ally);
            check("ручной каст 16: лечение после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 && healed &&
                      healed->alive && healed->hp > 10);
        }
        {
            SimState s = fresh(104u);
            const int priest = addUnit(s, 5, 0, 5, 5, 100, 240);
            const bool accepted = orderSpellManual(
                s, flat, priest, 17, -1, 19, 5, &why);
            UnitState* c = findUnit(s, priest);
            check("ручной каст 17: дальнее зрение в пути",
                  accepted && c && c->pendingSpellId == 17 &&
                      c->action == UnitAction::Move);
            c = runUntilCast(s, priest);
            check("ручной каст 17: зрение после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 &&
                      s.revealTicks > 0 && s.revealX == 19 &&
                      s.revealY == 5);
        }
        {
            SimState s = fresh(105u);
            const int priest = addUnit(s, 5, 0, 5, 5, 100, 240);
            const int ally = addUnit(s, 4, 0, 15, 5, 100, 0);
            const bool accepted = orderSpellManual(
                s, flat, priest, 18, ally, 0, 0, &why);
            UnitState* c = findUnit(s, priest);
            check("ручной каст 18: священник идёт к цели пояса",
                  accepted && c && c->pendingSpellId == 18 &&
                      c->action == UnitAction::Move);
            c = runUntilCast(s, priest);
            const UnitState* target = findUnit(s, ally);
            check("ручной каст 18: пояс после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 && target &&
                      target->auraTicks > 0);
        }
        {
            SimState s = fresh(106u);
            const int necro = addUnit(s, 14, 0, 5, 5, 100, 240);
            const bool accepted = orderSpellManual(
                s, flat, necro, 20, -1, 19, 5, &why);
            UnitState* c = findUnit(s, necro);
            check("ручной каст 20: некромант идёт к цели зрения",
                  accepted && c && c->pendingSpellId == 20 &&
                      c->action == UnitAction::Move);
            c = runUntilCast(s, necro);
            check("ручной каст 20: чёрное зрение после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 &&
                      s.revealTicks > 0 && s.revealX == 19 &&
                      s.revealY == 5);
        }
        {
            SimState s = fresh(107u);
            const int necro = addUnit(s, 14, 0, 5, 5, 100, 240);
            const int ally = addUnit(s, 4, 0, 15, 5, 100, 0);
            const bool accepted = orderSpellManual(
                s, flat, necro, 21, ally, 0, 0, &why);
            UnitState* c = findUnit(s, necro);
            check("ручной каст 21: некромант идёт к цели сферы",
                  accepted && c && c->pendingSpellId == 21 &&
                      c->action == UnitAction::Move);
            c = runUntilCast(s, necro);
            const UnitState* target = findUnit(s, ally);
            check("ручной каст 21: сфера после подхода",
                  c && c->pendingSpellId < 0 && c->mana < 240 && target &&
                      target->invulnTicks > 0);
        }
        {
            SimState s = fresh(108u);
            const int wiz = addUnit(s, 6, 0, 5, 5, 100, 240);
            const bool ok =
                orderSpellManual(s, flat, wiz, 10, -1, 0, 0, &why);
            const UnitState* c = findUnit(s, wiz);
            bool scorpion = false;
            for (const UnitState& u : s.units)
                if (u.alive && u.type == 20 && u.owner == 0)
                    scorpion = true;
            check("ручной призыв 10: без подхода и без отложенного каста",
                  ok && c && c->pendingSpellId < 0 && c->mana == 180 &&
                      scorpion);
        }
        {
            SimState s = fresh(109u);
            const int lock = addUnit(s, 15, 0, 5, 5, 100, 240);
            const bool accepted = orderSpellManual(
                s, flat, lock, 14, -1, 17, 5, &why);
            UnitState* c = findUnit(s, lock);
            check("отложенный каст: приказ подхода принят",
                  accepted && c && c->pendingSpellId == 14);
            orderStop(s, lock);
            c = findUnit(s, lock);
            check("отложенный каст: «Стой» снимает приказ",
                  c && c->pendingSpellId < 0 &&
                      c->action == UnitAction::Idle);
            for (int t = 0; t < 100; ++t) stepSim(s, flat);
            c = findUnit(s, lock);
            check("отложенный каст: после отмены магия не применяется",
                  c && c->mana == 240 && s.spellFields.empty());
        }
        {
            SimState s = fresh(110u);
            const int lock = addUnit(s, 15, 0, 5, 5, 100, 240);
            (void)orderSpellManual(s, flat, lock, 14, -1, 17, 5, &why);
            orderMove(s, lock, 6, 5, true, &flat);
            const UnitState* c = findUnit(s, lock);
            check("отложенный каст: новый приказ движения его снимает",
                  c && c->pendingSpellId < 0);
        }
        {
            SimState s = fresh(111u);
            const int priest = addUnit(s, 5, 0, 5, 5, 100, 240);
            const int ally = addUnit(s, 4, 0, 15, 5, 10, 0);
            (void)orderSpellManual(s, flat, priest, 16, ally, 0, 0, &why);
            UnitState* target = findUnit(s, ally);
            target->alive = false;
            target->hp = 0;
            target->action = UnitAction::Dead;
            target->corpseView = 7;
            target->corpseTicks = 40;
            s.rebuildOccupancy();
            stepSim(s, flat);
            const UnitState* c = findUnit(s, priest);
            check("отложенный каст: смерть цели отменяет подход",
                  c && c->pendingSpellId < 0 && c->mana == 240);
        }
        {
            SimState s = fresh(112u);
            const int priest = addUnit(s, 5, 0, 5, 5, 100, 240);
            const int enemy = addUnit(s, 4, 1, 15, 5, 100, 0);
            const bool accepted = orderSpellManual(
                s, flat, priest, 16, enemy, 0, 0, &why);
            const UnitState* c = findUnit(s, priest);
            check("ручной каст 16: враг не становится целью лечения",
                  !accepted && c && c->pendingSpellId < 0 &&
                      c->action == UnitAction::Idle && c->mana == 240);
        }
        {
            SimState s = fresh(113u);
            SpellField f;
            f.spell = 14;
            f.x = 5;
            f.y = 5;
            f.px = 5 * kCellUnits + kCellUnits / 2;
            f.py = 5 * kCellUnits + kCellUnits / 2;
            f.pvx = 2 * kSubPixel;
            f.pvy = -1 * kSubPixel;
            f.ticks = 100;
            f.period = 3;
            f.radius = 4;
            f.damage = 15;
            const int startPx = f.px;
            const int startPy = f.py;
            s.spellFields.push_back(f);
            stepSim(s, flat);
            stepSim(s, flat);
            check("смерч: между шагами фазы стоит на месте",
                  s.spellFields.size() == 1 &&
                      s.spellFields[0].px == startPx &&
                      s.spellFields[0].py == startPy);
            stepSim(s, flat);
            check("смерч: сдвиг ±2 px только на третьем тике фазы",
                  s.spellFields.size() == 1 &&
                      s.spellFields[0].px == startPx + 2 * kSubPixel &&
                      s.spellFields[0].py == startPy - kSubPixel);
            for (int t = 0; t < 21; ++t) stepSim(s, flat);
            check("смерч: за 24 тика дрейф ровно 16 px (1 клетка)",
                  s.spellFields.size() == 1 &&
                      s.spellFields[0].px == startPx + 16 * kSubPixel &&
                      s.spellFields[0].py == startPy - 8 * kSubPixel);
        }
        {
            SimState s = fresh(114u);
            s.tick = 1;
            const int lock = addUnit(s, 15, 0, 5, 5, 100, 240);
            const bool accepted =
                orderSpellManual(s, flat, lock, 14, -1, 6, 5, &why);
            UnitState* c = findUnit(s, lock);
            check("смерч: ручной каст ждёт такт TIC & 7",
                  accepted && c && c->pendingSpellId == 14 &&
                      s.spellFields.empty() && c->mana == 240);
            for (int t = 0; t < 7; ++t) stepSim(s, flat);
            c = findUnit(s, lock);
            check("смерч: до восьмого такта поле ещё не создано",
                  s.spellFields.empty() && c && c->pendingSpellId == 14 &&
                      c->mana == 240);
            stepSim(s, flat);
            c = findUnit(s, lock);
            check("смерч: после разрешённого такта каст выполнен",
                  !s.spellFields.empty() && c && c->mana < 240 &&
                      c->pendingSpellId < 0);
        }
        {
            SimState s = fresh(115u);
            SpellField f;
            f.spell = 14;
            f.x = 23;
            f.y = 5;
            f.px = 23 * kCellUnits + kCellUnits / 2;
            f.py = 5 * kCellUnits + kCellUnits / 2;
            f.ticks = 100;
            f.period = 3;
            s.spellFields.push_back(f);
            for (int t = 0; t < 3; ++t) stepSim(s, flat);
            check("смерч: клетка попадания на правом бордюре убивает поле",
                  s.spellFields.empty());
        }
        {
            SimState s = fresh(116u);
            const int lock = addUnit(s, 15, 0, 5, 5, 100, 2000);
            bool allCast = true;
            for (int i = 0; i < 25; ++i)
                if (!orderSpell(s, flat, lock, 14, -1, 12, 10, &why)) {
                    allCast = false;
                    break;
                }
            check("смерч: 25 одновременных полей, лимит 24 не применяется",
                  allCast && s.spellFields.size() == 25);
        }
    }

    // 16. Детерминизм: один seed — одинаковое состояние.
    {
        SimState a = initSim(content, simSeed);
        SimState b = initSim(content, simSeed);
        a.research[0].wizard = 3;
        b.research[0].wizard = 3;
        for (int t = 0; t < 40; ++t) {
            stepSim(a, content);
            stepSim(b, content);
        }
        check("детерминизм: одинаковый seed — одинаковое состояние",
              simFingerprint(a) == simFingerprint(b));

        SimState c = initSim(content, simSeed ^ 0x9E3779B9u);
        for (int t = 0; t < 40; ++t) stepSim(c, content);
        check("детерминизм: разный seed — разное состояние",
              simFingerprint(a) != simFingerprint(c));
    }

    std::printf("итог: %s\n", fails == 0 ? "магия работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
