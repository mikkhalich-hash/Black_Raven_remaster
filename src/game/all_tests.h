// game/all_tests — единая точка запуска всех наборов тестов.
//
// Зачем: сейчас тестовый режим зовёт runSpellTests напрямую; при добавлении
// новых наборов пришлось бы править точку входа на каждый. Здесь одна
// функция — один код возврата.
//
// Зависимости: core/content.h, <cstdint>.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

// Возвращает 0, если все наборы прошли; иначе — число упавших проверок.
int runAllTests(Content& content, std::uint32_t simSeed);

}  // namespace br
