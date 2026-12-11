// core/tileset — тайлы ландшафта из data/w?spr.dat.
//
// Формат файла (подтверждён WLAND.CPP и SQROUT в wlib1a.asm):
//   384 тайла по 32 байта; тайл 16×16 пикселей, 1 бит на пиксель.
//   Раскладка колоночная: байты 0..15 — левые 8 пикселей, строки 0..15;
//   байты 16..31 — правые 8 пикселей. Данные в файле инвертированы (^255).
//
// Зависимости: <cstdint>, <string>, <vector>.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Набор тайлов ландшафта.
struct Tileset {
    static constexpr int kTileBytes = 32;   // байт на тайл
    static constexpr int kTileSide = 16;    // пикселей в стороне тайла

    std::vector<std::uint8_t> bytes;   // сырые байты файла, по 32 на тайл
    int count = 0;                     // число тайлов = bytes.size()/32

    // Значение пикселя тайла.
    //
    // Логика раскладки:
    //   левые 8 пикселей строки y  — байт y,      бит (0x80 >> x)
    //   правые 8 пикселей строки y — байт 16 + y, бит (0x80 >> (x - 8))
    //   бит 1 означает «чернила», 0 — «бумага».
    //
    // Вход:
    //   tile — номер тайла; x, y — координаты внутри тайла 0..15.
    // Выход:
    //   true — чернила, false — бумага или недопустимые координаты.
    // Ошибки: не сообщаются, выход за границы даёт false.
    bool pixel(int tile, int x, int y) const {
        if (tile < 0 || tile >= count) return false;
        if (x < 0 || x >= kTileSide || y < 0 || y >= kTileSide) return false;
        const int col = (x < 8) ? 0 : 1;
        const int bit = (x < 8) ? x : x - 8;
        const std::uint8_t* t = &bytes[std::size_t(tile) * kTileBytes];
        const std::uint8_t b = t[col * kTileSide + y];
        // Данные в .dat инвертированы (WLAND.CPP читает их через ^ 0xFF).
        return ((std::uint8_t(b ^ 0xFF)) & (0x80 >> bit)) != 0;
    }
};

// Читает файл тайлов.
//
// Логика:
//   1. Файл читается целиком.
//   2. Размер должен быть кратен 32; число тайлов = размер / 32.
//   3. Байты сохраняются как есть: инверсия учитывается при выборке
//      пикселя, чтобы не портить исходные данные.
//
// Вход: path — путь к .dat (например assets/data/w2spr.dat).
// Выход: пустая строка при успехе, иначе текст ошибки.
// Ошибки: файл не открыт; размер не кратен 32; файл пуст.
// Побочные эффекты: заполняет out.
[[nodiscard]] tl::expected<Tileset, LoadError> loadTileset(
    const std::string& path);
std::string loadTileset(const std::string& path, Tileset& out);

}  // namespace br
