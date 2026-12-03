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
    for (int t = 0; t < 30; ++t) stepSim(sim, content);
    foe = findUnit(sim, foeId);
    check("дождь нанёс урон", !foe->alive || foe->hp < hpBefore);

    // 3. Лечение (16) союзника.
    caster = findUnit(sim, casterId);
    caster->type = 5;   // священник
    caster->mana = 240;
    caster->x = (foe ? foe->x : caster->x) - kCellUnits;
    caster->y = foe ? foe->y : caster->y;
    UnitState* ally = allyId >= 0 ? findUnit(sim, allyId) : nullptr;
    if (!ally) ally = caster;
    ally->x = caster->x;
    ally->y = caster->y + kCellUnits;
    ally->hp = 10;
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

    std::printf("итог: %s\n", fails == 0 ? "магия работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
