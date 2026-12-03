// core/color — разбор цвета вида "#RRGGBB".
//
// Вынесено из terrain.h: каталог юнитов использует цвета сторон, но не
// должен зависеть от модуля ландшафта.
#pragma once

#include <cstdint>
#include <string>

namespace br {

// Вход: text — "#RRGGBB"; fallback — значение при ошибке.
// Выход: 0xRRGGBB или fallback.
inline std::uint32_t parseColor(const std::string& text,
                                std::uint32_t fallback) {
    if (text.size() != 7 || text[0] != '#') return fallback;
    std::uint32_t value = 0;
    for (int i = 1; i < 7; ++i) {
        const char c = text[std::size_t(i)];
        int digit = 0;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return fallback;
        value = (value << 4) | std::uint32_t(digit);
    }
    return value;
}

}  // namespace br
