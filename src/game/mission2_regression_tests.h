// game/mission2_regression_tests — регрессии по прохождению миссии 2
// и смежным подсистемам (экономика, бой, охрана, маги).
#pragma once

#include <cstdint>
#include <string>

#include "core/content.h"

namespace br {

// Все четыре теста используют детерминированные синтетические карты;
// content нужен только как источник правил/ресурсов.
int runDropBlockedLoopTest(Content& content, std::uint32_t simSeed);
int runBuildingOverlapTilesTest(Content& content, std::uint32_t simSeed);
int runAiGuardMineWatchTest(Content& content, std::uint32_t simSeed);
int runCombatChokepointQueueTest(Content& content, std::uint32_t simSeed);
int runAttackBuildingAlignTests(Content& content, std::uint32_t simSeed);
int runMeleeAdjacentEdgeTest(Content& content, std::uint32_t simSeed);
int runDropUnreachableFallbackTest(Content& content, std::uint32_t simSeed);
int runForestOriginStableTest(Content& content, std::uint32_t simSeed);
int runUiBuildingRepairFixesTests(const Content& content,
                                  const std::string& manifestPath);
int runMineClickJitterTests(Content& content, std::uint32_t simSeed);
int runGuardReactionTests(Content& content, std::uint32_t simSeed);
int runMageBehaviorTests(Content& content, std::uint32_t simSeed);
int runSquadCorridorAttackTests(Content& content, std::uint32_t simSeed);

}  // namespace br
