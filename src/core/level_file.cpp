// core/level_file — метаданные уровня: реализация.
//
// Зависимости: core/level_file.h.
#include "core/level_file.h"

namespace br {

namespace {

struct EndPrefix {
    const char* prefix;
    EndCondition cond;
};

// Условия с параметром через «_»: wave_activation_16, timed_assault_8,
// boss_patch_200. Точные условия (cave_exit, build_7_houses) — отдельно.
constexpr EndPrefix kEndPrefixes[] = {
    {"wave_activation", EndCondition::WaveActivation},
    {"timed_assault", EndCondition::TimedAssault},
    {"boss_patch", EndCondition::BossPatch},
};

// Точное совпадение или префикс + «_» (защита от "my_wave_activation").
bool matchesPrefix(const std::string& text, const char* prefix) {
    const std::string p(prefix);
    if (text == p) return true;   // без параметра
    return text.size() > p.size() &&
           text.compare(0, p.size(), p) == 0 &&
           text[p.size()] == '_';
}

}  // namespace

EndCondition parseEndCondition(const std::string& text) {
    // Точные условия.
    if (text == "cave_exit") return EndCondition::CaveExit;
    if (text == "build_7_houses") return EndCondition::BuildSevenHouses;
    for (const auto& e : kEndPrefixes)
        if (matchesPrefix(text, e.prefix)) return e.cond;
    return EndCondition::Standard;
}

const char* endConditionName(EndCondition value) {
    switch (value) {
        case EndCondition::CaveExit: return "cave_exit";
        case EndCondition::BuildSevenHouses: return "build_7_houses";
        case EndCondition::WaveActivation: return "wave_activation";
        case EndCondition::TimedAssault: return "timed_assault";
        case EndCondition::BossPatch: return "boss_patch";
        default: return "standard";
    }
}

}  // namespace br
