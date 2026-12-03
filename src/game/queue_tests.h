// game/queue_tests — проверка очереди найма (PC-механика 4.3).
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

// Проверяет: +1/+5 заказов, предел 9, списание по одному, отмену.
// Выход: 0 — успех, 1 — ошибка.
int runQueueTests(Content& content, std::uint32_t simSeed);

}  // namespace br
