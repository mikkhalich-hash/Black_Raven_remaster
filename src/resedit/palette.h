// resedit/palette — пользовательские палитры для пиксельного редактора.
//
// Палитра хранится отдельно от ресурсов игры. Поддерживаются собственный
// JSON-формат и GIMP Palette (.gpl). В GPL нет альфа-канала, поэтому при
// чтении и записи GPL используется A=255.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace re {

struct Color {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

struct Palette {
    std::string name;
    std::vector<Color> colors;
};

inline constexpr std::size_t kMaxPaletteColors = 256;

bool operator==(const Color& a, const Color& b);

// Латинские hex-символы: #RRGGBB или #RRGGBBAA.
std::string colorToHex(Color color);
bool parseHexColor(const std::string& text, Color& out);

// Последний успешно загруженный файл/формат выбирается по расширению;
// .json разбирается как native JSON, .gpl — как GIMP Palette.
bool loadPaletteFile(const std::string& path, Palette& out, std::string& error);
bool savePaletteFile(const std::string& path, const Palette& palette,
                     std::string& error, bool* alphaDropped = nullptr);

// Возвращает индекс ближайшего цвета с A>0 либо -1 для пустой палитры.
// Расстояние считается по квадрату разности R/G/B в sRGB.
int nearestPaletteColor(Color color, const Palette& palette);

Palette defaultPalette();
bool addUniquePaletteColor(Palette& palette, Color color);

}  // namespace re
