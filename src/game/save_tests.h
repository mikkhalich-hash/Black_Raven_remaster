// game/save_tests — проверка сохранения/загрузки JSON и CRC32.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

int runSaveTests(Content& content, std::uint32_t simSeed);

}  // namespace br
