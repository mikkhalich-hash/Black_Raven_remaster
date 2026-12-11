// core/error.h — общий тип ошибки загрузки.
//
// Конвенция — в docs/ERRORS.md. Кратко:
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

namespace br {

struct LoadError {
    enum class Code {
        NotFound,    // файла нет — ожидаемо для опциональных ассетов
        IoError,     // файл есть, но не читается (права, диск, каталог)
        ParseError,  // синтаксис JSON/DAT
        InvalidData, // синтаксис ок, значения вне диапазона/типа
        Unsupported, // схема/версия не поддерживается
    };
    Code code = Code::InvalidData;
    std::string path;
    std::string field;    // пусто — ошибка не про конкретное поле
    std::string message;
};

}  // namespace br
