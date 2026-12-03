// game/ai_tests — проверка тактического ИИ кампании.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

// Запускает ИИ на текущем уровне и проверяет, что враг действует.
// Выход: 0 — успех, 1 — ошибка.
int runAITests(Content& content, std::uint32_t simSeed);

// ИИ стоит без движения, пока не обнаружит игрока.
int runAIHoldTests(Content& content, std::uint32_t simSeed);

// ИИ наносит урон зданию игрока.
int runAIBuildingTests(Content& content, std::uint32_t simSeed);

// После гибели военных ИИ выбирает рабочих, затем здания.
int runAITargetTests(Content& content, std::uint32_t simSeed);

}  // namespace br
