// game/spell_tests — проверка книги заклинаний и эффектов магии.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

// Выход: 0 — успех, 1 — ошибка.
int runSpellTests(Content& content, std::uint32_t simSeed);

}  // namespace br
