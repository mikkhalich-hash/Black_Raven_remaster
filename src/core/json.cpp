// core/json — реализация минимального разбора JSON.
//
// Разбор рекурсивный, без выделения отдельного токенизатора: так код короче
// и ошибки сразу указывают позицию в исходном тексте.
//
// Зависимости: <cstdio>, <cstdlib>, <cstring>.
// Потокобезопасность: без глобального состояния.
#include "core/json.h"
#include "core/file_io.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <system_error>

namespace br {
namespace json {

namespace {

constexpr int kMaxDepth = 64;
// Байтовый лимит файла не мешает миллионам коротких элементов занять
// гигабайты в DOM: ограничиваем и число узлов.
constexpr std::size_t kMaxJsonNodes = 500000;

// Дописывает кодовую точку в UTF-8.
void appendUtf8(std::string& out, unsigned code) {
    if (code < 0x80) {
        out.push_back(char(code));
    } else if (code < 0x800) {
        out.push_back(char(0xC0 | (code >> 6)));
        out.push_back(char(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out.push_back(char(0xE0 | (code >> 12)));
        out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(char(0x80 | (code & 0x3F)));
    } else {
        out.push_back(char(0xF0 | (code >> 18)));
        out.push_back(char(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(char(0x80 | (code & 0x3F)));
    }
}

// Разборщик: хранит текст и текущую позицию.
// string_view, а не std::string&: позволяет отбросить BOM без копии.
struct Parser {
    std::string_view text;
    std::size_t pos = 0;
    // Смещение view от начала исходного файла (3 при пропущенном BOM):
    // нужно, чтобы «на позиции N» в ошибке соответствовало позиции
    // в файле, который пользователь откроет в редакторе.
    std::size_t baseOffset = 0;
    std::string err;
    std::size_t nodes = 0;

    Parser(std::string_view t, std::size_t offset = 0)
        : text(t), baseOffset(offset) {}

    // Пропускает пробелы и переводы строк.
    void skipSpace() {
        while (pos < text.size()) {
            const char c = text[pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos;
            else break;
        }
    }

    // Ставит ошибку с позицией; повторно не перезаписывает.
    void fail(const std::string& what) {
        if (err.empty())
            err = what + " на позиции " + std::to_string(baseOffset + pos);
    }

    // Разбирает значение по текущей позиции.
    bool parseValue(Value& out, int depth) {
        if (depth > kMaxDepth) {
            fail("слишком глубокая вложенность");
            return false;
        }
        if (++nodes > kMaxJsonNodes) {
            fail("слишком много элементов JSON");
            return false;
        }
        skipSpace();
        if (pos >= text.size()) {
            fail("неожиданный конец файла");
            return false;
        }
        const char c = text[pos];
        switch (c) {
            case '{': return parseObject(out, depth);
            case '[': return parseArray(out, depth);
            case '"': {
                out.type = Value::Type::String;
                return parseString(out.str);
            }
            case 't':
            case 'f': return parseBool(out);
            case 'n': return parseNull(out);
            default: return parseNumber(out);
        }
    }

    bool parseObject(Value& out, int depth) {
        out.type = Value::Type::Object;
        ++pos;  // '{'
        skipSpace();
        if (pos < text.size() && text[pos] == '}') {
            ++pos;
            return true;
        }
        while (true) {
            skipSpace();
            if (pos >= text.size() || text[pos] != '"') {
                fail("ожидалось имя поля в кавычках");
                return false;
            }
            std::string key;
            if (!parseString(key)) return false;
            skipSpace();
            if (pos >= text.size() || text[pos] != ':') {
                fail("ожидалось ':' после имени поля");
                return false;
            }
            ++pos;
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            out.obj.emplace_back(std::move(key), std::move(v));
            skipSpace();
            if (pos < text.size() && text[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < text.size() && text[pos] == '}') {
                ++pos;
                return true;
            }
            fail("ожидалось ',' или '}'");
            return false;
        }
    }

    bool parseArray(Value& out, int depth) {
        out.type = Value::Type::Array;
        ++pos;  // '['
        skipSpace();
        if (pos < text.size() && text[pos] == ']') {
            ++pos;
            return true;
        }
        while (true) {
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            out.arr.push_back(std::move(v));
            skipSpace();
            if (pos < text.size() && text[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < text.size() && text[pos] == ']') {
                ++pos;
                return true;
            }
            fail("ожидалось ',' или ']'");
            return false;
        }
    }

    bool parseString(std::string& out) {
        ++pos;  // открывающая кавычка
        out.clear();
        while (pos < text.size()) {
            const char c = text[pos++];
            if (c == '"') return true;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos >= text.size()) break;
            const char e = text[pos++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    // \uXXXX — полноценный UTF-8, включая кириллицу и
                    // суррогатные пары. Внешние генераторы (Python без
                    // ensure_ascii=False) часто пишут \u0410 вместо «А».
                    if (pos + 4 > text.size()) {
                        fail("обрезанная последовательность \\u");
                        return false;
                    }
                    // Читаем 4 hex-цифры без std::string: на файлах
                    // с кириллицей (ensure_ascii=True у Python) это
                    // аллокация на каждый не-ASCII символ.
                    auto hexVal = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return -1;
                    };
                    auto readHex4 = [&](std::size_t at) -> long {
                        long v = 0;
                        for (int i = 0; i < 4; ++i) {
                            const int d = hexVal(text[at + std::size_t(i)]);
                            if (d < 0) return -1;
                            v = (v << 4) | d;
                        }
                        return v;
                    };
                    long code = readHex4(pos);
                    if (code < 0) {
                        fail("некорректная hex-цифра в \\u");
                        return false;
                    }
                    pos += 4;
                    if (code >= 0xDC00 && code <= 0xDFFF) {
                        fail("некорректная суррогатная пара \\u");
                        return false;
                    }
                    // Суррогатная пара: \uD83D\uDE00.
                    if (code >= 0xD800 && code <= 0xDBFF && pos + 6 <= text.size() &&
                        text[pos] == '\\' && text[pos + 1] == 'u') {
                        // readHex4 вернёт -1, если low-цифры битые:
                        // тогда high-суррогат уходит в '?', как и раньше.
                        const long low = readHex4(pos + 2);
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            code = 0x10000 + ((code - 0xD800) << 10) +
                                   (low - 0xDC00);
                            pos += 6;
                        }
                    }
                    if (code < 0 || code > 0x10FFFF ||
                        (code >= 0xD800 && code <= 0xDFFF)) {
                        out.push_back('?');
                        break;
                    }
                    appendUtf8(out, static_cast<unsigned>(code));
                    break;
                }
                default:
                    fail("неизвестное экранирование");
                    return false;
            }
        }
        fail("незакрытая строка");
        return false;
    }

    bool parseNumber(Value& out) {
        const std::size_t start = pos;
        // Ведущий '+' запрещён RFC 8259.
        if (pos < text.size() && text[pos] == '-') ++pos;
        const std::size_t intStart = pos;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
        if (pos == intStart) {
            fail("ожидалась цифра");
            return false;
        }
        if (pos < text.size() && text[pos] == '.') {
            ++pos;
            const std::size_t fracStart = pos;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
            if (pos == fracStart) {
                fail("ожидалась цифра после '.'");
                return false;
            }
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            ++pos;
            if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) ++pos;
            const std::size_t expStart = pos;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
            if (pos == expStart) {
                fail("ожидалась цифра в экспоненте");
                return false;
            }
        }
        // std::from_chars не зависит от LC_NUMERIC: strtod на русской
        // Windows (после setlocale) парсит "1.5" как 1, а хвост молча
        // теряется. from_chars всегда ожидает '.'.
        double value = 0.0;
        const char* first = text.data() + start;
        const char* last = text.data() + pos;
        const auto r = std::from_chars(first, last, value);
        if (r.ec != std::errc{} || r.ptr != last) {
            fail("число вне диапазона double");
            return false;
        }
        out.type = Value::Type::Number;
        out.num = value;
        return true;
    }

    bool parseBool(Value& out) {
        if (text.compare(pos, 4, "true") == 0) {
            pos += 4;
            out.type = Value::Type::Bool;
            out.b = true;
            return true;
        }
        if (text.compare(pos, 5, "false") == 0) {
            pos += 5;
            out.type = Value::Type::Bool;
            out.b = false;
            return true;
        }
        fail("ожидалось true или false");
        return false;
    }

    bool parseNull(Value& out) {
        if (text.compare(pos, 4, "null") == 0) {
            pos += 4;
            out.type = Value::Type::Null;
            return true;
        }
        fail("ожидалось null");
        return false;
    }
};

}  // namespace

const Value* Value::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : obj) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

std::string Value::asString(const std::string& fallback) const {
    return type == Type::String ? str : fallback;
}

double Value::asNumber(double fallback) const {
    return type == Type::Number ? num : fallback;
}

int Value::asInt(int fallback) const {
    if (type != Type::Number || !std::isfinite(num)) return fallback;
    if (num < double(std::numeric_limits<int>::min()) ||
        num > double(std::numeric_limits<int>::max()))
        return fallback;
    return int(num);
}

bool Value::asBool(bool fallback) const {
    return type == Type::Bool ? b : fallback;
}

const std::vector<Value>& Value::items() const {
    static const std::vector<Value> kEmpty;
    return type == Type::Array ? arr : kEmpty;
}

namespace {

// Экранирует строку для вывода в JSON.
std::string escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                // Остальные управляющие символы — в \u00XX, а не в пробел:
                // иначе данные теряются при сохранении.
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x",
                                  static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

// Отступ в два пробела на уровень вложенности.
std::string pad(int indent) { return std::string(std::size_t(indent) * 2, ' '); }

}  // namespace

// Собирает JSON в текст. Подробное описание — в json.h.
std::string dump(const Value& v, int indent) {
    switch (v.type) {
        case Value::Type::Null:
            return "null";
        case Value::Type::Bool:
            return v.b ? "true" : "false";
        case Value::Type::Number: {
            char buf[32];
            // Целые числа пишем без дробной части: так файл читаемее.
            if (v.num == std::floor(v.num) && std::abs(v.num) < 1e15)
                std::snprintf(buf, sizeof buf, "%.0f", v.num);
            else
                std::snprintf(buf, sizeof buf, "%.17g", v.num);   // round-trip
            return buf;
        }
        case Value::Type::String:
            return "\"" + escape(v.str) + "\"";
        case Value::Type::Array: {
            if (v.arr.empty()) return "[]";
            std::string out = "[\n";
            for (std::size_t i = 0; i < v.arr.size(); ++i) {
                out += pad(indent + 1) + dump(v.arr[i], indent + 1);
                if (i + 1 < v.arr.size()) out += ',';
                out += '\n';
            }
            out += pad(indent) + "]";
            return out;
        }
        case Value::Type::Object: {
            if (v.obj.empty()) return "{}";
            std::string out = "{\n";
            for (std::size_t i = 0; i < v.obj.size(); ++i) {
                out += pad(indent + 1) + "\"" + escape(v.obj[i].first) + "\": ";
                out += dump(v.obj[i].second, indent + 1);
                if (i + 1 < v.obj.size()) out += ',';
                out += '\n';
            }
            out += pad(indent) + "}";
            return out;
        }
    }
    return "null";
}

bool parse(const std::string& text, Value& out, std::string& err) {
    // UTF-8 BOM (EF BB BF) в начале файла — частая беда файлов,
    // сохранённых на Windows. Без пропуска парсер падает на первом символе.
    std::string_view view(text);
    std::size_t offset = 0;
    if (view.size() >= 3 &&
        static_cast<unsigned char>(view[0]) == 0xEF &&
        static_cast<unsigned char>(view[1]) == 0xBB &&
        static_cast<unsigned char>(view[2]) == 0xBF) {
        view.remove_prefix(3);
        offset = 3;
    }
    Parser p(view, offset);
    if (!p.parseValue(out, 0)) {
        err = p.err.empty() ? "ошибка разбора" : p.err;
        return false;
    }
    p.skipSpace();
    if (p.pos != view.size()) {
        err = "лишние данные после значения на позиции " +
              std::to_string(offset + p.pos);
        return false;
    }
    err.clear();
    return true;
}

bool intInRange(const Value& v, int lo, int hi, int& out) {
    if (v.type != Value::Type::Number) return false;
    if (!std::isfinite(v.num)) return false;
    // «Целое» в контракте: 1.5 не должно молча превращаться в 1.
    if (v.num != std::trunc(v.num)) return false;
    if (v.num < double(lo) || v.num > double(hi)) return false;
    out = int(v.num);
    return true;
}

bool intInRange(const Value& obj, const char* key, int lo, int hi, int& out) {
    const Value* v = obj.find(key);
    return v ? intInRange(*v, lo, hi, out) : false;
}

bool intInRange(const Value& obj, const char* key, int lo, int& out) {
    return intInRange(obj, key, lo, std::numeric_limits<int>::max(), out);
}

bool parseFile(const std::string& path, Value& out, std::string& err) {
    FILE* f = openFileUtf8(path, "rb");
    if (!f) {
        err = "не открыть файл: " + path;
        return false;
    }
    std::string text;
    char chunk[4096];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (text.size() + n > kMaxJsonBytes) {
            std::fclose(f);
            err = path + ": файл больше " +
                  std::to_string(kMaxJsonBytes) + " байт";
            return false;
        }
        text.append(chunk, n);
    }
    std::fclose(f);
    if (!parse(text, out, err)) {
        err = path + ": " + err;
        return false;
    }
    return true;
}

}  // namespace json
}  // namespace br
