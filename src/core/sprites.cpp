// core/sprites — загрузка листов и выборка пикселей спрайтов юнитов.
//
// Подробное описание формата — в core/sprites.h.
//
// Зависимости: <cstdio>, core/units.h.
// Потокобезопасность: только чтение.
#include "core/sprites.h"
#include "core/assets.h"
#include "core/file_io.h"

#include <cstdio>

namespace br {

const std::vector<std::uint8_t>* sheetByName(const UnitSheets& sheets,
                                             const std::string& name) {
    if (name == "hum") return &sheets.hum;
    if (name == "orc") return &sheets.orc;
    if (name == "creat1") return &sheets.creat1;
    if (name == "creat2") return &sheets.creat2;
    if (name == "grizold") return &sheets.grizold;
    return nullptr;
}

bool unitPixel(const UnitSheets& sheets, const UnitSprite& u, int frame, int x,
               int y) {
    const std::vector<std::uint8_t>* sheet = sheetByName(sheets, u.sheet);
    if (!sheet || sheet->empty()) return false;
    if (x < 0 || x >= u.width || y < 0 || y >= u.height) return false;
    if (frame < 0) frame = 0;
    if (u.frames > 0 && frame >= u.frames) frame %= u.frames;

    const std::size_t base =
        std::size_t(u.offset) + std::size_t(frame) * std::size_t(u.frameBytes);

    // Колонка идёт первой: все её строки, по два байта на строку.
    const int col = x / 8;
    const int bit = x % 8;
    const std::size_t off = base + std::size_t(col) * std::size_t(u.rows * 2) +
                            std::size_t(y) * 2;
    if (off + 1 >= sheet->size()) return false;

    // Пиксели = (маска ^ данные) ^ 0xFF — как в конвертере автора.
    const std::uint8_t v =
        std::uint8_t(((*sheet)[off] ^ (*sheet)[off + 1]) ^ 0xFF);
    return (v & (0x80 >> bit)) != 0;
}

}  // namespace br
