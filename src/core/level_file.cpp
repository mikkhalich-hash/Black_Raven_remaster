// core/level_file — метаданные уровня: реализация.
//
// Зависимости: core/level_file.h.
#include "core/level_file.h"

namespace br {

EndCondition parseEndCondition(const std::string& text) {
    if (text == "cave_exit") return EndCondition::CaveExit;
    if (text == "build_7_houses") return EndCondition::BuildSevenHouses;
    if (text.find("wave_activation") != std::string::npos)
        return EndCondition::WaveActivation;
    if (text.find("timed_assault") != std::string::npos)
        return EndCondition::TimedAssault;
    if (text.find("boss_patch") != std::string::npos)
        return EndCondition::BossPatch;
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
