// game/all_tests — реализация. Описание — в game/all_tests.h.
#include "game/all_tests.h"

#include <cstdio>

#include "game/mission2_regression_tests.h"
#include "game/spell_tests.h"

namespace br {

int runAllTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;

    std::printf("=== spell_tests ===\n");
    fails += runSpellTests(content, simSeed);

    std::printf("=== squad_corridor_attack_tests ===\n");
    fails += runSquadCorridorAttackTests(content, simSeed);

    // Новые наборы добавляются сюда по мере появления:
    // std::printf("=== camera_tests ===\n");
    // fails += runCameraTests();

    std::printf("\n=== ИТОГО: %s (fails=%d) ===\n",
                fails == 0 ? "ВСЁ ОК" : "ЕСТЬ ОШИБКИ", fails);
    return fails;
}

}  // namespace br
