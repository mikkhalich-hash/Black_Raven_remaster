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

// Техпрофиль ИИ: лимиты (tower, maxC/maxW, стартовые исследования) всегда
// берутся из k*-блока (sides[1]), даже в кампании за кунгов.
int runAILimitProfileTests(Content& content, std::uint32_t simSeed);

// Маги ИИ сохраняют начатый отход: updateAiMageReactions не сбрасывает
// приказ движения к дому/точке сбора.
int runAIMageRetreatTests(Content& content, std::uint32_t simSeed);

// Стартовые рабочие ИИ: грузовые типы 1/2/10/11 сбрасываются на 0/9,
// роль задаётся профессией (NEWenm).
int runAIStartWorkerTests(Content& content, std::uint32_t simSeed);

// Заклинания магов ИИ по таблице ролей 10..17 (WWIZARD.A80).
int runAIMageSpellTests(Content& content, std::uint32_t simSeed);

// Повтор приказа атакующему: недостижимая цель не спамит A* (u.timer).
int runAITargetRetryTests(Content& content, std::uint32_t simSeed);

// Мелкие правки к оригиналу: REpeon (волна +160), ZAMENA при levTYP=0,
// OUTme не трогает призванных (type >= 18).
int runAISmallFixesTests(Content& content, std::uint32_t simSeed);

// Балансировка агрессивности: приоритет зданий в selTAR и ограничение
// выдёргивания охранников при levTYP == 2.
int runAIAggressionTests(Content& content, std::uint32_t simSeed);

// Волны ИИ не запускаются без живого достроенного здания с непустым produces.
int runAIWavesRequireProducerTests(Content& content, std::uint32_t simSeed);

}  // namespace br
