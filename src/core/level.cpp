// core/level — лимиты миссии: реализация.
//
// Подробное описание — в core/level.h.
#include "core/level.h"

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
    char key[8] = {0};
    auto read = [&](const char* name, int fallback) {
        key[0] = prefix;
        key[1] = '\0';
        std::string full(key);
        full += name;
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

std::string loadLevelLimits(const std::string& json, LevelLimits& out) {
    // Контракт: при любой ошибке out.valid = false, даже если передан
    // объект от предыдущей карты.
    out.valid = false;
    if (json.empty()) return "секция LEVEL пуста";
    json::Value root;
    std::string err;
    if (!json::parse(json, root, err)) return err;
    if (!root.isObject()) return "LEVEL: ожидался объект";
    const json::Value* sides = root.find("sides");
    if (!sides || !sides->isObject()) return "LEVEL: нет объекта sides";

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
    lim.peonW = fieldInt(*sides, "peon_W", 0);
    if (const json::Value* rally = root.find("rally")) {
        if (!rally->isObject()) return "LEVEL: rally должен быть объектом";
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
            return "LEVEL: " + who + "TOWER вне 1..4";
        if (s.archer < 0 || s.archer > kMaxArcherLevel)
            return "LEVEL: " + who + "ARC вне 0..2";
        if (s.horse < 0 || s.horse > kMaxHorseLevel)
            return "LEVEL: " + who + "HORSE вне 0..3";
        if (s.shield < 0 || s.shield > kMaxShieldLevel)
            return "LEVEL: " + who + "SHILD вне 0..2";
        if (s.blade < 0 || s.blade > kMaxBladeLevel)
            return "LEVEL: " + who + "BLADE вне 0..2";
        if (s.maxCleric < 0 || s.maxCleric > 3)
            return "LEVEL: " + who + "maxC вне 0..3";
        if (s.maxWizard < 0 || s.maxWizard > 3)
            return "LEVEL: " + who + "maxW вне 0..3";
        if (s.maxB1 < 0 || s.maxB1 > 2)
            return "LEVEL: " + who + "maxB1 вне 0..2";
        if (s.maxB2 < 0 || s.maxB2 > 4)
            return "LEVEL: " + who + "maxB2 вне 0..4";
    }
    if (lim.master < 0 || lim.master > 1) return "LEVEL: MASTER вне 0..1";
    if (lim.levMax < 0 || lim.lev1st < 0 || lim.levDel < 0)
        return "LEVEL: отрицательные параметры волн";

    lim.valid = true;
    out = lim;
    return {};
}

int researchLimit(const LevelLimits& limits, int side,
                  const std::string& branchId) {
    (void)limits;   // стартовые уровни хранятся здесь, потолки — в правилах
    if (side < 0 || side > 1) return 0;
    // h*/k* — стартовые уровни, а не потолок. Потолки — правила оригинала.
    if (branchId == "archer") return kMaxArcherLevel;
    if (branchId == "blade") return kMaxBladeLevel;
    if (branchId == "shield") return kMaxShieldLevel;
    if (branchId == "horse") return kMaxHorseLevel;
    if (branchId == "cleric_spells" || branchId == "wizard_spells")
        return kMaxSpellResearchLevel;
    if (branchId == "development") return kMaxDevelopmentLevel;
    return 0;
}

}  // namespace br
