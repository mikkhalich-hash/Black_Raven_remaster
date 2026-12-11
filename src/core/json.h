// core/json — минимальный разбор JSON без внешних библиотек.
//
// Нужен, чтобы читать данные игры (units_sprites.json, будущие units.json,
// buildings.json, tech.json) в ядре без SDL и без сторонних зависимостей.
//
// Поддерживается весь обычный JSON: объекты, массивы, строки (с экранированием
// \" \\ \/ \b \f \n \r \t \uXXXX), числа, true/false/null. Комментарии не
// поддерживаются — их в наших данных нет.
//
// Ограничения: глубина вложенности до 64; числа хранятся как double.
//
// Зависимости: <string>, <utility>, <vector>.
// Потокобезопасность: разбор не использует глобального состояния.
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace br {
namespace json {

// Верхняя граница размера JSON-файла. Защита от DoS через завышенный
// файл: 64 МиБ хватает на самые большие атласы (units_sprites — единицы МиБ).
inline constexpr std::size_t kMaxJsonBytes = 64u * 1024u * 1024u;

// Узел JSON-дерева.
//
// Поля используются по типу:
//   Null   — ничего не заполнено;
//   Bool   — b;
//   Number — num;
//   String — str;
//   Array  — arr;
//   Object — obj (порядок ключей сохраняется, как в файле).
struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    explicit Value(Type t) : type(t) {}

    Type type = Type::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;

    bool isNull() const { return type == Type::Null; }
    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }

    // Ищет ключ в объекте.
    //
    // Вход: key — имя поля.
    // Выход: указатель на значение или nullptr, если узел не объект
    //   или ключа нет.
    const Value* find(const std::string& key) const;

    // Строковое значение с подстановкой по умолчанию.
    std::string asString(const std::string& fallback = std::string()) const;

    // Числовое значение; для не-числа возвращается fallback.
    double asNumber(double fallback = 0.0) const;

    // Целое значение (число округляется к нулю).
    int asInt(int fallback = 0) const;

    // Логическое значение.
    bool asBool(bool fallback = false) const;

    // Элементы массива; для не-массива возвращается пустой список.
    const std::vector<Value>& items() const;
};

// Разбирает текст JSON.
//
// Вход:  text — содержимое файла; out — куда положить результат;
//        err — текст ошибки при неудаче.
// Выход: true при успехе; false при ошибке (err содержит позицию).
bool parse(const std::string& text, Value& out, std::string& err);

// Собирает JSON обратно в текст.
//
// Логика: рекурсивный обход значения. Строки экранируются, целые числа
// пишутся без дробной части, вложенность — отступом в два пробела.
//
// Вход:
//   v      — значение;
//   indent — начальный уровень отступа (0 при записи файла целиком).
// Выход: текст JSON.
// Ошибки: не сообщаются; для Null возвращается "null".
std::string dump(const Value& v, int indent = 0);

// Читает файл и разбирает его как JSON.
//
// Вход:  path — путь к файлу (UTF-8, в том числе кириллица на Windows).
// Выход: true при успехе; false при ошибке (err — файл не открыт или
//        синтаксис).
bool parseFile(const std::string& path, Value& out, std::string& err);

// Проверяет, что значение — целое число в диапазоне [lo, hi].
//
// Зачем: числа из JSON почти всегда сужаются до std::uint8_t / std::uint16_t
// (координаты, типы, цвета). Если проверять диапазон уже после сужения,
// ошибка в данных превращается в другие корректные данные: "x": 260 станет
// 4 и пройдёт проверку поля, "crc": -1 станет 65535. Функция проверяет
// число до любого приведения.
//
// Вход:
//   v  — значение (элемент массива или поле объекта);
//   lo, hi — допустимый диапазон включительно; out — результат.
// Выход: true, если это число и оно попадает в диапазон (out записан);
//        false — иначе (out не меняется).
bool intInRange(const Value& v, int lo, int hi, int& out);

// То же для поля объекта: читает obj[key] и проверяет диапазон.
bool intInRange(const Value& obj, const char* key, int lo, int hi, int& out);

// То же для неотрицательных значений — короче писать, чем указывать
// INT_MAX каждый раз.
bool intInRange(const Value& obj, const char* key, int lo, int& out);

}  // namespace json
}  // namespace br
