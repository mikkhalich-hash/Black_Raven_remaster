// core/sprites — листы спрайтов юнитов и выборка пикселей.
//
// Формат восстановлен по конвертеру WHERO.CPP:
//   * спрайт набирается из байтовых колонок (8 пикселей в ширину каждая);
//   * на каждую строку колонки хранятся два байта: маска и (маска ^ данные),
//     поэтому пиксели = байт1 ^ байт2, затем ^ 0xFF;
//   * порядок: все строки колонки 0, затем колонки 1 и так далее.
//
// Размеры и смещения берутся из каталога (core/units.h), а не из констант:
// типы различаются — 16×16, 24×24, 16×24.
//
// Зависимости: <cstdint>, <string>, <vector>, core/units.h.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/units.h"

namespace br {

struct AssetManifest;

// Листы спрайтов юнитов.
struct UnitSheets {
    std::vector<std::uint8_t> hum;      // люди, 16128 байт
    std::vector<std::uint8_t> orc;      // кунги, 16128 байт
    std::vector<std::uint8_t> creat1;   // создания, 9760 байт
    std::vector<std::uint8_t> creat2;   // создания второго листа, 2880 байт
    std::vector<std::uint8_t> grizold;  // гризольда, 1024 байта
};

// Читает листы спрайтов юнитов из каталога.
//
// Вход: dir — каталог с файлами (например "assets/data").
// Выход: пустая строка при успехе; иначе текст ошибки с именем файла.
// Побочные эффекты: заполняет out.
std::string loadUnitSheets(const std::string& dir, UnitSheets& out);

// Тот же загрузчик, но каждый .dat разрешается отдельно по манифесту —
// мод может подменить только один лист (wshum.dat и т.п.).
std::string loadUnitSheets(const AssetManifest& manifest, UnitSheets& out);

// Возвращает лист по имени из каталога.
//
// Вход: sheets — загруженные листы; name — "hum", "orc", "creat1", "creat2".
// Выход: указатель на лист или nullptr для неизвестного имени.
const std::vector<std::uint8_t>* sheetByName(const UnitSheets& sheets,
                                             const std::string& name);

// Значение пикселя спрайта юнита.
//
// Логика:
//   1. Берётся лист по описанию и смещение блока + frame * frameBytes.
//   2. Номер байтовой колонки = x / 8, номер строки = y.
//   3. Смещение = base + колонка * (rows * 2) + y * 2.
//   4. Пиксель = (байт1 ^ байт2) ^ 0xFF, бит считается от старшего.
//
// Вход:
//   sheets — листы; u — описание типа; frame — номер кадра;
//   x, y — координаты внутри спрайта.
// Выход:
//   true — пиксель маски; тело юнита рисуется там, где false
//   (в исходных TIF белым нарисовано тело, что соответствует нулям).
// Ошибки: не сообщаются; неверные индексы дают false.
bool unitPixel(const UnitSheets& sheets, const UnitSprite& u, int frame, int x, int y);

}  // namespace br
