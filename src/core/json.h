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

#include <string>
#include <utility>
#include <vector>

namespace br {
namespace json {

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

}  // namespace json
}  // namespace br
