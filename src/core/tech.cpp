// core/tech — дерево исследований: реализация.
//
// Подробное описание — в core/tech.h.
#include "core/tech.h"

#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback = 0) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

tl::expected<TechTree, LoadError> loadTech(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;

    auto bad = [&](std::string field, std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    TechTree out;
    if (const json::Value* base = root.find("base")) {
        out.baseWarriorForce = fieldInt(*base, "warrior_force", 3);
        out.baseHorsemanForce = fieldInt(*base, "horseman_force", 4);
        out.baseArcherShot = fieldInt(*base, "archer_shot_damage", 3);
        out.baseDefense = fieldInt(*base, "defense", 0);
        out.baseHorseSpeed = fieldInt(*base, "horse_speed", 2);
    }

    out.research.clear();
    const json::Value* list = root.find("research");
    if (!list) return bad("research", "нет раздела research");

    for (const json::Value& item : list->items()) {
        Research r;
        r.id = fieldStr(item, "id");
        r.name = fieldStr(item, "name");
        r.building = fieldStr(item, "building");
        r.buildingType = fieldInt(item, "building_type", -1);
        r.effect = fieldStr(item, "effect");
        if (r.id.empty()) return bad("research", "у ветки нет id");

        const json::Value* levels = item.find("levels");
        if (!levels || levels->items().empty())
            return bad(r.id, "у ветки " + r.id + " нет уровней");

        int previous = 0;
        for (const json::Value& lv : levels->items()) {
            TechStep l;
            l.level = fieldInt(lv, "level", previous + 1);
            l.cost = fieldInt(lv, "cost", 0);
            l.time = fieldInt(lv, "time", 0);
            l.warriorForce = fieldInt(lv, "warrior_force", 0);
            l.horsemanForce = fieldInt(lv, "horseman_force", 0);
            l.defense = fieldInt(lv, "defense", 0);
            l.shotDamage = fieldInt(lv, "shot_damage", 0);
            l.vision = fieldInt(lv, "vision", 0);
            l.scan = fieldInt(lv, "scan", 0);
            l.speed = fieldInt(lv, "speed", 0);
            const json::Value* human = lv.find("human");
            const json::Value* kung = lv.find("kung");
            if (human || kung) {
                if (r.id != "archer" || !human || !kung ||
                    !human->isObject() || !kung->isObject())
                    return bad(r.id,
                               "поля human/kung допустимы только парой "
                               "в ветке archer");
                auto readSide = [&](const json::Value& side,
                                    ArcherTechStep& dst) -> bool {
                    dst.shotDamage =
                        fieldInt(side, "shot_damage", 0);
                    dst.attackRange =
                        fieldInt(side, "attack_range", 0);
                    dst.scan = fieldInt(side, "scan", 0);
                    if (dst.shotDamage < 0 || dst.attackRange < 0 ||
                        dst.scan < 0) {
                        return false;
                    }
                    return true;
                };
                if (!readSide(*human, l.humanArcher) ||
                    !readSide(*kung, l.kungArcher)) {
                    return bad(r.id,
                               "отрицательные характеристики archer");
                }
                l.hasArcherSides = true;
                // Совместимость для старых потребителей techLevelFor:
                // общие поля отражают человеческую строку cARC.
                l.shotDamage = l.humanArcher.shotDamage;
                l.scan = l.humanArcher.scan;
            }
            if (l.level <= previous)
                return bad(r.id, "уровни ветки " + r.id + " идут не по порядку");
            if (l.cost < 0 || l.time < 0)
                return bad(r.id, "отрицательная цена или время в " + r.id);
            previous = l.level;
            r.levels.push_back(l);
        }
        out.research.push_back(r);
    }

    // Порядок веток — часть контракта с симуляцией (индекс side * 7 + branch
    // в SideResearch). Случайная перестановка в JSON не должна ломать
    // апгрейды молча.
    static const char* const kExpected[] = {
        "archer", "blade", "shield", "horse",
        "cleric_spells", "wizard_spells", "development"};
    if (out.research.size() != 7) {
        return bad("research",
                   "ожидалось 7 веток, найдено " +
                       std::to_string(out.research.size()));
    }
    for (std::size_t i = 0; i < 7; ++i) {
        if (out.research[i].id != kExpected[i]) {
            return bad("research",
                       "ветка " + std::to_string(i) + " — «" +
                           out.research[i].id + "», ожидалась «" +
                           kExpected[i] + "»");
        }
    }

    return out;
}


const Research* findResearch(const TechTree& tree, const std::string& id) {
    for (const Research& r : tree.research)
        if (r.id == id) return &r;
    return nullptr;
}

// Номер ветки в дереве. Описание — в tech.h.
int researchIndex(const TechTree& tree, const std::string& id) {
    for (std::size_t i = 0; i < tree.research.size(); ++i)
        if (tree.research[i].id == id) return int(i);
    return -1;
}

int techMaxLevel(const TechTree& tree, const std::string& id) {
    const Research* r = findResearch(tree, id);
    if (!r) return 0;
    int maxLevel = 0;
    for (const TechStep& step : r->levels)
        if (step.level > maxLevel) maxLevel = step.level;
    return maxLevel;
}

TechStep techLevelFor(const TechTree& tree, const std::string& id, int level) {
    TechStep result;
    result.warriorForce = tree.baseWarriorForce;
    result.horsemanForce = tree.baseHorsemanForce;
    result.shotDamage = tree.baseArcherShot;
    result.defense = tree.baseDefense;
    result.speed = tree.baseHorseSpeed;

    const Research* r = findResearch(tree, id);
    if (!r || level <= 0) return result;

    const TechStep* taken = nullptr;
    for (const TechStep& l : r->levels)
        if (l.level <= level) taken = &l;
    if (!taken) return result;

    result.level = taken->level;
    result.cost = taken->cost;
    result.time = taken->time;
    if (taken->warriorForce > 0) result.warriorForce = taken->warriorForce;
    if (taken->horsemanForce > 0) result.horsemanForce = taken->horsemanForce;
    if (taken->shotDamage > 0) result.shotDamage = taken->shotDamage;
    if (taken->defense > 0) result.defense = taken->defense;
    if (taken->vision > 0) result.vision = taken->vision;
    if (taken->scan > 0) result.scan = taken->scan;
    if (taken->speed > 0) result.speed = taken->speed;
    return result;
}

ArcherTechStep archerTechFor(const TechTree& tree, int faction, int level) {
    if (level <= 0) return {};
    const Research* r = findResearch(tree, "archer");
    if (!r) return {};
    const TechStep* taken = nullptr;
    for (const TechStep& l : r->levels)
        if (l.level <= level) taken = &l;
    if (!taken) return {};
    if (taken->hasArcherSides)
        return faction == 1 ? taken->kungArcher : taken->humanArcher;

    // Старые/модовые tech.json без human/kung: сохраняем прежнее поведение.
    ArcherTechStep legacy;
    legacy.shotDamage = taken->shotDamage;
    legacy.scan = taken->scan;
    return legacy;
}

}  // namespace br
