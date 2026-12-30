// core/error.h — общий тип ошибки загрузки.
//
// Конвенция — в docs/architecture/ERRORS.md. Кратко:
//   * загрузчик НЕ печатает; возвращает tl::expected<T, LoadError>;
//   * поле field — пусто, если ошибка не про конкретный ключ;
//   * поле path — путь к файлу, к которому относится ошибка;
//   * message — человекочитаемое, без префикса path (его добавит
//     вызывающий при печати).
//
// Зависимости: <string>.
// Потокобезопасность: не применимо (только тип).
#pragma once

#include <string>
#include <utility>

namespace br {

struct LoadError {
    enum class Code {
        NotFound,    // файла нет — ожидаемо для опциональных ассетов
        IoError,     // файл есть, но не читается (права, диск, каталог)
        ParseError,  // синтаксис JSON/DAT
        InvalidData, // синтаксис ок, значения вне диапазона/типа
        Unsupported, // схема/версия не поддерживается
    };    Code code = Code::InvalidData;
    std::string path;
    std::string field;    // пусто — ошибка не про конкретное поле
    std::string message;
    // Подсистема, в которой произошла ошибка (например, "местность",
    // "правила", "миссия"). Пусто, если загрузчик возвращает ошибку
    // в контексте одного файла (loadManifest, loadBuildingMenus и т.п.):
    // там достаточно path. Заполняется агрегаторами (loadContent), где
    // path одного файла недостаточно, чтобы понять, что сломалось.
    //
    // Поле добавлено последним в struct, чтобы существующие вызовы
    // LoadError{code, path, field, message} продолжали компилироваться
    // без изменений.
    std::string category;

    // Конструктор вместо агрегатной инициализации: существующие вызовы
    // LoadError{code, path, field, message} не должны давать
    // -Wmissing-field-initializers при включённом -Werror в core/.
    LoadError() = default;
    LoadError(Code c, std::string p, std::string f, std::string m,
              std::string cat = std::string())
        : code(c),
          path(std::move(p)),
          field(std::move(f)),
          message(std::move(m)),
          category(std::move(cat)) {}
};

// Стабильное ASCII-имя кода — для логов, тестов и UI (текст не контракт).
inline const char* errorCodeName(LoadError::Code code) {
    switch (code) {
        case LoadError::Code::NotFound: return "not_found";
        case LoadError::Code::IoError: return "io_error";
        case LoadError::Code::ParseError: return "parse_error";
        case LoadError::Code::InvalidData: return "invalid_data";
        case LoadError::Code::Unsupported: return "unsupported";
    }
    return "unknown";
}

// Единое форматирование ошибки для логов и UI:
// "<category>: <path>: <message> (<field>)".
inline std::string formatError(const LoadError& e) {
    std::string text;
    if (!e.category.empty()) text += e.category + ": ";
    if (!e.path.empty()) text += e.path + ": ";
    text += e.message;
    if (!e.field.empty()) text += " (" + e.field + ")";
    return text;
}

}  // namespace br
