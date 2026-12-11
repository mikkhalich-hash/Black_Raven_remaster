// core/spells — книга заклинаний из assets/data/spells.json.
//
// Данные восстановлены из magic.json (WLIC/WMAGIC): 12 заклинаний, цены
// маны, дальности, типы цели и эффекты. Баланс не хардкодится: ядро берёт
// всё из файла, поэтому цены можно править без пересборки.
//
// Зависимости: core/json.h, <string>, <vector>.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Что делает заклинание.
enum class SpellEffect {
    None = 0,
    Summon = 1,   // призыв существа (скорпион, паук, стеногрыз, демон)
    Rain = 2,     // огненный дождь по площади
    Tornado = 3,  // смерч, урон раз в 3 тика
    Heal = 4,     // лечение до 64 HP (2 маны за HP)
    Reveal = 5,   // дальнее/чёрное зрение
    Aura = 6,     // огненный пояс вокруг цели
    Crystal = 7,  // хрустальная сфера (бессмертие)
    Raise = 8,    // поднятие скелетов из трупов
};

// Описание одного заклинания.
struct SpellDef {
    int id = 0;
    std::string name;
    std::string caster;   // "волшебник", "варлок", "священник", "некромант"
    int mana = 0;
    int minMana = 0;
    int range = 1;
    std::string target;   // self / point / unit
    SpellEffect effect = SpellEffect::None;

    int summonType = -1;
    int summonHp = 0;
    int summonTtl = 0;

    int radius = 0;
    int damage = 0;
    int damageRandom = 0;
    int ticks = 0;
    int period = 1;
    int duration = 0;
    int healMax = 64;
    int healCostPerHp = 2;
    int revealRadius = 2;
    int auraRadius = 1;
    int auraDamage = 5;
    int manaPerSkeleton = 60;
    int dropCount = 4;    // огненный дождь: число капель (Глава 07 §7.5.1)
    int starsCount = 4;   // звёзды зрения: число искр (§7.5.5)
};

// Все заклинания игры.
struct SpellBook {
    int startMana = 64;
    int maxMana = 240;
    int regenPeriod = 6;
    std::vector<SpellDef> spells;

    // Описание по номеру действия (10..21); nullptr, если номера нет.
    const SpellDef* find(int id) const;
};

// Читает spells.json.
//
// Вход: path — путь к файлу; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
[[nodiscard]] tl::expected<SpellBook, LoadError> loadSpells(
    const std::string& path);
std::string loadSpells(const std::string& path, SpellBook& out);

}  // namespace br
