// core/level — лимиты миссии: реализация.
//
// Подробное описание — в core/level.h.
#include "core/level.h"

#include <algorithm>

#include "core/json.h"

namespace br {

namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Читает пределы одной стороны по префиксу (h или k).
SideLimits readSide(const json::Value& sides, char prefix) {
    SideLimits s;
    auto read = [&](const char* name, int fallback) {
        const std::string full = std::string(1, prefix) + name;
        return fieldInt(sides, full.c_str(), fallback);
    };
    s.tower = read("TOWER", s.tower);
    s.archer = read("ARC", s.archer);
    s.horse = read("HORSE", s.horse);
    s.shield = read("SHILD", s.shield);
    s.blade = read("BLADE", s.blade);
    s.maxCleric = read("maxC", s.maxCleric);
    s.maxWizard = read("maxW", s.maxWizard);
    s.maxB1 = read("maxB1", s.maxB1);
    s.maxB2 = read("maxB2", s.maxB2);
    // hWALL в данных бывает 0, 1 или 17 (код кнопки частокола) — наружу
    // отдаём флаг «стены можно строить».
    s.wall = read("WALL", 0) != 0 ? 1 : 0;
    return s;
}

}  // namespace

tl::expected<LevelLimits, LoadError> loadLevelLimits(
    const std::string& json) {
    auto invalid = [](std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, "",
                                        "", std::move(msg)});
    };

    // Контракт: при любой ошибке out.valid = false, даже если передан
    // объект от предыдущей карты.
    if (json.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::ParseError, "",
                                        "", "секция LEVEL пуста"});
    }
    json::Value root;
    std::string err;
    if (!json::parse(json, root, err)) {
        return tl::unexpected(LoadError{LoadError::Code::ParseError, "",
                                        "", std::move(err)});
    }
    if (!root.isObject()) return invalid("LEVEL: ожидался объект");
    const json::Value* sides = root.find("sides");
    if (!sides || !sides->isObject()) return invalid("LEVEL: нет объекта sides");

    LevelLimits lim;
    lim.sides[0] = readSide(*sides, 'h');
    lim.sides[1] = readSide(*sides, 'k');
    lim.level = fieldInt(*sides, "LEVEL", 0);
    lim.master = fieldInt(*sides, "MASTER", 0);
    lim.levMax = fieldInt(*sides, "levMAX", 1);
    lim.lev1st = fieldInt(*sides, "lev1ST", 150);
    lim.levDel = fieldInt(*sides, "levDEL", 100);
    lim.levTyp = fieldInt(*sides, "levTYP", 0);
    lim.pntX = fieldInt(*sides, "pntX", 32);
    lim.pntY = fieldInt(*sides, "pntY", 31);
    lim.pntDel = fieldInt(*sides, "pntDEL", 22);
    lim.pntTar = fieldInt(*sides, "pntTAR", 0);
    // peon_W: в оригинале два байта (лес, золото). Принимаем и массив,
    // и одно число (тогда золото = 1), и отсутствие поля (2/1).
    if (const json::Value* pw = sides->find("peon_W")) {
        if (pw->isArray()) {
            const std::vector<json::Value>& v = pw->items();
            lim.peonWood = v.empty() ? 2 : std::max(0, v[0].asInt(2));
            lim.peonGold = v.size() < 2 ? 1 : std::max(0, v[1].asInt(1));
            lim.peonW = lim.peonWood;
        } else {
            lim.peonW = fieldInt(*sides, "peon_W", 0);
            lim.peonWood = std::max(0, lim.peonW);
            lim.peonGold = 1;
        }
    }
    if (const json::Value* rally = root.find("rally")) {
        if (!rally->isObject()) return invalid("LEVEL: rally должен быть объектом");
        lim.pntX = fieldInt(*rally, "pntX", lim.pntX);
        lim.pntY = fieldInt(*rally, "pntY", lim.pntY);
        lim.pntDel = fieldInt(*rally, "pntDEL", lim.pntDel);
    }

    // Границы — по мастер-документу (hTOWER 1..4 и т.д.), чтобы битые
    // данные не превращались в «нельзя исследовать».
    for (int i = 0; i < 2; ++i) {
        const SideLimits& s = lim.sides[i];
        const std::string who = (i == 0) ? "h" : "k";
        if (s.tower < 1 || s.tower > 4)
            return invalid("LEVEL: " + who + "TOWER вне 1..4");
        if (s.archer < 0 || s.archer > kMaxArcherLevel)
            return invalid("LEVEL: " + who + "ARC вне 0..2");
        if (s.horse < 0 || s.horse > kMaxHorseLevel)
            return invalid("LEVEL: " + who + "HORSE вне 0..3");
        if (s.shield < 0 || s.shield > kMaxShieldLevel)
            return invalid("LEVEL: " + who + "SHILD вне 0..2");
        if (s.blade < 0 || s.blade > kMaxBladeLevel)
            return invalid("LEVEL: " + who + "BLADE вне 0..2");
        if (s.maxCleric < 0 || s.maxCleric > 3)
            return invalid("LEVEL: " + who + "maxC вне 0..3");
        if (s.maxWizard < 0 || s.maxWizard > 3)
            return invalid("LEVEL: " + who + "maxW вне 0..3");
        if (s.maxB1 < 0 || s.maxB1 > 2)
            return invalid("LEVEL: " + who + "maxB1 вне 0..2");
        if (s.maxB2 < 0 || s.maxB2 > 4)
            return invalid("LEVEL: " + who + "maxB2 вне 0..4");
    }
    if (lim.master < 0 || lim.master > 1) return invalid("LEVEL: MASTER вне 0..1");
    if (lim.levMax < 0 || lim.lev1st < 0 || lim.levDel < 0)
        return invalid("LEVEL: отрицательные параметры волн");
    // Таймеры умножаются на 8/100 в ИИ; без верхней границы int
    // переполняется, а огромный levMAX заставляет волну считать размер
    // практически бесконечно.
    constexpr int kMaxLevelWaveSize = 256;
    constexpr int kMaxLevelWaveTimer = 1000000;
    if (lim.levMax > kMaxLevelWaveSize)
        return invalid("LEVEL: levMAX вне 0..256");
    if (lim.lev1st > kMaxLevelWaveTimer || lim.levDel > kMaxLevelWaveTimer)
        return invalid("LEVEL: lev1ST/levDEL вне 0..1000000");

    lim.valid = true;
    return lim;
}

int limitsIndexForSide(int side, int playerSide) {
    if (side < 0 || side > 1) return -1;
    // Сторона игрока — свой блок (h* при MASTER=0, k* при MASTER=1).
    if (playerSide >= 0 && side == playerSide) return side;
    // ИИ (и обе стороны демо-битвы): в оригинале pntINI всегда читает k*.
    return kComputerLimitsIndex;
}

int researchLimit(const LevelLimits& limits, int side,
                  const std::string& branchId) {
    if (side < 0 || side > 1) return 0;
    // h*/k* — стартовые уровни, а не потолок. Потолки — правила оригинала.
    if (branchId == "archer") return kMaxArcherLevel;
    if (branchId == "blade") return kMaxBladeLevel;
    if (branchId == "shield") return kMaxShieldLevel;
    if (branchId == "horse") return kMaxHorseLevel;
    if (branchId == "cleric_spells") {
        if (limits.valid) return limits.sides[side].maxCleric;
        return kMaxSpellResearchLevel;
    }
    if (branchId == "wizard_spells") {
        if (limits.valid) return limits.sides[side].maxWizard;
        return kMaxSpellResearchLevel;
    }
    if (branchId == "development") return kMaxDevelopmentLevel;
    return 0;
}

int researchCap(const TechTree& tech, const LevelLimits& limits, int side,
                const std::string& branchId) {
    if (side < 0 || side > 1) return 0;
    const int techMax = techMaxLevel(tech, branchId);
    if (techMax <= 0) return 0;
    int cap = techMax;
    if (branchId == "archer")
        cap = std::min(cap, kMaxArcherLevel);
    else if (branchId == "blade")
        cap = std::min(cap, kMaxBladeLevel);
    else if (branchId == "shield")
        cap = std::min(cap, kMaxShieldLevel);
    else if (branchId == "horse")
        cap = std::min(cap, kMaxHorseLevel);
    else if (branchId == "cleric_spells") {
        if (limits.valid) cap = std::min(cap, limits.sides[side].maxCleric);
    } else if (branchId == "wizard_spells") {
        if (limits.valid) cap = std::min(cap, limits.sides[side].maxWizard);
    } else if (branchId == "development") {
        cap = std::min(cap, kMaxDevelopmentLevel);
    }
    return std::max(0, cap);
}

bool isUnitAllowedByFortCap(const LevelLimits& limits, int limitsIndex,
                            int unitType) {
    if (!limits.valid || (limitsIndex != 0 && limitsIndex != 1)) return true;
    const int towerCap = limits.sides[limitsIndex].tower;
    if (towerCap <= 0) return true;
    int rank = 0;
    if (unitType == 4 || unitType == 13) rank = 1;
    else if (unitType == 3 || unitType == 12) rank = 2;
    else if (unitType == 8 || unitType == 17) rank = 3;
    else if (unitType == 7 || unitType == 16) rank = 4;
    return rank == 0 || rank <= towerCap;
}

bool isBuildingAllowedByLevel(const LevelLimits& limits, int side,
                              const std::string& buildingKey) {
    if (!limits.valid || (side != 0 && side != 1)) return true;
    const SideLimits& lim = limits.sides[side];

    int b1Rank = 0;
    if (buildingKey == "hut" || buildingKey == "shack") b1Rank = 1;
    else if (buildingKey == "sawmill" ||
             buildingKey == "sawmill_kungi")
        b1Rank = 2;

    int b2Rank = 0;
    if (buildingKey == "church" || buildingKey == "shrine") b2Rank = 1;
    else if (buildingKey == "smith" ||
             buildingKey == "smith_kungi")
        b2Rank = 2;
    else if (buildingKey == "stable" || buildingKey == "pen") b2Rank = 3;
    else if (buildingKey == "tower" ||
             buildingKey == "tower_kungi")
        b2Rank = 4;

    if (b1Rank > 0 && lim.maxB1 < b1Rank) return false;
    if (b2Rank > 0 && lim.maxB2 < b2Rank) return false;
    return true;
}

int requiredDevelopmentLevel(const std::string& buildingKey) {
    if (buildingKey == "church" || buildingKey == "shrine" ||
        buildingKey == "smith" || buildingKey == "smith_kungi")
        return 1;
    if (buildingKey == "stable" || buildingKey == "pen") return 2;
    if (buildingKey == "tower" || buildingKey == "tower_kungi") return 3;
    return 0;
}

}  // namespace br
