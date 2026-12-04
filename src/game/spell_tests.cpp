// game/spell_tests — проверка книги заклинаний и эффектов.
#include "game/spell_tests.h"

#include <cstdio>
#include <string>

#include "core/sim.h"

namespace br {

namespace {

UnitState* findUnit(SimState& sim, int id) {
    for (UnitState& u : sim.units)
        if (u.id == id) return &u;
    return nullptr;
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

    std::printf("итог: %s\n", fails == 0 ? "магия работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
