// core/rules — чтение файлов правил.
//
// Подробное описание форматов и источников — в core/rules.h и в
// port/tools/gen_rules_json.py.
//
// Зависимости: core/json.h.
// Потокобезопасность: только чтение после загрузки.
#include "core/rules.h"

#include "core/assets.h"
#include "core/json.h"
#include "core/load_util.h"
#include "core/unit_limits.h"

namespace br {

int unitAttackRecoverTicks(const UnitStats& st) {
    return st.afterStrikeTicks > 0 ? st.afterStrikeTicks : 1;
}

int unitAttackWindupTicks(const UnitStats& st) {
    // В state machine тик начала фазы тоже тратится на уменьшение
    // attackTicksLeft; +1 даёт оригинальную длительность TimIMP+TimDEL+2.
    return st.strikeTicks < 0 ? 0 : st.strikeTicks + 1;
}

int unitAttackCycleTicks(const UnitStats& st) {
    const int recover = unitAttackRecoverTicks(st);
    return st.strikeTicks < 0 ? recover + 1
                              : st.strikeTicks + recover + 2;
}

namespace {

// Целое поле объекта с подстановкой по умолчанию.
int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Строковое поле объекта.
std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

const UnitStats* Rules::unit(int id) const {
    if (id >= 0 && std::size_t(id) < unitIndexById.size()) {
        const int idx = unitIndexById[std::size_t(id)];
        if (idx >= 0 && std::size_t(idx) < units.size() &&
            units[std::size_t(idx)].id == id)
            return &units[std::size_t(idx)];
    }
    for (const UnitStats& u : units)
        if (u.id == id) return &u;
    return nullptr;
}

const BuildingInfo* Rules::building(int id) const {
    if (id >= 0 && std::size_t(id) < buildingIndexById.size()) {
        const int idx = buildingIndexById[std::size_t(id)];
        if (idx >= 0 && std::size_t(idx) < buildings.size() &&
            buildings[std::size_t(idx)].id == id)
            return &buildings[std::size_t(idx)];
    }
    for (const BuildingInfo& b : buildings)
        if (b.id == id) return &b;
    return nullptr;
}

const BuildingInfo* Rules::buildingByKey(const std::string& key) const {
    if (key.empty()) return nullptr;
    for (const BuildingInfo& b : buildings)
        if (b.key == key) return &b;
    return nullptr;
}

tl::expected<Rules, LoadError> loadRulesFiles(
    const std::string& unitsPath, const std::string& buildingsPath) {
    Rules out;

    auto bad = [&](std::string msg) {
        std::string at = unitsPath;
        for (const std::string* cand : {&unitsPath, &buildingsPath}) {
            const std::string prefix = *cand + ": ";
            if (msg.compare(0, prefix.size(), prefix) == 0) {
                at = *cand;
                msg = msg.substr(prefix.size());
                break;
            }
        }
        const std::string field = (at == unitsPath) ? "units" : "buildings";
        return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                        std::move(at), field, std::move(msg)});
    };

    // --- units.json ---
    auto unitsLoaded = loadJsonFile(unitsPath);
    if (!unitsLoaded) {
        LoadError e = unitsLoaded.error();
        if (e.field.empty()) e.field = "units";
        return tl::unexpected(std::move(e));
    }
    const json::Value& unitsRoot = *unitsLoaded;
    const json::Value* units = unitsRoot.find("units");
    if (!units || !units->isArray()) return bad(unitsPath + ": нет массива units");

    out.units.clear();
    for (const json::Value& item : units->items()) {
        UnitStats u;
        u.id = fieldInt(item, "id", -1);
        u.name = fieldStr(item, "name");
        u.role = fieldStr(item, "role");
        u.health = fieldInt(item, "health", 0);
        u.mana = fieldInt(item, "mana", 0);
        u.attack = fieldInt(item, "attack", 0);
        u.defense = fieldInt(item, "defense", 0);
        u.sight = fieldInt(item, "sight", 0);
        u.scan = fieldInt(item, "scan", 0);
        u.guardScan = fieldInt(item, "guard_scan", 0);

        // Тайминги атаки.
        u.shotDamage = fieldInt(item, "shot_damage", 0);
        u.attackProjectile = fieldInt(item, "attack_projectile", 0);

        // Дальность, обзор, скан и труп.
        u.attackRange = fieldInt(item, "attack_range", 1);
    u.hireTicks = fieldInt(item, "hire_ticks", 100);
    u.hireCost = fieldInt(item, "hire_cost", 0);
    u.hireWood = fieldInt(item, "hire_wood", 0);
        if (const json::Value* req = item.find("requires");
            req && req->isArray()) {
            for (const json::Value& r : req->items()) {
                const std::string key = r.asString();
                if (!key.empty()) u.requiredBuildings.push_back(key);
            }
        }
        u.vision = fieldInt(item, "vision", 2);
        if (const json::Value* lc = item.find("leaves_corpse"))
            u.leavesCorpse = lc->asBool(true);
        u.corpseRotTicks = fieldInt(item, "corpse_rot_ticks", 0);

        // Оживление трупов: сколько маны и с какого расстояния.
        if (const json::Value* rd = item.find("raise_dead")) {
            u.canRaise = true;
            u.raiseMana = fieldInt(*rd, "mana", 60);
            u.raiseRange = fieldInt(*rd, "range", 1);
        }
        u.strikeTicks = fieldInt(item, "strike_ticks", -1);
        u.afterStrikeTicks = fieldInt(item, "after_strike_ticks", 0);
        // Цикл атаки — только производное от TimIMP/TimDEL (Глава 05 §1).
        // JSON-поле attack_ticks — устаревший дубль и источник расхождений:
        // больше не перекрывает формулу. У магов 5/6/14/15 в данных
        // afterStrikeTicks=2 — намеренное замедление порта до 5 тиков.
        u.attackTicks = unitAttackCycleTicks(u);

        // Способ боя и звуки — часть описания юнита.
        if (const json::Value* at = item.find("attack_type"))
            u.attackType = at->asString();
        if (const json::Value* snd = item.find("sounds")) {
            if (const json::Value* a = snd->find("attack"))
                u.soundAttack = (a->isNull() ? -1 : a->asInt(-1));
            if (const json::Value* sh = snd->find("shot"))
                u.soundShot = (sh->isNull() ? -1 : sh->asInt(-1));
            if (const json::Value* im = snd->find("impact")) {
                u.soundImpact.clear();
                if (im->isArray()) {
                    for (const json::Value& f : im->items())
                        u.soundImpact.push_back(f.asInt(-1));
                } else if (!im->isNull()) {
                    u.soundImpact.push_back(im->asInt(-1));
                }
            }
        }

        if (u.id < 0) return bad(unitsPath + ": у юнита нет id");
        if (u.name.empty())
            return bad(unitsPath + ": пустое имя у типа " + std::to_string(u.id));
        if (u.health <= 0)
            return bad(unitsPath + ": у типа " + std::to_string(u.id) +
                   " неположительное здоровье");
        if (u.defense < 0 || u.defense > 4)
            return bad(unitsPath + ": у типа " + std::to_string(u.id) +
                   " защита вне 0..4");
        out.units.push_back(std::move(u));
    }
    if (out.units.empty()) return bad(unitsPath + ": пустой список юнитов");
    out.unitIndexById.assign(kMaxUnitTypes, -1);
    for (std::size_t i = 0; i < out.units.size(); ++i) {
        const int id = out.units[i].id;
        if (id >= 0 && id < kMaxUnitTypes)
            out.unitIndexById[std::size_t(id)] = int(i);
    }

    // --- buildings.json ---
    auto buildingsLoaded = loadJsonFile(buildingsPath);
    if (!buildingsLoaded) {
        LoadError e = buildingsLoaded.error();
        if (e.field.empty()) e.field = "buildings";
        return tl::unexpected(std::move(e));
    }
    const json::Value& bRoot = *buildingsLoaded;
    const json::Value* blds = bRoot.find("buildings");
    if (!blds || !blds->isArray())
        return bad(buildingsPath + ": нет массива buildings");

    out.buildings.clear();
    for (const json::Value& item : blds->items()) {
        BuildingInfo b;
        b.id = fieldInt(item, "id", -1);
        b.name = fieldStr(item, "name");
        b.key = fieldStr(item, "key");
        b.health = fieldInt(item, "health", 0);
        b.tile = fieldInt(item, "tile", 0);
    b.buildTile = fieldInt(item, "build_tile", -1);
    b.icon = fieldInt(item, "icon", -1);
        b.owner = fieldInt(item, "owner", 0);
        b.vision = fieldInt(item, "vision", 3);
        b.size = fieldInt(item, "size", 3);

        if (const json::Value* cost = item.find("cost")) {
            if (cost->isObject()) {
                b.buildTicks = fieldInt(item, "build_ticks", 0);

                b.costMoney = fieldInt(*cost, "money", 0);
                b.costWood = fieldInt(*cost, "wood", 0);
                b.hasCost = true;
            }
        }
        // Список производимых юнитов: массив id из units.json.
        if (const json::Value* prod = item.find("produces")) {
            if (prod->isArray()) {
                for (const json::Value& v : prod->items())
                    b.produces.push_back(v.asInt(-1));
            }
        }
        // Иконки кнопок найма (номера в листе кнопок).
        if (const json::Value* mi = item.find("menu_icons")) {
            if (mi->isArray()) {
                for (const json::Value& v : mi->items())
                    b.menuIcons.push_back(v.asInt(-1));
            }
        }
        // Меню здания: kind (none/hire/research), branches, cancel, produces.
        if (const json::Value* menu = item.find("menu")) {
            if (menu->isObject()) {
                const std::string kind = fieldStr(*menu, "kind");
                if (kind == "hire") b.menu = BuildingMenu::Hire;
                else if (kind == "research") b.menu = BuildingMenu::Research;
                if (const json::Value* br = menu->find("branches")) {
                    if (br->isArray())
                        for (const json::Value& v : br->items())
                            b.researchBranches.push_back(v.asString());
                }
                if (const json::Value* c = menu->find("cancel"))
                    b.menuCancel = c->asBool(false);
                if (const json::Value* pr = menu->find("produces")) {
                    if (pr->isArray()) {
                        b.produces.clear();
                        for (const json::Value& v : pr->items())
                            b.produces.push_back(v.asInt(-1));
                    }
                }
            }
        }
        // Обратная совместимость: produces без menu = меню найма.
        if (b.menu == BuildingMenu::None && !b.produces.empty())
            b.menu = BuildingMenu::Hire;
        if (b.id < 0) return bad(buildingsPath + ": у здания нет id");
        out.buildings.push_back(std::move(b));
    }
    if (out.buildings.empty()) return bad(buildingsPath + ": пустой список");

    out.buildingIndexById.assign(256, -1);
    for (std::size_t i = 0; i < out.buildings.size(); ++i) {
        const int id = out.buildings[i].id;
        if (id < 0) continue;
        if (std::size_t(id) >= out.buildingIndexById.size())
            out.buildingIndexById.resize(std::size_t(id) + 1, -1);
        out.buildingIndexById[std::size_t(id)] = int(i);
    }

    // tech.json читается один раз в loadTech (Content::tech): дублирующий
    // разбор здесь больше не нужен.
    return out;
}

// Совместимость: оба файла из одного каталога.
tl::expected<Rules, LoadError> loadRules(const std::string& dir) {
    return loadRulesFiles(dir + "/units.json", dir + "/buildings.json");
}

tl::expected<Rules, LoadError> loadRules(const AssetManifest& manifest) {
    return loadRulesFiles(resolveAsset(manifest, "units_rules"),
                          resolveAsset(manifest, "buildings"));
}



}  // namespace br
