// core/load_util — общие помощники для load*-функций.
//
// Зачем: три копии «fileExistsUtf8 →parseFile → strip prefix» в
// assets.cpp, building_menu.cpp, unit_menu.cpp — это уже дороже
// рефакторинга. Правило трёх сработало.
//
// Зависимости: core/error.h, core/expected.h, core/json.h.
// Потокобезопасность: только чтение файла, без глобального состояния.
#pragma once

#include <string>

#include "core/error.h"
#include "core/expected.h"
#include "core/json.h"

namespace br {

// Читает JSON-файл и оборачивает результат в expected.
//
// Логика:
//   1. fileExistsUtf8(path) — иначе NotFound.
//   2. json::parseFile(path) — иначе ParseError; префикс "<path>: ",
//      который добавляет parseFile, отрезается (LoadError.path уже
//      содержит путь, иначе старая обёртка печатает путь дважды).
//
// Вход: path — путь к JSON-файлу.
// Выход: expected с корневым узлом или LoadError:
//   NotFound   — файла нет;
//   ParseError — синтаксис сломан. IoError (файл есть, но не открылся)
//                пока не различается — parseFile возвращает одну строку
//                для обоих случаев; уточним, когда json перейдёт на
//                typed errors.
[[nodiscard]] tl::expected<json::Value, LoadError> loadJsonFile(
    const std::string& path);

}  // namespace br
