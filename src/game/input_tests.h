// game/input_tests — проверка попадания мышью и приказа рабочему.
//
// Закрывает регрессию «не смог двигать крестьянами»: проверяет, что
// юнит находится под курсором по экранным координатам (а не только по
// логическим) и что приказ движения действительно сдвигает рабочего.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

int runInputTests(Content& content, std::uint32_t simSeed);

}  // namespace br
