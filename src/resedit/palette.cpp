#include "resedit/palette.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "core/file_io.h"
#include "core/json.h"

namespace re {
namespace {

br::json::Value stringValue(std::string text) {
    br::json::Value value(br::json::Value::Type::String);
    value.str = std::move(text);
    return value;
}

std::string trim(const std::string& text) {
    std::size_t a = 0;
    std::size_t b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
    return text.substr(a, b - a);
}

std::string lower(std::string text) {
    for (char& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string readTextFile(const std::string& path, std::string& error) {
    std::FILE* f = br::openFileUtf8(path, "rb");
    if (!f) {
        error = "не открыть файл: " + path;
        return {};
    }
    std::string text;
    char chunk[4096];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        text.append(chunk, n);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    if (failed) {
        error = "не прочитать файл: " + path;
        return {};
    }
    return text;
}

bool parseRgbTriplet(const std::string& text, Color& out) {
    int r = -1;
    int g = -1;
    int b = -1;
    char tail = 0;
    const int count = std::sscanf(text.c_str(), "%d %d %d %c", &r, &g, &b,
                                  &tail);
    if (count < 3 || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 ||
        b > 255)
        return false;
    out = Color{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                static_cast<std::uint8_t>(b), 255};
    return true;
}

bool loadJsonPalette(const std::string& path, Palette& out, std::string& error) {
    br::json::Value root;
    std::string parseError;
    if (!br::json::parseFile(path, root, parseError)) {
        error = parseError.empty() ? ("не прочитать JSON: " + path) : parseError;
        return false;
    }
    if (!root.isObject()) {
        error = "палитра: ожидался объект верхнего уровня";
        return false;
    }
    const br::json::Value* format = root.find("format");
    if (!format || format->type != br::json::Value::Type::String ||
        format->str != "braresedit.palette/1") {
        error = "палитра: неизвестный или отсутствующий format "
                "(нужен braresedit.palette/1)";
        return false;
    }
    const br::json::Value* name = root.find("name");
    if (name && name->type != br::json::Value::Type::String) {
        error = "палитра: поле name должно быть строкой";
        return false;
    }
    const br::json::Value* colors = root.find("colors");
    if (!colors || !colors->isArray()) {
        error = "палитра: нет массива colors";
        return false;
    }
    if (colors->arr.size() > kMaxPaletteColors) {
        error = "палитра: больше 256 цветов";
        return false;
    }
    Palette loaded;
    loaded.name = name ? name->str : std::string();
    for (std::size_t i = 0; i < colors->arr.size(); ++i) {
        const br::json::Value& item = colors->arr[i];
        Color color;
        if (item.type != br::json::Value::Type::String ||
            !parseHexColor(item.str, color)) {
            error = "палитра: цвет #" + std::to_string(i + 1) +
                    " должен быть #RRGGBB или #RRGGBBAA";
            return false;
        }
        loaded.colors.push_back(color);
    }
    if (loaded.name.empty()) loaded.name = "Без названия";
    out = std::move(loaded);
    return true;
}

bool loadGplPalette(const std::string& path, Palette& out, std::string& error) {
    const std::string text = readTextFile(path, error);
    if (!error.empty()) return false;
    if (text.empty()) {
        error = "GPL: пустой файл";
        return false;
    }
    Palette loaded;
    bool sawHeader = false;
    std::size_t lineNo = 0;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string line = text.substr(
            pos, end == std::string::npos ? std::string::npos : end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++lineNo;
        pos = (end == std::string::npos) ? text.size() + 1 : end + 1;
        const std::string value = trim(line);
        if (value.empty()) continue;
        if (!sawHeader) {
            if (value == "GIMP Palette") {
                sawHeader = true;
                continue;
            }
            error = "GPL: первая строка должна быть GIMP Palette (строка " +
                    std::to_string(lineNo) + ")";
            return false;
        }
        if (value.front() == '#') continue;
        const std::string low = lower(value);
        if (low.rfind("name:", 0) == 0) {
            loaded.name = trim(value.substr(5));
            continue;
        }
        const std::string first = value.substr(0, value.find_first_of(" \t"));
        bool digits = !first.empty();
        for (char c : first)
            if (!std::isdigit(static_cast<unsigned char>(c))) digits = false;
        if (!digits) continue;
        Color color;
        if (!parseRgbTriplet(value, color)) {
            error = "GPL: неверный цвет в строке " + std::to_string(lineNo);
            return false;
        }
        if (loaded.colors.size() >= kMaxPaletteColors) {
            error = "GPL: больше 256 цветов";
            return false;
        }
        loaded.colors.push_back(color);
    }
    if (!sawHeader) {
        error = "GPL: нет заголовка GIMP Palette";
        return false;
    }
    if (loaded.name.empty()) {
        const std::size_t slash = path.find_last_of("/\\");
        loaded.name = path.substr(slash == std::string::npos ? 0 : slash + 1);
        const std::size_t dot = loaded.name.rfind('.');
        if (dot != std::string::npos) loaded.name.erase(dot);
    }
    out = std::move(loaded);
    return true;
}

}  // namespace

bool operator==(const Color& a, const Color& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

std::string colorToHex(Color color) {
    char buf[10];
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", color.r, color.g,
                  color.b, color.a);
    return buf;
}

bool parseHexColor(const std::string& text, Color& out) {
    std::string s = text;
    if (!s.empty() && s.front() == '#') s.erase(s.begin());
    if (s.size() != 6 && s.size() != 8) return false;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    const auto byte = [&](std::size_t i) {
        return static_cast<unsigned>(
            std::stoul(s.substr(i, 2), nullptr, 16));
    };
    out.r = static_cast<std::uint8_t>(byte(0));
    out.g = static_cast<std::uint8_t>(byte(2));
    out.b = static_cast<std::uint8_t>(byte(4));
    out.a = s.size() == 8 ? static_cast<std::uint8_t>(byte(6)) : 255;
    return true;
}

bool loadPaletteFile(const std::string& path, Palette& out,
                     std::string& error) {
    error.clear();
    if (!br::fileExistsUtf8(path)) {
        error = "файл палитры не найден: " + path;
        return false;
    }
    const std::size_t dot = path.rfind('.');
    const std::string ext =
        dot == std::string::npos ? std::string() : lower(path.substr(dot));
    if (ext == ".gpl") return loadGplPalette(path, out, error);
    if (ext == ".json") return loadJsonPalette(path, out, error);
    error = "поддерживаются только .json и .gpl: " + path;
    return false;
}

bool savePaletteFile(const std::string& path, const Palette& palette,
                     std::string& error, bool* alphaDropped) {
    error.clear();
    if (alphaDropped) *alphaDropped = false;
    if (palette.colors.size() > kMaxPaletteColors) {
        error = "палитра: больше 256 цветов";
        return false;
    }
    const std::size_t dot = path.rfind('.');
    const std::string ext =
        dot == std::string::npos ? std::string() : lower(path.substr(dot));
    if (ext == ".json") {
        br::json::Value root(br::json::Value::Type::Object);
        root.obj.emplace_back("format", stringValue("braresedit.palette/1"));
        root.obj.emplace_back("name", stringValue(palette.name));
        br::json::Value colors(br::json::Value::Type::Array);
        for (const Color& c : palette.colors)
            colors.arr.push_back(stringValue(colorToHex(c)));
        root.obj.emplace_back("colors", std::move(colors));
        return br::writeFileAtomicallyUtf8(path, br::json::dump(root) + "\n",
                                            &error);
    }
    if (ext == ".gpl") {
        std::string text = "GIMP Palette\nName: " +
                           (palette.name.empty() ? "Braresedit" : palette.name) +
                           "\nColumns: 8\n#\n";
        for (const Color& c : palette.colors) {
            if (c.a != 255) {
                if (alphaDropped) *alphaDropped = true;
                error.clear();
            }
            char line[80];
            std::snprintf(line, sizeof line, "%3u %3u %3u\t%s\n", c.r, c.g,
                          c.b, colorToHex(c).c_str());
            text += line;
        }
        return br::writeFileAtomicallyUtf8(path, text, &error);
    }
    error = "сохранять палитру можно только в .json или .gpl";
    return false;
}

int nearestPaletteColor(Color color, const Palette& palette) {
    int best = -1;
    long long bestDistance = 0;
    for (std::size_t i = 0; i < palette.colors.size(); ++i) {
        const Color& p = palette.colors[i];
        if (p.a == 0) continue;
        const long long dr = int(color.r) - int(p.r);
        const long long dg = int(color.g) - int(p.g);
        const long long db = int(color.b) - int(p.b);
        const long long distance = dr * dr + dg * dg + db * db;
        if (best < 0 || distance < bestDistance) {
            best = int(i);
            bestDistance = distance;
        }
    }
    return best;
}

Palette defaultPalette() {
    Palette palette;
    palette.name = "Стандартная";
    palette.colors = {
        {0, 0, 0, 255},       {255, 255, 255, 255},
        {85, 170, 0, 255},    {46, 107, 0, 255},
        {255, 255, 0, 255},   {255, 170, 0, 255},
        {255, 0, 0, 255},     {60, 120, 255, 255},
        {170, 85, 40, 255},   {120, 120, 120, 255},
    };
    return palette;
}

bool addUniquePaletteColor(Palette& palette, Color color) {
    if (palette.colors.size() >= kMaxPaletteColors) return false;
    for (const Color& c : palette.colors)
        if (c == color) return false;
    palette.colors.push_back(color);
    return true;
}

}  // namespace re
