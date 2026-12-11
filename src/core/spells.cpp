// core/spells — книга заклинаний: реализация.
#include "core/spells.h"

#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string fieldStr(const json::Value& obj, const char* key,
                     const std::string& fallback = {}) {
    const json::Value* v = obj.find(key);
    return v ? v->asString(fallback) : fallback;
}

SpellEffect effectOf(const std::string& name) {
    if (name == "summon") return SpellEffect::Summon;
    if (name == "rain") return SpellEffect::Rain;
    if (name == "tornado") return SpellEffect::Tornado;
    if (name == "heal") return SpellEffect::Heal;
    if (name == "reveal") return SpellEffect::Reveal;
    if (name == "aura") return SpellEffect::Aura;
    if (name == "crystal") return SpellEffect::Crystal;
    if (name == "raise") return SpellEffect::Raise;
    return SpellEffect::None;
}

}  // namespace

const SpellDef* SpellBook::find(int id) const {
    for (const SpellDef& s : spells)
        if (s.id == id) return &s;
    return nullptr;
}

tl::expected<SpellBook, LoadError> loadSpells(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    if (!root.isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "", "ожидался объект"});
    }

    auto bad = [&](std::string field, std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    SpellBook out;
    out.startMana = fieldInt(root, "start_mana", 64);
    out.maxMana = fieldInt(root, "max_mana", 240);
    out.regenPeriod = fieldInt(root, "regen_period", 6);
    const json::Value* list = root.find("spells");
    if (!list || !list->isArray()) return bad("spells", "нет массива spells");
    out.spells.clear();
    for (const json::Value& item : list->items()) {
        if (!item.isObject()) return bad("spells", "элемент spells не объект");
        SpellDef s;
        s.id = fieldInt(item, "id", -1);
        s.name = fieldStr(item, "name");
        s.caster = fieldStr(item, "caster");
        s.mana = fieldInt(item, "mana", 0);
        s.minMana = fieldInt(item, "min_mana", s.mana);
        s.range = fieldInt(item, "range", 1);
        s.target = fieldStr(item, "target", "self");
        s.effect = effectOf(fieldStr(item, "effect"));
        s.summonType = fieldInt(item, "summon_type", -1);
        s.summonHp = fieldInt(item, "summon_hp", 0);
        s.summonTtl = fieldInt(item, "summon_ttl", 0);
        s.radius = fieldInt(item, "radius", 0);
        s.damage = fieldInt(item, "damage", 0);
        s.damageRandom = fieldInt(item, "damage_random", 0);
        s.ticks = fieldInt(item, "ticks", 0);
        s.period = fieldInt(item, "period", 1);
        s.duration = fieldInt(item, "duration", 0);
        s.healMax = fieldInt(item, "heal_max", 64);
        s.healCostPerHp = fieldInt(item, "heal_cost_per_hp", 2);
        s.revealRadius = fieldInt(item, "reveal_radius", 2);
        s.auraRadius = fieldInt(item, "aura_radius", 1);
        s.auraDamage = fieldInt(item, "aura_damage", 5);
        s.manaPerSkeleton = fieldInt(item, "mana_per_skeleton", 60);
        s.dropCount = fieldInt(item, "drop_count", 4);
        s.starsCount = fieldInt(item, "stars_count", 4);
        if (s.effect == SpellEffect::None) {
            return bad(std::to_string(s.id),
                       "заклинание " + std::to_string(s.id) +
                           " имеет неизвестный effect");
        }
        if (s.id < 0 || s.mana < 0)
            return bad(std::to_string(s.id), "плохие id/mana");
        out.spells.push_back(s);
    }
    return out;
}

std::string loadSpells(const std::string& path, SpellBook& out) {
    auto result = loadSpells(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br
